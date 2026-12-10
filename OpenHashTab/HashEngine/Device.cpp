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
#include "Internal.h"

#include <algorithm>

using namespace engine;
using namespace engine::detail;

namespace {
  constexpr ULONG k_share_all = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

  constexpr std::wstring_view k_unc = L"\\??\\UNC\\";

  NTSTATUS ToUnicodeString(std::wstring_view string, UNICODE_STRING& unicode_string) {
    if (string.size() > UNICODE_STRING_MAX_CHARS)
      return STATUS_NAME_TOO_LONG;
    unicode_string.Length = static_cast<USHORT>(string.size() * sizeof(wchar_t));
    unicode_string.MaximumLength = unicode_string.Length;
    unicode_string.Buffer = const_cast<wchar_t*>(string.data());
    return STATUS_SUCCESS;
  }

  // Opens a volume or anything else to ask about it, which takes no right to what is on it
  NTSTATUS OpenToAsk(std::wstring_view path, nt::Handle& handle) {
    UNICODE_STRING name;
    if (const auto status = ToUnicodeString(path, name); !NT_SUCCESS(status))
      return status;
    OBJECT_ATTRIBUTES attributes{sizeof(attributes), nullptr, &name, OBJ_CASE_INSENSITIVE, nullptr, nullptr};
    IO_STATUS_BLOCK io_status;
    HANDLE opened = nullptr;
    const auto status = NtOpenFile(&opened, FILE_READ_ATTRIBUTES | SYNCHRONIZE, &attributes, &io_status, k_share_all, FILE_SYNCHRONOUS_IO_NONALERT);
    handle.reset(NT_SUCCESS(status) ? opened : nullptr);
    return status;
  }

  // What the system calls the volume that a file is on, like \Device\HarddiskVolume3. Empty where it does not
  // say, which is the case before Windows 8.
  std::wstring VolumeNameOf(HANDLE handle) {
    alignas(FILE_VOLUME_NAME_INFORMATION) std::byte buffer[sizeof(FILE_VOLUME_NAME_INFORMATION) + 512 * sizeof(wchar_t)];
    IO_STATUS_BLOCK io_status;
    if (!NT_SUCCESS(NtQueryInformationFile(handle, &io_status, buffer, sizeof(buffer), FileVolumeNameInformation)))
      return {};
    const auto info = reinterpret_cast<const FILE_VOLUME_NAME_INFORMATION*>(buffer);
    const auto room = sizeof(buffer) - offsetof(FILE_VOLUME_NAME_INFORMATION, DeviceName);
    return {info->DeviceName, std::min<size_t>(info->DeviceNameLength, room) / sizeof(wchar_t)};
  }

  ULONG SerialNumberOf(HANDLE handle) {
    alignas(FILE_FS_VOLUME_INFORMATION) std::byte buffer[sizeof(FILE_FS_VOLUME_INFORMATION) + 64 * sizeof(wchar_t)];
    IO_STATUS_BLOCK io_status;
    const auto status = NtQueryVolumeInformationFile(handle, &io_status, buffer, sizeof(buffer), FileFsVolumeInformation);
    // The label not fitting is of no concern
    if (!NT_SUCCESS(status) && status != STATUS_BUFFER_OVERFLOW)
      return 0;
    return reinterpret_cast<const FILE_FS_VOLUME_INFORMATION*>(buffer)->VolumeSerialNumber;
  }

  // The server of a share, with which all its shares have one queue. A share that is a drive has the drive for it.
  std::wstring ServerOf(const std::wstring& root) {
    if (!root.starts_with(k_unc))
      return root;
    return root.substr(0, std::min(root.find(L'\\', k_unc.size()), root.size()));
  }

  struct Looked {
    DeviceKind kind{DeviceKind::Unknown};
    // If it is all on one
    std::optional<ULONG> disk;
  };

  // Asks a volume what it is on. Only the volume itself answers, not a file on it.
  Looked LookAt(std::wstring_view volume) {
    Looked looked;
    nt::Handle handle;
    if (!NT_SUCCESS(OpenToAsk(volume, handle)))
      return looked;

    IO_STATUS_BLOCK io_status;
    STORAGE_PROPERTY_QUERY query{StorageDeviceSeekPenaltyProperty, PropertyStandardQuery, {}};
    DEVICE_SEEK_PENALTY_DESCRIPTOR seek{};
    auto status = NtDeviceIoControlFile(handle.get(), nullptr, nullptr, nullptr, &io_status, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query), &seek, sizeof(seek));
    if (NT_SUCCESS(status) && io_status.Information >= sizeof(seek))
      looked.kind = seek.IncursSeekPenalty ? DeviceKind::Rotational : DeviceKind::SolidState;

    // Room for a few, of which only whether they are of one disk matters
    alignas(VOLUME_DISK_EXTENTS) std::byte buffer[sizeof(VOLUME_DISK_EXTENTS) + 7 * sizeof(DISK_EXTENT)];
    status = NtDeviceIoControlFile(handle.get(), nullptr, nullptr, nullptr, &io_status, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, nullptr, 0, buffer, sizeof(buffer));
    if (NT_SUCCESS(status)) {
      const auto extents = reinterpret_cast<const VOLUME_DISK_EXTENTS*>(buffer);
      const auto count = std::min<ULONG>(extents->NumberOfDiskExtents, 8);
      const auto same = [&](const DISK_EXTENT& extent) { return extent.DiskNumber == extents->Extents[0].DiskNumber; };
      if (count != 0 && count == extents->NumberOfDiskExtents && std::all_of(extents->Extents, extents->Extents + count, same))
        looked.disk = extents->Extents[0].DiskNumber;
    }
    return looked;
  }
} // namespace

void Device::Enqueue(Critical& critical, Stream* stream, bool first) {
  const auto queue = stream->queue;
  if (!queue->IsLinked()) {
    // What a session did not ask for while it was away is not owed to it
    auto least = UINT64_MAX;
    for (auto other = waiting.Front(); other; other = waiting.After(other))
      least = std::min(least, other->served);
    if (least != UINT64_MAX)
      queue->served = std::max(queue->served, least);
    waiting.PushBack(queue);
  }

  auto& list = stream->kind == StreamKind::Listing ? queue->listings : queue->files;
  if (first)
    list.PushFront(stream);
  else
    list.PushBack(stream);
  stream->queued = true;
  Pump(critical);
}

void Device::Leave(Critical& critical, Stream* stream) {
  if (stream->holding) {
    stream->holding = false;
    --holding;
    Pump(critical);
  } else if (stream->queued) {
    const auto queue = stream->queue;
    (stream->kind == StreamKind::Listing ? queue->listings : queue->files).Remove(stream);
    stream->queued = false;
    if (queue->IsEmpty())
      waiting.Remove(queue);
  }
}

void Device::Hand(Stream* from, Stream* to) {
  from->holding = false;
  to->device = this;
  to->queue = from->queue;
  to->holding = true;
  to->slice = from->slice;
}

void Device::Charge(Stream* stream, uint64_t bytes) {
  stream->slice += bytes;
  stream->queue->served += bytes;
}

bool Device::ShouldYield(const Stream* stream, uint64_t quantum) {
  // To what its own session has that goes first. That waits only if there is no place left.
  const auto queue = stream->queue;
  if (stream->kind == StreamKind::File ? limits.listings_first && !queue->listings.IsEmpty() : !limits.listings_first && !queue->files.IsEmpty())
    return true;

  // To another session, once it had its share
  if (stream->slice < quantum)
    return false;
  for (auto other = waiting.Front(); other; other = waiting.After(other))
    if (other != queue)
      return true;
  return false;
}

void Device::Pump(Critical& critical) {
  while (holding < limits.streams) {
    SessionQueue* next = nullptr;
    for (auto queue = waiting.Front(); queue; queue = waiting.After(queue))
      if (!next || queue->served < next->served)
        next = queue;
    if (!next)
      return;

    auto& preferred = limits.listings_first ? next->listings : next->files;
    auto& other = limits.listings_first ? next->files : next->listings;
    const auto stream = preferred.IsEmpty() ? other.PopFront() : preferred.PopFront();
    if (next->IsEmpty())
      waiting.Remove(next);

    stream->queued = false;
    stream->holding = true;
    stream->slice = 0;
    ++holding;
    critical.engine.Schedule(critical, stream);
  }
}

Device* Engine::ResolveHint(const nt::Path& root) {
  // The root directory tells where it is as any file on the volume does. Where it may not be opened, the volume
  // itself is asked, which is the root without the backslash that makes it a directory.
  nt::Handle handle;
  if (!NT_SUCCESS(OpenToAsk(root.String(), handle))) {
    auto volume = root.String();
    volume.pop_back();
    OpenToAsk(volume, handle);
  }
  if (handle)
    return FindVolume(handle.get(), root)->device;

  const Guard guard{lock};
  const auto [device, added] = devices.try_emplace(root.String());
  if (added) {
    device->second.kind = DeviceKind::Unknown;
    device->second.limits = tuning.devices[static_cast<size_t>(DeviceKind::Unknown)];
  }
  return &device->second;
}

Volume* Engine::FindVolume(HANDLE handle, const nt::Path& path) {
  IO_STATUS_BLOCK io_status;
  FILE_FS_DEVICE_INFORMATION information{};
  const auto answered = NT_SUCCESS(NtQueryVolumeInformationFile(handle, &io_status, &information, sizeof(information), FileFsDeviceInformation));
  const auto remote = answered && (information.Characteristics & FILE_REMOTE_DEVICE) != 0;
  const auto removable = answered && (information.Characteristics & FILE_REMOVABLE_MEDIA) != 0;
  const auto root = path.Root().String();

  // What is on another machine is told apart by how it is reached, as the name that the system has for it is one
  // for all of the network. Anything else is by that name. Where the system has none, the root of the path has to
  // do, with the serial number for a path that leads on to another volume.
  std::wstring name;
  std::wstring volume_key;
  if (remote) {
    volume_key = root;
  } else if (name = VolumeNameOf(handle); !name.empty()) {
    volume_key = name;
  } else {
    wchar_t serial[16];
    swprintf_s(serial, L"#%08lX", SerialNumberOf(handle));
    volume_key = root + serial;
  }

  {
    const Guard guard{lock};
    if (const auto known = volumes.find(volume_key); known != volumes.end())
      return &known->second;
  }

  auto kind = DeviceKind::Network;
  auto device_key = ServerOf(root);
  if (!remote) {
    const auto looked = LookAt(name.empty() ? std::wstring_view{root}.substr(0, root.size() - 1) : std::wstring_view{name});
    kind = removable ? DeviceKind::Removable : looked.kind;
    // The volumes of a disk seek on the same disk
    device_key = looked.disk ? L"\\Disk" + std::to_wstring(*looked.disk) : volume_key;
  }

  const Guard guard{lock};
  const auto [device, added] = devices.try_emplace(device_key);
  if (added) {
    device->second.kind = kind;
    device->second.limits = tuning.devices[static_cast<size_t>(kind)];
  }
  auto& volume = volumes.try_emplace(volume_key).first->second;
  volume.device = &device->second;
  // What a server says a file is may be of another volume of it for another file of the share
  volume.identifies = !remote;
  return &volume;
}
