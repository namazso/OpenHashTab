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
#include <WindowsSupport.h>

#include <atomic>

// Fallback for GetSystemTimePreciseAsFileTime, imported by the static CRT but missing on Windows 7.
// Exporting its __imp_ pointer intercepts the import at link time and dispatches dynamically.

namespace {
  using TimeGetter = VOID WINAPI(LPFILETIME);

  VOID WINAPI GetSystemTimePreciseAsFileTimeAnywhere(LPFILETIME time) {
    // Benign race on first call; every thread resolves the same pointer.
    static constinit std::atomic<TimeGetter*> s_function{nullptr};
    auto function = s_function.load(std::memory_order_relaxed);
    if (!function) {
      const auto found = GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetSystemTimePreciseAsFileTime");
      function = found ? reinterpret_cast<TimeGetter*>(reinterpret_cast<void*>(found)) : &GetSystemTimeAsFileTime;
      s_function.store(function, std::memory_order_relaxed);
    }
    function(time);
  }
} // namespace

#ifdef _M_IX86
#define IMPORT_POINTER "__imp__GetSystemTimePreciseAsFileTime@4"
#else
#define IMPORT_POINTER "__imp_GetSystemTimePreciseAsFileTime"
#endif

extern "C" {
extern TimeGetter* const import_pointer __asm__(IMPORT_POINTER);
// Prevent LTO from stripping the symbol since nothing references it directly in C++.
[[gnu::used]] constinit TimeGetter* const import_pointer = &GetSystemTimePreciseAsFileTimeAnywhere;
}
