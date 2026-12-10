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

// How the engine is made up:
//
// Workers are threads that wait on one completion port. Each of them in turn takes note of what completed, does
// one thing, and goes back to the port. What there is to do are the calls that may wait, which are made for a
// file or for a path that was submitted, and the hashing of what was read. There are a few more workers than
// run at once, as the port lets another one go while one of them waits in such a call.
//
// One lock is for all that is decided: who gets a device, a block or a worker next. No call that may wait is made
// with it, nor anything that takes long. So what is of a file or a path goes on in turns: with the lock it is
// decided what to do, without it that is done, and with it again what came of that is taken note of.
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

  // The lock of ntdll. There is nothing to destroy of it, so that it can be in what is never destroyed.
  class Lock {
    // How often it is tried for before it is waited for. The locks are held for less time than it takes to wait
    // and be woken, and a worker that waits has the port let another one go in its place. With 32 threads, files
    // of 8 KB got through at 730 MB/s without this, at 860 with 32 tries, at 990 with 128, and at 920 with 256.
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

  // What can be in a list has one of these for each kind of list that it can be in, and is in one of a kind at most
  template <typename Tag>
  struct Node : Link {
    [[nodiscard]] bool IsLinked() const { return next != nullptr; }
  };

  // A list of what is elsewhere, for which nothing is allocated and of which anything can be taken out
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

    // The one after it, for going through all of them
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

  // What is there for as long as something refers to it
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

  // What has calls to make that may wait: a file, or a path that was submitted. When it may have one to make it
  // is scheduled, and a worker then goes through what it has, one call at a time. No two workers are at it at once.
  struct Actor : Counted
      , Node<StepTag> {
    // Waits for a worker
    bool scheduled{};
    // A worker is at it
    bool stepping{};
    // There was something new to do while a worker was at it, who is to look again
    bool poked{};

    // With the lock: whether there is a call to make now, which is then kept for Perform
    virtual bool Plan(Critical& critical) = 0;

    // Without the lock: makes the call
    virtual void Perform(Engine& engine) = 0;

    // With the lock: takes note of what came of the call
    virtual void Commit(Critical& critical) = 0;
  };

  enum class StreamKind : uint8_t {
    Listing,
    File,
  };

  // What is worked on on a device: it has one of the places there are on its device while it opens, lists or
  // reads, and waits for one otherwise. It has one operation in flight at most.
  struct Stream : Actor
      , Node<QueueTag> {
    Device* device{};
    SessionQueue* queue{};
    StreamKind kind;
    // Waits for a place
    bool queued{};
    // Has a place
    bool holding{};
    // What it did on the device since it got the place, in bytes
    uint64_t slice{};
    // Of the operation in flight. The port is given the stream for it.
    IO_STATUS_BLOCK io_status{};

    explicit Stream(StreamKind kind)
        : kind(kind) {}

    // The operation that was in flight is over. Called without the lock, by the worker that the port told or by
    // the one that started the operation if that was over at once.
    virtual void Completed(Engine& engine, NTSTATUS status, ULONG_PTR information) = 0;
  };

  // Memory that a part of a file is read into
  struct Block {
    std::byte* data{};
    // Of what was read
    ULONG size{};
    // How many algorithms are yet to hash it
    unsigned pending{};
    // Of the same file
    Block* next{};
  };

  // The blocks, which all files of all sessions share. There are no more of them than the budget allows.
  class Pool {
    size_t _block_size{};
    unsigned _limit{};
    unsigned _allocated{};
    // Linked by Block::next
    Block* _free{};
    List<File, PoolTag> _waiting;

  public:
    void Configure(size_t block_size, unsigned limit) {
      _block_size = block_size;
      _limit = limit;
    }

    [[nodiscard]] size_t BlockSize() const { return _block_size; }

    // A block if there is one. Else the file waits for one and is scheduled when it has been granted one, unless
    // there is no memory for even one block, which the status then tells.
    Block* Take(Critical& critical, File* file, NTSTATUS& status);

    // Goes to the file that waited for the longest, if any does
    void Give(Critical& critical, Block* block);

    // The file no longer waits
    void Forget(File* file);

    // All that are not in use, to be freed without the lock
    [[nodiscard]] Block* TakeUnused();

    static void Free(Block* blocks);
  };

  // What hashes a file by one algorithm, block after block in their order. Those of a file run side by side.
  struct Strand {
    Hasher hasher;
    // Keeps the content instead of hashing it
    bool capture{};
    // Has something to do, and waits for a worker to do it
    bool runnable{};
    // A worker is at it
    bool active{};
    bool done{};
    // What it hashes next. If there is none it is up with what was read.
    Block* block{};
    // Where its digest goes
    uint8_t* digest{};
    // How much of the content it has
    uint64_t position{};
  };

  // What a file is hashed with. It takes memory, so it is made before the lock is taken.
  struct Prepared {
    std::unique_ptr<Strand[]> strands;
    unsigned count{};
    std::shared_ptr<uint8_t[]> digests;
    std::shared_ptr<std::vector<uint8_t>> content;

    // False if there is no memory for it
    bool Make(uint32_t algorithms, bool keep_content, uint64_t size);
  };

  // What a worker is at: a call for a file or a path, or the hashing of a file by some of its algorithms
  struct Work {
    Ref<Actor> actor;

    Ref<File> file;
    Strand* strands[HashAlgorithm::k_count + 1];
    // Whether it makes its digest once it has hashed the block, which is then the last one
    bool last[HashAlgorithm::k_count + 1];
    unsigned count{};
    // The file was given up on
    bool skip{};

    explicit operator bool() const { return actor || file; }
  };

  // What tells a file by more than its path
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

  // A path that the events of a file are for
  struct Item {
    ItemId id{};
    Ref<Root> origin;
    // What was asked for, which the file is hashed with at least
    uint32_t algorithms{};
    bool content{};
  };

  // What is found out about a file or directory by its handle
  struct Facts {
    uint64_t size{};
    uint64_t file_id{};
    int64_t creation_time{};
    ULONG attributes{};
    bool directory{};
  };

  // A directory that is listed, or that files are still to be opened in
  struct Directory final : Counted {
    nt::Path path;
    // Open until all that was found in it is opened
    HANDLE handle{};
    // Whether the port is not told about what is over at once
    bool skips{};
    // The directories in it, which are gone into after all of it is listed
    std::vector<std::wstring> below;
    size_t entered{};
    // Nothing was asked of it yet
    bool fresh{true};
    bool listed{};
    // The listing is done with it and with all below it
    bool left{};
    // Files that were found in it and are not opened yet
    unsigned waiting{};

    ~Directory() override;
  };

  // The names that the file system has for what is on the way to the paths that are submitted. They may be asked
  // for by short names or in another case, and what is found is told by the names it has.
  class Resolver {
    // A directory by a name that it was asked for by. Directories are numbered as they come up, and the one
    // above the root of a volume is number 0.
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
      // As the file system has it
      std::wstring name;
    };

    // Held while the file system is asked, so that it is asked once for what several paths have in common
    Lock _lock;

    // The directories that were asked for, each by every name that it was asked for by. Asking the file system
    // what a directory is called takes a few calls, and what is asked for is mostly in few directories. It is
    // names that are kept and not open directories, as there is no telling how many there will be.
    std::unordered_map<Asked, Known, AskedHash> _known;

    // The directory that was asked for last and the path it was asked for by, which is the only directory that
    // is kept open. What is asked for next is most likely in it as well.
    std::optional<nt::Directory> _directory;
    std::wstring _directory_asked;

    const nt::Directory& GetDirectory(const nt::Path& path);

  public:
    // The path by the names that the file system has, as far as there is something at it
    nt::Path Locate(const nt::Path& path);

    // Closes what is kept open, unless it is in use right now
    void Rest();
  };

  // A volume that files are on
  struct Volume {
    Device* device{};
    // Whether what it says a file is can be relied on
    bool identifies{};
  };

  // What a session has waiting on a device
  struct SessionQueue : Node<DeviceTag> {
    SessionState* session{};
    Device* device{};
    List<Stream, QueueTag> listings;
    List<Stream, QueueTag> files;
    // What the device did for the session, in bytes. The one that got the least is next.
    uint64_t served{};

    [[nodiscard]] bool IsEmpty() const { return listings.IsEmpty() && files.IsEmpty(); }
  };

  // Something that seeks or answers as one, which is a disk for the volumes on it and a server for its shares.
  // No more is asked of it at once than is good for its kind.
  struct Device {
    DeviceKind kind{};
    DeviceLimits limits{};
    // Streams that have a place
    unsigned holding{};
    // The sessions that have streams waiting
    List<SessionQueue, DeviceTag> waiting;

    // The stream waits for a place, before the others of its session if it had one before
    void Enqueue(Critical& critical, Stream* stream, bool first = false);

    // The stream gives up its place, or no longer waits for one
    void Leave(Critical& critical, Stream* stream);

    // The place of one stream goes to another, which neither waits nor has one
    void Hand(Stream* from, Stream* to);

    // What the stream did, which its session is charged for
    void Charge(Stream* stream, uint64_t bytes);

    // Whether the stream is to let another one have its place, which it does by waiting for one again
    [[nodiscard]] bool ShouldYield(const Stream* stream, uint64_t quantum);

  private:
    void Pump(Critical& critical);
  };

  // Where the device of a path is taken from before the path is opened
  struct Hint {
    Device* device{};
    // One of those that wait finds out
    bool resolving{};
    std::vector<Ref<Root>> waiting;
  };

  // A path that was submitted
  struct Root final : Stream {
    enum class Phase : uint8_t {
      // The device that it is likely on is not known yet
      Hint,
      // To be opened
      Probe,
      // A directory, which is gone through
      Listing,
      // A file, or all of a directory was found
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
    // Finds out the device for all that wait for the same
    bool resolves{};
    // Given up on, for this reason
    bool cancelled{};
    NTSTATUS reason{};

    Volume* volume{};

    // Of a directory: its path by the names that the file system has
    nt::Path real;
    // The directories from the one that was submitted down to the one that is listed
    std::vector<Ref<Directory>> stack;
    std::unique_ptr<std::byte[]> buffer;
    bool in_flight{};
    // Whether the entries of its file system tell what a file is by more than its name. It is asked for those
    // that do until it turns out to have none.
    bool with_ids{true};
    // No further is listed until fewer files wait
    bool paused{};
    // Files that were found and are not opened yet
    unsigned waiting{};
    // Directories that the listing is through with, and which are kept open for such files
    unsigned held{};

    // What is not done of it: the opening and listing, its files, and what is read for them
    size_t pending{};

    Root();
    ~Root() override;

    bool Plan(Critical& critical) override;
    void Perform(Engine& engine) override;
    void Commit(Critical& critical) override;
    void Completed(Engine& engine, NTSTATUS status, ULONG_PTR information) override;

    void Cancel(Critical& critical, NTSTATUS why);

    // Fails it without a worker, which takes that none ever got to it
    void Abandon(Critical& critical, NTSTATUS why);

    // One of the things that it is not done before is over
    void Release(Critical& critical);

  private:
    struct Found;
    struct Probed;

    // The call that a worker is to make, with what it takes and what comes of it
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

  // A file that is read and hashed, for all the paths of a session that lead to it
  struct File final : Stream
      , Node<PoolTag>
      , Node<HashTag> {
    enum class Action : uint8_t {
      None,
      Open,
      Read,
      Close,
    };

    // What it was found for first, which is not done before this is over
    Ref<Root> owner;
    SessionState* session{};
    std::vector<Item> items;
    // What it is hashed with, which is what the first path asked for
    uint32_t algorithms{};

    // Where it is until it is open: by the name in the directory, or by the handle that it was found out with
    Ref<Directory> parent;
    std::wstring name;

    // What it is known by in the session
    FileKey key{};
    std::wstring path_key;

    HANDLE handle{};
    bool skips{};
    uint64_t size{};
    // Up to where it is read
    uint64_t offset{};
    // Up to where it is hashed by all algorithms
    uint64_t hashed{};

    bool is_open{};
    bool in_flight{};
    bool reads_done{};
    // A handle of it is being closed
    bool closing{};
    // Nothing comes of it, as nobody wants it anymore or as it failed
    bool dead{};
    // What it had when that came about was given back
    bool cleared{};
    // Hashed, and the paths were told
    bool finished{};
    // Nothing of it is in use anymore
    bool retired{};

    // What was read and is not hashed by all yet, in the order of the file
    Block* first{};
    Block* last{};
    // What the read in flight goes to
    Block* reading{};
    // What the pool gave it while it waited
    Block* granted{};
    // How many blocks it has, all of the above
    unsigned blocks{};

    std::unique_ptr<Strand[]> strands;
    unsigned strand_count{};
    unsigned strands_left{};
    unsigned strands_running{};
    // Those that wait for a worker: with so little to hash that one worker does all of them, and with more
    unsigned runnable_small{};
    unsigned runnable_large{};

    // The digests of the algorithms one after another, which stay for the paths that lead to the file later
    std::shared_ptr<uint8_t[]> digest_bytes;
    // If it is kept, and until the paths are told
    std::shared_ptr<std::vector<uint8_t>> content;

    File()
        : Stream(StreamKind::File) {}

    ~File() override;

    bool Plan(Critical& critical) override;
    void Perform(Engine& engine) override;
    void Commit(Critical& critical) override;
    void Completed(Engine& engine, NTSTATUS status, ULONG_PTR information) override;

    // A worker takes some of what there is to hash, does so, and has what came of it taken note of
    void Take(Critical& critical, Work& work);
    static void Hash(const Work& work);
    void Hashed(Critical& critical, const Work& work);

    // Another path leads to it. False if it is of no use for what the path asks for.
    bool Attach(Critical& critical, const Item& item);

    void CancelItem(Critical& critical, ItemId id, NTSTATUS why);

    // The file is open, by the handle that is taken over
    void Opened(Critical& critical, HANDLE& opened, bool skips_port, uint64_t opened_size, Prepared& prepared);

    // What was submitted that the path is of
    [[nodiscard]] Root* OriginOf(ItemId id) const;

  private:
    // The call that a worker is to make, with what it takes and what comes of it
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

    // Whether what the strand is to do next is so little that it is not worth another worker
    [[nodiscard]] bool IsSmall(const Strand& strand, const Engine& engine) const;

    // How many workers there is something to do for
    [[nodiscard]] size_t Units() const { return runnable_large + (runnable_small ? 1u : 0u); }
  };

  // What there is of a session, for as long as anything of it is in flight
  struct SessionState final : Counted
      , Node<TurnTag>
      , Node<AllTag> {
    // None if there is none to be had, for the reason that the status is
    Engine* engine{};
    NTSTATUS failure{};

    // For the events and for telling about them
    Lock queue_lock;
    std::deque<Event> events;
    // Was told, and did not fetch since
    bool signalled{};
    bool closed{};
    HWND window{};
    UINT message{};
    WPARAM wparam{};
    LPARAM lparam{};
    HANDLE event{};

    ItemId next_item{1};
    uint64_t submissions{};
    // What was submitted and is not done
    std::unordered_map<ItemId, Ref<Root>> roots;
    // The paths of files that are not finished
    std::unordered_map<ItemId, Ref<File>> items;
    // The files by what they are, so that each is hashed once. Those that are done stay for their digests.
    std::unordered_map<FileKey, Ref<File>, FileKeyHash> identities;
    // The same for submitted files that the file system does not tell apart, by their paths
    std::unordered_map<std::wstring, Ref<File>> paths;

    std::vector<std::unique_ptr<SessionQueue>> queues;
    // The files that have something to hash, which they do in turn
    List<File, HashTag> hashable;
    Resolver resolver;

    ~SessionState() override;

    void Emit(Critical& critical, Event what);

    // Tells that there are events, if that is due. Called without the lock of the engine.
    void Tell();

    // With the lock of the queue held. Whether it got through.
    bool Signal();

    SessionQueue* QueueOn(Device* device);

    void RootDone(Critical& critical, Root* root);
  };

  // Holds the lock of the engine. What comes of what is done with it and can not be done with it, as it is a call
  // into the system, is done once it is released.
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

    // The session is to be told that it has events
    void Tell(SessionState* session);

    // The session has nothing to do anymore, and is to close what it kept open for the next path
    void Rest(SessionState* session);

    // Let go of once the lock is released, as the last one that refers to a session takes the lock to end it
    void Keep(Ref<SessionState> session);
  };

  class Engine {
    friend class Critical;

    // Sessions and workers
    unsigned _references{};
    // Which of the threads that are made next fail to be, for the tests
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
    // The engine of the process, which is made if there is none
    static Engine* Acquire(NTSTATUS& status);
    void Release();

    const Tuning tuning;
    const unsigned concurrency;
    const unsigned max_threads;
    const HANDLE port;

    Lock lock;

    // Threads there are, those of them that wait on the port for as long as it takes, and the packets on the port
    // that are only there to end such a wait
    unsigned threads{};
    unsigned sleepers{};
    unsigned wakes{};
    // How many workers there is something to do for right now
    size_t ready{};
    // What was submitted and is not done, in all sessions
    size_t outstanding{};

    List<Actor, StepTag> steps;
    // The sessions that have something to hash, which they do in turn
    List<SessionState, TurnTag> hashing;
    List<SessionState, AllTag> sessions;

    Pool pool;

    // By the root of the path
    std::map<std::wstring, Hint> hints;
    // By what the system calls the volume, or by the root of the path and the serial number where it does not say
    std::map<std::wstring, Volume> volumes;
    // By disk, by server, or by volume
    std::map<std::wstring, Device> devices;

    // A worker is to look at what it has to do
    void Schedule(Critical& critical, Actor* actor);

    // The device that the root of a path is on, found out by opening it. Without the lock.
    Device* ResolveHint(const nt::Path& root);
    // The volume that an open file is on. Without the lock.
    Volume* FindVolume(HANDLE handle, const nt::Path& path);

    // Fails everything that is outstanding, for when there is no worker and none can be made
    void Abandon(NTSTATUS why);
  };

  // Opens for reading and listing that does not wait, by a path if there is no directory
  NTSTATUS OpenForReading(HANDLE directory, std::wstring_view name, ULONG options, HANDLE& handle);

  // What the port is told about the handle from now on. Whether it is not told about what is over at once is
  // returned, which is how it is asked to be.
  NTSTATUS BindToPort(Engine& engine, HANDLE handle, bool& skips);

  // Only the size and whether it is a directory, unless all is asked for
  NTSTATUS QueryFacts(HANDLE handle, Facts& facts, bool all);

  // Whether a file system that tells files by more than their names said something about this one
  constexpr bool IsFileId(uint64_t file_id) {
    return file_id != 0 && file_id != UINT64_MAX;
  }

  uint32_t ToMask(const HashAlgorithm::Selection& algorithms);

  // For Statistics. They have nothing to destroy, so that counting is safe at any time.
  struct Counters {
    std::atomic<uint64_t> opens;
    std::atomic<uint64_t> queries;
    std::atomic<uint64_t> reads;
    std::atomic<uint64_t> bytes;
    std::atomic<uint64_t> immediate;
  };

  Counters& Counts();

  // What a listing asks for at once. The kernel hands out as many entries as fit.
  inline constexpr ULONG k_listing_size = 64 * 1024;

  // What an open or a directory query counts as where bytes are counted
  inline constexpr uint64_t k_operation_cost = 64 * 1024;
} // namespace engine::detail
