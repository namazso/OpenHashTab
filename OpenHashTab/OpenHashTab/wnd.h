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
#include "utl.h"

namespace wnd {
  // Guard against stray WM_USER messages from other windows/shell extensions.
  static constexpr auto k_user_magic_wparam = (WPARAM)0x1c725fcfdcbf5843;

  enum UserWindowMessages : UINT {
    WM_USER_HASH_EVENTS = WM_USER,
    WM_USER_VT_FINISHED,
    WM_USER_UPDATE_CHECK_FINISHED,
    WM_USER_EXPORT_FINISHED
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

  // Repositions and resizes dialog controls using the template's AFX_DIALOG_LAYOUT resource.
  class WindowLayoutAdapter {
    struct ItemInfo {
      HWND hwnd;
      LONG original_x;
      LONG original_y;
      LONG original_w;
      LONG original_h;
      LONG scale_x;
      LONG scale_y;
      LONG scale_w;
      LONG scale_h;

      ItemInfo(HWND parent, HWND hwnd, std::span<const SHORT, 4> scale) {
        this->hwnd = hwnd;
        RECT rect;
        GetWindowRect(hwnd, &rect);
        MapWindowPoints(HWND_DESKTOP, parent, (LPPOINT)&rect, 2);
        original_x = rect.left;
        original_y = rect.top;
        original_w = rect.right - rect.left;
        original_h = rect.bottom - rect.top;
        scale_x = scale[0];
        scale_y = scale[1];
        scale_w = scale[2];
        scale_h = scale[3];
      }

      void Adjust(HDWP hdwp, LONG delta_x, LONG delta_y) const {
        // Clamp to non-negative coordinates and sizes.
        const auto x = std::max(0l, original_x + delta_x * scale_x / 100);
        const auto y = std::max(0l, original_y + delta_y * scale_y / 100);
        const auto w = std::max(0l, original_w + delta_x * scale_w / 100);
        const auto h = std::max(0l, original_h + delta_y * scale_h / 100);
        const auto flags = SWP_NOZORDER | SWP_NOREPOSITION | SWP_NOACTIVATE | SWP_NOCOPYBITS;
        DeferWindowPos(hdwp, hwnd, HWND_TOP, x, y, w, h, flags);
      }
    };

    std::vector<ItemInfo> _info;
    HWND _hwnd;
    LONG original_w;
    LONG original_h;

  public:
    WindowLayoutAdapter(HWND parent, int resid) {
      _hwnd = parent;
      RECT rect;
      GetClientRect(parent, &rect);
      original_w = rect.right - rect.left;
      original_h = rect.bottom - rect.top;
      // Resource layout: leading 0 version word, then (x, y, w, h) scale percentages per control.
      const auto layout = utl::GetResource(MAKEINTRESOURCEW(resid), L"AFX_DIALOG_LAYOUT");
      const std::span values{reinterpret_cast<const SHORT*>(layout.data()), layout.size() / sizeof(SHORT)};
      if (values.empty() || values[0] != 0)
        return;
      auto wnd = GetWindow(parent, GW_CHILD);
      for (size_t i = 1; wnd && i + 4 <= values.size(); i += 4, wnd = GetWindow(wnd, GW_HWNDNEXT))
        _info.emplace_back(parent, wnd, values.subspan(i).first<4>());
    }

    void Adjust() const {
      RECT rect;
      GetClientRect(_hwnd, &rect);
      const auto new_w = rect.right - rect.left;
      const auto new_h = rect.bottom - rect.top;
      const auto delta_x = new_w - original_w;
      const auto delta_y = new_h - original_h;
      const auto hdwp = BeginDeferWindowPos(static_cast<int>(_info.size()));
      for (const auto& it : _info)
        it.Adjust(hdwp, delta_x, delta_y);
      EndDeferWindowPos(hdwp);
    }
  };

  // Binds a Win32 DLGPROC to a C++ class with T(HWND, void* init_param) and DlgProc(...).
  // Allocates T on WM_INITDIALOG and deletes it on WM_NCDESTROY.
  template <typename T>
  INT_PTR CALLBACK DlgProcClassBinder(HWND hDlg, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    T* p;
    if (uMsg == WM_INITDIALOG) {
      p = new T(hDlg, (void*)lParam);
      SetWindowLongPtrW(hDlg, GWLP_USERDATA, (LONG_PTR)p);
    } else {
      p = (T*)GetWindowLongPtrW(hDlg, GWLP_USERDATA);
    }
    // Messages can arrive before WM_INITDIALOG.
    const INT_PTR ret = p ? p->DlgProc(uMsg, wParam, lParam) : (INT_PTR)FALSE;
    if (uMsg == WM_NCDESTROY) {
      delete p;
      // Clear user data in case any message arrives after WM_NCDESTROY.
      SetWindowLongPtrW(hDlg, GWLP_USERDATA, 0);
    }
    return ret;
  }

  namespace detail {
    template <typename Dialog>
    INT_PTR CALLBACK DlgProc(HWND hDlg, UINT uMsg, WPARAM wParam, LPARAM lParam) {
      if (uMsg == WM_INITDIALOG)
        lParam = ((LPPROPSHEETPAGEW)lParam)->lParam;
      return DlgProcClassBinder<Dialog>(hDlg, uMsg, wParam, lParam);
    }

    template <typename PropPage>
    UINT CALLBACK Callback(HWND hwnd, UINT msg, LPPROPSHEETPAGEW ppsp) {
      const auto object = (PropPage*)ppsp->lParam;
      UINT ret = 1;

      // msg can also be PSPCB_SI_INITDIALOG (outside the 0..2 range).
      static constexpr const char* k_names[] = {"ADDREF", "RELEASE", "CREATE"};
      DebugMsg(
        "{} {} object {} ppsp {}\n",
        msg < std::size(k_names) ? k_names[msg] : "?",
        static_cast<void*>(hwnd),
        static_cast<void*>(object),
        static_cast<void*>(ppsp)
      );

      switch (msg) {
      case PSPCB_ADDREF:
        object->AddRef(hwnd, ppsp);
        break;
      case PSPCB_RELEASE:
        object->Release(hwnd, ppsp);
        break;
      case PSPCB_CREATE:
        ret = object->Create(hwnd, ppsp);
        break;
      default:
        break;
      }

      return ret;
    }
  } // namespace detail

  // Creates a property sheet page backed by PropPage (AddRef/Create/Release) and Dialog.
  // Typical order: ADDREF -> CREATE -> [WM_INITDIALOG .. WM_NCDESTROY] -> RELEASE.
  // The dialog messages are skipped if the user never opens this tab.
  template <typename PropPage, typename Dialog, typename... Args>
  HPROPSHEETPAGE MakePropPage(PROPSHEETPAGEW psp, Args&&... args) {
    const auto object = new PropPage(std::forward<Args>(args)...);

    psp.pfnDlgProc = &detail::DlgProc<Dialog>;
    psp.pfnCallback = &detail::Callback<PropPage>;

    psp.lParam = (LPARAM)object;

    const auto page = CreatePropertySheetPageW(&psp);

    if (!page)
      delete object;

    return page;
  }

  enum Match : UINT {
    Match_all = 0,
    Match_l = 1 << 0,
    Match_w = 1 << 1,
    Match_wl = 1 << 2,
    Match_wh = 1 << 3,

    Match_wlh = Match_wl | Match_wh,
    Match_lw = Match_l | Match_w,
    Match_lwl = Match_l | Match_wl,
    Match_lwh = Match_l | Match_wh,
    Match_lwlh = Match_l | Match_wlh
  };

  template <typename T>
  class MessageMatcher {
    using fn_t = INT_PTR (T::*)(UINT message, WPARAM wparam, LPARAM lparam);

    fn_t _fn;
    LPARAM _lparam;
    WPARAM _wparam;
    UINT _message;
    UINT _conditions;

  public:
    constexpr MessageMatcher(fn_t fn, UINT message, UINT conditions = 0, WPARAM wparam = 0, LPARAM lparam = 0)
        : _fn(fn)
        , _lparam(lparam)
        , _wparam(wparam)
        , _message(message)
        , _conditions(conditions) {}

    std::optional<INT_PTR> TryRoute(T* c, UINT message, WPARAM wparam, LPARAM lparam) const {
      if (message != _message)
        return std::nullopt;
      // WM_NOTIFY docs say wParam isn't guaranteed to match idFrom.
      if (message == WM_NOTIFY)
        wparam = reinterpret_cast<LPNMHDR>(lparam)->idFrom;
      if (_conditions & Match_l && lparam != _lparam)
        return std::nullopt;
      if (_conditions & Match_wl && LOWORD(wparam) != LOWORD(_wparam))
        return std::nullopt;
      if (_conditions & Match_wh && HIWORD(wparam) != HIWORD(_wparam))
        return std::nullopt;
      // Full WPARAM compare (LOWORD + HIWORD only checks low 32 bits on x64).
      if (_conditions & Match_w && wparam != _wparam)
        return std::nullopt;
      return (c->*_fn)(message, wparam, lparam);
    }
  };

  // Creates a top-level resizable dialog from a child dialog template (such as a property page).
  inline HWND CreateDialogFromChildDialogResourceParam(
    _In_ LPCWSTR template_name,
    _In_opt_ HWND parent,
    _In_opt_ DLGPROC dialog_func,
    _In_ LPARAM init_param
  ) {
    // Prefix of DLGTEMPLATEEX (not defined in Windows SDK headers).
    struct DialogTemplateEx {
      WORD dlgVer;
      WORD signature;
      DWORD helpID;
      DWORD exStyle;
      DWORD style;
    };

    const auto resource = utl::GetResource(template_name, RT_DIALOG);
    if (resource.empty())
      return nullptr;

    // Patch styles in a writable copy of the read-only resource.
    const auto copy = std::make_unique_for_overwrite<std::byte[]>(resource.size());
    std::ranges::copy(resource, copy.get());
    const auto dialog = reinterpret_cast<DLGTEMPLATE*>(copy.get());
    const auto dialog_ex = reinterpret_cast<DialogTemplateEx*>(copy.get());
    const auto is_ex = dialog_ex->signature == 0xFFFF;
    const auto style = is_ex ? &dialog_ex->style : &dialog->style;
    const auto ex_style = is_ex ? &dialog_ex->exStyle : &dialog->dwExtendedStyle;
    *style = WS_POPUPWINDOW | WS_CAPTION | WS_THICKFRAME | DS_SHELLFONT;
    *ex_style = WS_EX_OVERLAPPEDWINDOW | WS_EX_APPWINDOW;

    return CreateDialogIndirectParamW(utl::GetInstance(), dialog, parent, dialog_func, init_param);
  }

} // namespace wnd
