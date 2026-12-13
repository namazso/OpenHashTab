//    Copyright 2019-2025 namazso <admin@namazso.eu>
//    This file is part of OpenHashTab.
//
//    OpenHashTab is free software: you can redistribute it and/or modify
//    it under the terms of the GNU General Public License as published by
//    the Free Software Foundation, either version 3 of the License, or
//    (at your option) any later version.
//
//    OpenHashTab is distributed in the hope that it will be useful,
//    but WITHOUT ANY WARRANTY; without even the implied warranty of
//    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//    GNU General Public License for more details.
//
//    You should have received a copy of the GNU General Public License
//    along with OpenHashTab.  If not, see <https://www.gnu.org/licenses/>.
#pragma once
#include <phnt_windows.h>

#include <phnt.h>

#include "HashEngine.h"
#include "Tuning.h"

#include <atomic>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>

// Architecture:
// Workers loop on a single IOCP, processing completions, actor steps, and hashing work. Extra spare
// workers let the IOCP admit another thread when one blocks in synchronous I/O (e.g., NtOpenFile).
//
// A single engine lock serializes all scheduling and state transitions. No blocking or slow work
// runs under it: actors follow a Plan (locked) -> Perform (unlocked) -> Commit (locked) cycle.
namespace engine::detail {
  class Engine;
  class Critical;
  struct Device;
  struct Directory;
  struct File;
  struct Root;
  struct SessionQueue;
  struct SessionState;
  struct Volume;
  struct Work;

  // Trivial-destructor SRWLOCK wrapper safe for process-lifetime globals.
  class Lock {
    // Spin briefly before blocking; sleeping threads make IOCP wake spares.
    // 8 KB files (32 threads): 730 MB/s (0), 860 (32), 990 (128), 920 (256).
    static constexpr unsigned k_tries = 128;

    RTL_SRWLOCK _lock = RTL_SRWLOCK_INIT;

  public:
    void Acquire() {
      for (auto tries = k_tries; tries != 0; --tries) {
        if (TryAcquire())
          return;
        YieldProcessor();
      }
      RtlAcquireSRWLockExclusive(&_lock);
    }

    [[nodiscard]] bool TryAcquire() { return RtlTryAcquireSRWLockExclusive(&_lock) != FALSE; }

    void Release() { RtlReleaseSRWLockExclusive(&_lock); }
  };

  class Guard {
    Lock& _lock;

  public:
    explicit Guard(Lock& lock)
        : _lock(lock) {
      _lock.Acquire();
    }

    ~Guard() { _lock.Release(); }

    Guard(const Guard&) = delete;
    Guard& operator=(const Guard&) = delete;
  };

  struct Link {
    Link* previous{};
    Link* next{};
  };

  // Intrusive doubly-linked list hook; distinct tags allow membership in multiple lists.
  template <typename Tag>
  struct Node : Link {
    [[nodiscard]] bool IsLinked() const { return next != nullptr; }
  };

  template <typename T, typename Tag>
  class List {
    Link _head{&_head, &_head};
    size_t _size{};

    static T* Of(Link* link) { return static_cast<T*>(static_cast<Node<Tag>*>(link)); }

    static Link* LinkOf(T* item) { return static_cast<Node<Tag>*>(item); }

    void Insert(Link* link, Link* before) {
      link->previous = before->previous;
      link->next = before;
      before->previous->next = link;
      before->previous = link;
      ++_size;
    }

  public:
    List() = default;
    List(const List&) = delete;
    List& operator=(const List&) = delete;

    [[nodiscard]] bool IsEmpty() const { return _size == 0; }

    [[nodiscard]] size_t Size() const { return _size; }

    [[nodiscard]] T* Front() { return IsEmpty() ? nullptr : Of(_head.next); }

    [[nodiscard]] T* After(T* item) {
      const auto link = LinkOf(item)->next;
      return link == &_head ? nullptr : Of(link);
    }

    void PushBack(T* item) { Insert(LinkOf(item), &_head); }

    void PushFront(T* item) { Insert(LinkOf(item), _head.next); }

    void Remove(T* item) {
      const auto link = LinkOf(item);
      link->previous->next = link->next;
      link->next->previous = link->previous;
      link->previous = nullptr;
      link->next = nullptr;
      --_size;
    }

    T* PopFront() {
      const auto item = Front();
      if (item)
        Remove(item);
      return item;
    }
  };

  class Counted {
    std::atomic<uint32_t> _references{0};

  protected:
    Counted() = default;
    virtual ~Counted() = default;

  public:
    Counted(const Counted&) = delete;
    Counted& operator=(const Counted&) = delete;

    void Retain() { _references.fetch_add(1, std::memory_order_relaxed); }

    void Drop() {
      if (_references.fetch_sub(1, std::memory_order_acq_rel) == 1)
        delete this;
    }
  };

  template <typename T>
  class Ref {
    T* _pointer{};

  public:
    Ref() = default;

    Ref(T* pointer) // NOLINT(google-explicit-constructor)
        : _pointer(pointer) {
      if (_pointer)
        _pointer->Retain();
    }

    Ref(const Ref& other)
        : Ref(other._pointer) {}

    Ref(Ref&& other) noexcept
        : _pointer(std::exchange(other._pointer, nullptr)) {}

    ~Ref() {
      if (_pointer)
        _pointer->Drop();
    }

    Ref& operator=(Ref other) noexcept {
      std::swap(_pointer, other._pointer);
      return *this;
    }

    [[nodiscard]] T* Get() const { return _pointer; }

    T* operator->() const { return _pointer; }

    T& operator*() const { return *_pointer; }

    explicit operator bool() const { return _pointer != nullptr; }
  };

  struct StepTag;
  struct QueueTag;
  struct DeviceTag;
  struct PoolTag;
  struct HashTag;
  struct TurnTag;
  struct AllTag;

  // Serialized async state machine (File or Root); at most one worker steps an Actor at a time.
  struct Actor : Counted
      , Node<StepTag> {
    bool scheduled{};
    bool stepping{};
    // Set when scheduled while stepping; forces another Plan() pass before clearing stepping.
    bool poked{};

    virtual bool Plan(Critical& critical) = 0;
    virtual void Perform(Engine& engine) = 0;
    virtual void Commit(Critical& critical) = 0;
  };

  enum class StreamKind : uint8_t {
    Listing,
    File,
  };

  // Device-throttled Actor holding a device stream slot with at most one async I/O in flight.
  struct Stream : Actor
      , Node<QueueTag> {
    Device* device{};
    SessionQueue* queue{};
    StreamKind kind;
    bool queued{};
    bool holding{};
    // Bytes charged to this stream during its current device slot.
    uint64_t slice{};
    IO_STATUS_BLOCK io_status{};

    explicit Stream(StreamKind kind)
        : kind(kind) {}

    // Called unlocked on IOCP completion or synchronous completion.
    virtual void Completed(Engine& engine, NTSTATUS status, ULONG_PTR information) = 0;
  };

  struct Block {
    std::byte* data{};
    ULONG size{};
    // Strands that have not yet hashed this block.
    unsigned pending{};
    Block* next{};
  };

  // Bounded read-block pool shared across all sessions.
  class Pool {
    size_t _block_size{};
    unsigned _limit{};
    unsigned _allocated{};
    Block* _free{};
    List<File, PoolTag> _waiting;

  public:
    void Configure(size_t block_size, unsigned limit) {
      _block_size = block_size;
      _limit = limit;
    }

    [[nodiscard]] size_t BlockSize() const { return _block_size; }

    // Returns a block or queues file until one frees; fails only if zero blocks can be allocated.
    Block* Take(Critical& critical, File* file, NTSTATUS& status);

    void Give(Critical& critical, Block* block);

    void Forget(File* file);

    // Detaches idle blocks so callers can free them outside the engine lock.
    [[nodiscard]] Block* TakeUnused();

    static void Free(Block* blocks);
  };

  // Per-algorithm hashing (or capture) cursor advancing sequentially through a File's blocks.
  struct Strand {
    Hasher hasher;
    bool capture{};
    bool runnable{};
    bool active{};
    bool done{};
    // Next block to process, or nullptr when caught up with reads.
    Block* block{};
    uint8_t* digest{};
    uint64_t position{};
  };

  // Heap allocations built outside the engine lock before a File starts hashing.
  struct Prepared {
    std::unique_ptr<Strand[]> strands;
    unsigned count{};
    std::shared_ptr<uint8_t[]> digests;
    std::shared_ptr<std::vector<uint8_t>> content;

    bool Make(uint32_t algorithms, bool keep_content, uint64_t size);
  };

  // Unit of work for a worker: either an Actor step or one or more File strands.
  struct Work {
    Ref<Actor> actor;

    Ref<File> file;
    Strand* strands[HashAlgorithm::k_count + 1];
    // Finalize digest on this pass (last block or EOF).
    bool last[HashAlgorithm::k_count + 1];
    unsigned count{};
    bool skip{};

    explicit operator bool() const { return actor || file; }
  };

  struct FileKey {
    const Volume* volume{};
    uint64_t file_id{};

    bool operator==(const FileKey&) const = default;
  };

  struct FileKeyHash {
    static size_t operator()(const FileKey& key) {
      const auto hash = std::hash<uint64_t>{}(key.file_id);
      return hash ^ (std::hash<const void*>{}(key.volume) + 0x9E3779B9 + (hash << 6) + (hash >> 2));
    }
  };

  struct Item {
    ItemId id{};
    Ref<Root> origin;
    uint32_t algorithms{};
    bool content{};
  };

  struct Facts {
    uint64_t size{};
    uint64_t file_id{};
    int64_t creation_time{};
    ULONG attributes{};
    bool directory{};
  };

  struct Directory final : Counted {
    nt::Path path;
    // Kept open until listed and all discovered child files have been opened.
    HANDLE handle{};
    // True if FILE_SKIP_COMPLETION_PORT_ON_SUCCESS succeeded on handle.
    bool skips{};
    std::vector<std::wstring> below;
    size_t entered{};
    bool fresh{true};
    bool listed{};
    // Traversal has finished this directory and its subtree.
    bool left{};
    // Discovered child files not yet opened.
    unsigned waiting{};

    ~Directory() override;
  };

  // Resolves short names and mismatched casing to canonical filesystem names, caching components.
  class Resolver {
    // Interned directory key: parent ID (0 = volume root parent) + queried component name.
    struct Asked {
      size_t above;
      std::wstring name;

      bool operator==(const Asked&) const = default;
    };

    struct AskedHash {
      static size_t operator()(const Asked& asked) {
        const auto hash = std::hash<std::wstring>{}(asked.name);
        return hash ^ (asked.above + 0x9E3779B9 + (hash << 6) + (hash >> 2));
      }
    };

    struct Known {
      size_t number;
      std::wstring name;
    };

    // Serializes lookups so concurrent paths sharing prefixes query the filesystem once.
    Lock _lock;

    // Maps (parent_id, queried_name) -> canonical name; caches names instead of open handles.
    std::unordered_map<Asked, Known, AskedHash> _known;

    // Keeps only the most recently queried directory handle open for locality.
    std::optional<nt::Directory> _directory;
    std::wstring _directory_asked;

    const nt::Directory& GetDirectory(const nt::Path& path);

  public:
    nt::Path Locate(const nt::Path& path);

    // Closes the cached directory handle if not currently in use.
    void Rest();
  };

  struct Volume {
    Device* device{};
    // True if file IDs on this volume reliably identify unique files (false for network shares).
    bool identifies{};
  };

  struct SessionQueue : Node<DeviceTag> {
    SessionState* session{};
    Device* device{};
    List<Stream, QueueTag> listings;
    List<Stream, QueueTag> files;
    // Cumulative bytes served on this device; lowest-served session goes next.
    uint64_t served{};

    [[nodiscard]] bool IsEmpty() const { return listings.IsEmpty() && files.IsEmpty(); }
  };

  // Per-disk or per-server I/O scheduler enforcing concurrency limits and session fairness.
  struct Device {
    DeviceKind kind{};
    DeviceLimits limits{};
    unsigned holding{};
    List<SessionQueue, DeviceTag> waiting;

    // Queues stream for a device slot (first puts yielding streams ahead of their own session).
    void Enqueue(Critical& critical, Stream* stream, bool first = false);

    void Leave(Critical& critical, Stream* stream);

    // Transfers an active device slot directly from from to to.
    void Hand(Stream* from, Stream* to);

    void Charge(Stream* stream, uint64_t bytes);

    [[nodiscard]] bool ShouldYield(const Stream* stream, uint64_t quantum);

  private:
    void Pump(Critical& critical);
  };

  // Maps a path root to its likely Device before opening, coalescing concurrent resolutions.
  struct Hint {
    Device* device{};
    bool resolving{};
    std::vector<Ref<Root>> waiting;
  };

  // Submitted path state machine: Hint -> Probe -> Listing (if directory) -> Done.
  struct Root final : Stream {
    enum class Phase : uint8_t {
      Hint,
      Probe,
      Listing,
      Done,
    };

    enum class Action : uint8_t {
      None,
      Hint,
      Probe,
      Query,
      Enter,
      Close,
    };

    Ref<SessionState> session;
    ItemId id{};
    nt::Path path;
    uint32_t algorithms{};
    size_t content_limit{};

    Phase phase{Phase::Hint};
    bool resolves{};
    bool cancelled{};
    NTSTATUS reason{};

    Volume* volume{};

    nt::Path real;
    std::vector<Ref<Directory>> stack;
    std::unique_ptr<std::byte[]> buffer;
    bool in_flight{};
    // Cleared on first query if the filesystem lacks FileIdFullDirectoryInformation.
    bool with_ids{true};
    bool paused{};
    unsigned waiting{};
    // Left directories still kept open for unopened child files.
    unsigned held{};

    // Outstanding refcount: root traversal + active items + active File objects.
    size_t pending{};

    Root();
    ~Root() override;

    bool Plan(Critical& critical) override;
    void Perform(Engine& engine) override;
    void Commit(Critical& critical) override;
    void Completed(Engine& engine, NTSTATUS status, ULONG_PTR information) override;

    void Cancel(Critical& critical, NTSTATUS why);

    // Fails a root that never reached a worker (e.g., thread creation failed).
    void Abandon(Critical& critical, NTSTATUS why);

    void Release(Critical& critical);

  private:
    struct Found;
    struct Probed;

    Action _action{};
    Device* _hinted{};
    std::unique_ptr<Probed> _probed;
    Ref<Directory> _directory;
    bool _restart{};
    std::wstring _name;
    NTSTATUS _status{};
    std::vector<HANDLE> _closed;
    bool _finishing{};

    void Probe(Engine& engine);
    void Enter(Engine& engine);
    void Query(Engine& engine);
    void CommitHint(Critical& critical);
    void CommitProbe(Critical& critical);
    void CommitEnter(Critical& critical);
    void AdoptFile(Critical& critical, Probed& probed);
    void Discover(Critical& critical, Directory* directory, Found& one);
    void GiveWay(Critical& critical);
    void Fail(Critical& critical, const nt::Path& where, NTSTATUS status);
    void Unwind();
    void Finish(Critical& critical);
    void End();
  };

  // Deduplicated file read/hash state shared by all session Items pointing to the same file.
  struct File final : Stream
      , Node<PoolTag>
      , Node<HashTag> {
    enum class Action : uint8_t {
      None,
      Open,
      Read,
      Close,
    };

    Ref<Root> owner;
    SessionState* session{};
    std::vector<Item> items;
    uint32_t algorithms{};

    Ref<Directory> parent;
    std::wstring name;

    FileKey key{};
    std::wstring path_key;

    HANDLE handle{};
    bool skips{};
    uint64_t size{};
    uint64_t offset{};
    uint64_t hashed{};

    bool is_open{};
    bool in_flight{};
    bool reads_done{};
    bool closing{};
    bool dead{};
    bool cleared{};
    bool finished{};
    bool retired{};

    Block* first{};
    Block* last{};
    Block* reading{};
    Block* granted{};
    unsigned blocks{};

    std::unique_ptr<Strand[]> strands;
    unsigned strand_count{};
    unsigned strands_left{};
    unsigned strands_running{};
    // Small strands batch onto one worker; large strands fan out across workers.
    unsigned runnable_small{};
    unsigned runnable_large{};

    std::shared_ptr<uint8_t[]> digest_bytes;
    std::shared_ptr<std::vector<uint8_t>> content;

    File()
        : Stream(StreamKind::File) {}

    ~File() override;

    bool Plan(Critical& critical) override;
    void Perform(Engine& engine) override;
    void Commit(Critical& critical) override;
    void Completed(Engine& engine, NTSTATUS status, ULONG_PTR information) override;

    void Take(Critical& critical, Work& work);
    static void Hash(const Work& work);
    void Hashed(Critical& critical, const Work& work);

    // Attaches another Item; returns false if its requested algorithms or content aren't covered.
    bool Attach(Critical& critical, const Item& item);

    void CancelItem(Critical& critical, ItemId id, NTSTATUS why);

    void Opened(Critical& critical, HANDLE& opened, bool skips_port, uint64_t opened_size, Prepared& prepared);

    [[nodiscard]] Root* OriginOf(ItemId id) const;

  private:
    Action _action{};
    uint64_t _read_at{};
    ULONG _read_length{};
    HANDLE _closed{};
    HANDLE _closed_directory{};
    NTSTATUS _status{};
    HANDLE _opened{};
    bool _opened_skips{};
    uint64_t _opened_size{};
    Prepared _prepared;

    void Open(Engine& engine);
    void Read(Engine& engine);
    void Append(Critical& critical, Block* block);
    void EndReads(Critical& critical);
    void Runnable(Critical& critical, Strand& strand);
    void Succeed(Critical& critical);
    void Kill(Critical& critical, NTSTATUS status);
    void DropBlocks(Critical& critical);
    void LeaveParent(Critical& critical, HANDLE& closed_directory);
    void Retire(Critical& critical);

    [[nodiscard]] bool IsSmall(const Strand& strand, const Engine& engine) const;

    // Worker slots needed: one per large strand plus one shared slot for any small strands.
    [[nodiscard]] size_t Units() const { return runnable_large + (runnable_small ? 1u : 0u); }
  };

  // Shared session state; outlives the Session handle until all in-flight work unwinds.
  struct SessionState final : Counted
      , Node<TurnTag>
      , Node<AllTag> {
    // Null if engine acquisition failed (error stored in failure).
    Engine* engine{};
    NTSTATUS failure{};

    Lock queue_lock;
    std::deque<Event> events;
    // Notification pending; cleared on Drain().
    bool signalled{};
    bool closed{};
    HWND window{};
    UINT message{};
    WPARAM wparam{};
    LPARAM lparam{};
    HANDLE event{};

    ItemId next_item{1};
    uint64_t submissions{};
    std::unordered_map<ItemId, Ref<Root>> roots;
    std::unordered_map<ItemId, Ref<File>> items;
    // Dedup table by (volume, file_id); completed entries remain for cached digests.
    std::unordered_map<FileKey, Ref<File>, FileKeyHash> identities;
    // Dedup fallback by canonical path for volumes without reliable file IDs.
    std::unordered_map<std::wstring, Ref<File>> paths;

    std::vector<std::unique_ptr<SessionQueue>> queues;
    List<File, HashTag> hashable;
    Resolver resolver;

    ~SessionState() override;

    void Emit(Critical& critical, Event what);

    // Posts notification if needed; called outside engine.lock.
    void Tell();

    bool Signal();

    SessionQueue* QueueOn(Device* device);

    void RootDone(Critical& critical, Root* root);
  };

  // RAII guard for engine.lock; defers syscalls, notifications, and session teardown until unlock.
  class Critical {
    friend class Engine;

    unsigned _wakes{};
    bool _spawn{};
    std::vector<Ref<SessionState>> _tell;
    std::vector<Ref<SessionState>> _rest;
    std::vector<Ref<SessionState>> _keep;

  public:
    Engine& engine;

    explicit Critical(Engine& engine);
    ~Critical();

    Critical(const Critical&) = delete;
    Critical& operator=(const Critical&) = delete;

    void Tell(SessionState* session);

    void Rest(SessionState* session);

    // Defers Ref<SessionState> drop until unlock because ~SessionState acquires engine.lock.
    void Keep(Ref<SessionState> session);
  };

  class Engine {
    friend class Critical;

    // Active sessions plus live worker threads.
    unsigned _references{};
    // Test fault-injection bitmask consumed one bit per Spawn().
    uint32_t _failing;

    Engine(HANDLE port, const Tuning& tuning, unsigned processors);
    ~Engine();

    static DWORD WINAPI ThreadMain(void* parameter);

    void Run();
    void Done(Critical& critical, Work& work);
    void Take(Critical& critical, Work& work);
    void Settle(Critical& critical);
    bool Spawn();

  public:
    static Engine* Acquire(NTSTATUS& status);
    void Release();

    const Tuning tuning;
    const unsigned concurrency;
    const unsigned max_threads;
    const HANDLE port;

    Lock lock;

    // Live workers, workers blocked on IOCP, and queued wake packets.
    unsigned threads{};
    unsigned sleepers{};
    unsigned wakes{};
    // Runnable actor steps plus file hash work units.
    size_t ready{};
    // Active submitted roots across all sessions.
    size_t outstanding{};

    List<Actor, StepTag> steps;
    List<SessionState, TurnTag> hashing;
    List<SessionState, AllTag> sessions;

    Pool pool;

    std::map<std::wstring, Hint> hints;
    std::map<std::wstring, Volume> volumes;
    std::map<std::wstring, Device> devices;

    void Schedule(Critical& critical, Actor* actor);

    // Perform blocking I/O; must be called without engine.lock.
    Device* ResolveHint(const nt::Path& root);
    Volume* FindVolume(HANDLE handle, const nt::Path& path);

    void Abandon(NTSTATUS why);
  };

  // Opens asynchronously (no SYNCHRONIZE); opens relative to directory if non-null.
  NTSTATUS OpenForReading(HANDLE directory, std::wstring_view name, ULONG options, HANDLE& handle);

  // Associates handle with IOCP and attempts FILE_SKIP_COMPLETION_PORT_ON_SUCCESS.
  NTSTATUS BindToPort(Engine& engine, HANDLE handle, bool& skips);

  // Queries size and directory flag, plus attributes, timestamps, and file_id when all is true.
  NTSTATUS QueryFacts(HANDLE handle, Facts& facts, bool all);

  constexpr bool IsFileId(uint64_t file_id) {
    return file_id != 0 && file_id != UINT64_MAX;
  }

  uint32_t ToMask(const HashAlgorithm::Selection& algorithms);

  // Trivially destructible process-lifetime counters for GetStatistics().
  struct Counters {
    std::atomic<uint64_t> opens;
    std::atomic<uint64_t> queries;
    std::atomic<uint64_t> reads;
    std::atomic<uint64_t> bytes;
    std::atomic<uint64_t> immediate;
  };

  Counters& Counts();

  inline constexpr ULONG k_listing_size = 64 * 1024;

  // Virtual byte charge for opens and directory queries in device fairness accounting.
  inline constexpr uint64_t k_operation_cost = 64 * 1024;
} // namespace engine::detail
