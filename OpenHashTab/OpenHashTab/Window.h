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
#include "Utilities.h"

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <future>
#include <memory>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

namespace wnd {
  // Guard against stray private messages from other windows/shell extensions.
  static constexpr auto k_user_magic_wparam = (WPARAM)0x1c725fcfdcbf5843;

  // Start at WM_APP; dialogs reserve low WM_USER values (DM_GETDEFID, etc.).
  enum AppMessage : UINT {
    WM_APP_HASH_EVENTS = WM_APP,
    WM_APP_VIRUSTOTAL_FINISHED,
    WM_APP_UPDATE_CHECK_FINISHED,
    WM_APP_EXPORT_FINISHED
  };

  // Runs fn on the Win32 threadpool (falling back inline on failure) and posts message when done.
  template <typename Fn>
  std::future<std::invoke_result_t<Fn>> RunInBackground(HWND hwnd, UINT message, Fn fn) {
    struct Task {
      std::packaged_task<std::invoke_result_t<Fn>()> work;
      HWND hwnd;
      UINT message;
    };

    const PTP_SIMPLE_CALLBACK callback = [](PTP_CALLBACK_INSTANCE, void* context) {
      const std::unique_ptr<Task> task{static_cast<Task*>(context)};
      task->work();
      PostMessageW(task->hwnd, task->message, k_user_magic_wparam, 0);
    };

    const auto task = new Task{std::packaged_task<std::invoke_result_t<Fn>()>{std::move(fn)}, hwnd, message};
    auto result = task->work.get_future();
    if (!TrySubmitThreadpoolCallback(callback, task, utl::GetCallbackEnvironment()))
      callback(nullptr, task);
    return result;
  }

#define MAKE_IDC_MEMBER(hwnd, name) HWND _hwnd_##name = GetDlgItem(hwnd, IDC_##name)

  // How a control adapts along one axis when the dialog resizes.
  enum class Follow : uint8_t {
    Stay, // Fixed position and size
    Move, // Anchored to the far edge
    Grow, // Anchored to both edges (stretches)
  };

  struct ControlLayout {
    int id;
    Follow horizontal;
    Follow vertical;
  };

  // Repositions/resizes child controls when a dialog changes size.
  class WindowLayoutAdapter {
    struct Item {
      HWND hwnd;
      RECT original;
      ControlLayout layout;
    };

    HWND _hwnd;
    RECT _original;
    std::vector<Item> _items;

  public:
    WindowLayoutAdapter(HWND parent, std::span<const ControlLayout> layouts)
        : _hwnd(parent) {
      GetClientRect(parent, &_original);
      for (const auto& layout : layouts) {
        const auto control = GetDlgItem(parent, layout.id);
        if (!control)
          continue;
        RECT rect;
        GetWindowRect(control, &rect);
        MapWindowPoints(HWND_DESKTOP, parent, reinterpret_cast<POINT*>(&rect), 2);
        _items.push_back({control, rect, layout});
      }
    }

    void Adjust() const {
      RECT client;
      GetClientRect(_hwnd, &client);
      const auto gained_x = client.right - _original.right;
      const auto gained_y = client.bottom - _original.bottom;
      const auto positions = BeginDeferWindowPos(static_cast<int>(_items.size()));
      for (const auto& [hwnd, original, layout] : _items) {
        // Clamp to non-negative coordinates and sizes.
        const auto x = std::max(0l, original.left + (layout.horizontal == Follow::Move ? gained_x : 0));
        const auto y = std::max(0l, original.top + (layout.vertical == Follow::Move ? gained_y : 0));
        const auto width = std::max(0l, original.right - original.left + (layout.horizontal == Follow::Grow ? gained_x : 0));
        const auto height = std::max(0l, original.bottom - original.top + (layout.vertical == Follow::Grow ? gained_y : 0));
        const auto flags = SWP_NOZORDER | SWP_NOREPOSITION | SWP_NOACTIVATE | SWP_NOCOPYBITS;
        DeferWindowPos(positions, hwnd, HWND_TOP, x, y, width, height, flags);
      }
      EndDeferWindowPos(positions);
    }
  };

  // Binds a Win32 DLGPROC to a C++ class T(HWND, Param&); lparam on WM_INITDIALOG must be Param*.
  // Allocates T on WM_INITDIALOG and deletes it on WM_NCDESTROY.
  template <typename T, typename Param>
  INT_PTR CALLBACK DialogProcClassBinder(HWND dialog, UINT msg, WPARAM wparam, LPARAM lparam) {
    T* instance;
    if (msg == WM_INITDIALOG) {
      instance = new T(dialog, *reinterpret_cast<Param*>(lparam));
      SetWindowLongPtrW(dialog, GWLP_USERDATA, (LONG_PTR)instance);
    } else {
      instance = (T*)GetWindowLongPtrW(dialog, GWLP_USERDATA);
    }
    // Messages can arrive before WM_INITDIALOG.
    const INT_PTR result = instance ? instance->DialogProc(msg, wparam, lparam) : (INT_PTR)FALSE;
    if (msg == WM_NCDESTROY) {
      delete instance;
      // Clear user data in case any message arrives after WM_NCDESTROY.
      SetWindowLongPtrW(dialog, GWLP_USERDATA, 0);
    }
    return result;
  }

  // Creates a top-level resizable dialog from a child DIALOGEX template (such as a property page).
  inline HWND CreateDialogFromChildDialogResourceParam(
    _In_ LPCWSTR template_name,
    _In_opt_ HWND parent,
    _In_opt_ DLGPROC dialog_proc,
    _In_ LPARAM init_param
  ) {
    // Prefix of DLGTEMPLATEEX (not defined in Windows SDK headers).
    struct DialogTemplateEx {
      WORD version;
      WORD signature;
      DWORD help_id;
      DWORD ex_style;
      DWORD style;
    };

    const auto resource = utl::GetResource(template_name, RT_DIALOG);
    if (resource.empty())
      return nullptr;

    // Patch styles in a writable copy of the read-only resource.
    const auto copy = std::make_unique_for_overwrite<std::byte[]>(resource.size());
    std::ranges::copy(resource, copy.get());
    const auto dialog = reinterpret_cast<DialogTemplateEx*>(copy.get());
    assert(dialog->signature == 0xFFFF);
    dialog->style = WS_POPUPWINDOW | WS_CAPTION | WS_THICKFRAME | DS_SHELLFONT;
    dialog->ex_style = WS_EX_OVERLAPPEDWINDOW | WS_EX_APPWINDOW;

    return CreateDialogIndirectParamW(
      utl::GetInstance(),
      reinterpret_cast<const DLGTEMPLATE*>(dialog),
      parent,
      dialog_proc,
      init_param
    );
  }

} // namespace wnd
