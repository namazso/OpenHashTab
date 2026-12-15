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

#include "Localization.h"
#include "MainDialog.h"
#include "Resource.h"
#include "Standalone.h"
#include "Utilities.h"

#include <NtFile.h>

#include <atomic>
#include <cassert>
#include <memory>
#include <new>
#include <utility>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {
  constexpr CLSID k_clsid = {
    0x23b5bdd4,
    0x7669,
    0x42b8,
    {0x9c, 0xdc, 0xbe, 0xeb, 0xc8, 0xa5, 0xba, 0xa9}
  };

  // DLL reference count (COM objects, class factory locks, property pages, standalone dialog threads).
  // Uses LONG + Interlocked* because PROPSHEETPAGEW::pcRefParent modifies it directly.
  LONG s_module_references = 0;

  struct CoTaskMemDeleter {
    static void operator()(void* memory) { CoTaskMemFree(memory); }
  };

  // Heap-allocated copy of input paths owned by the property page (can outlive the shell extension).
  using PagePaths = std::vector<nt::Path>;

  UINT CALLBACK PropertyPageCallback(HWND, UINT msg, LPPROPSHEETPAGEW page) {
    // Always fires on page teardown, even if the user never opened the tab.
    if (msg == PSPCB_RELEASE)
      delete reinterpret_cast<PagePaths*>(page->lParam);
    // Allow page creation (PSPCB_CREATE).
    return 1;
  }

  INT_PTR CALLBACK PropertyPageDialogProc(HWND dialog, UINT msg, WPARAM wparam, LPARAM lparam) {
    // Unwrap lParam from PROPSHEETPAGEW on WM_INITDIALOG.
    if (msg == WM_INITDIALOG)
      lparam = reinterpret_cast<const PROPSHEETPAGEW*>(lparam)->lParam;
    return wnd::DialogProcClassBinder<MainDialog, const PagePaths>(dialog, msg, wparam, lparam);
  }

  DWORD WINAPI StandaloneDialogThread(void* param) {
    const std::unique_ptr<std::vector<nt::Path>> paths{static_cast<std::vector<nt::Path>*>(param)};
    const auto result = RunStandaloneDialog(*paths, nullptr, SW_SHOW);
    InterlockedDecrement(&s_module_references);
    return static_cast<DWORD>(result);
  }

  // Explorer shell extension providing the Hashes property sheet tab and context menu item.
  class ShellExtension final : public IShellExtInit
      , public IShellPropSheetExt
      , public IContextMenu {
    std::atomic<ULONG> _references{1};
    std::vector<nt::Path> _paths;
    // Kept alive for the context menu (menus don't own their bitmaps).
    utl::UniqueBitmap _menu_bitmap;

    ~ShellExtension() { InterlockedDecrement(&s_module_references); }

  public:
    ShellExtension() { InterlockedIncrement(&s_module_references); }

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** object) override {
      if (iid == IID_IUnknown || iid == IID_IShellExtInit) {
        *object = static_cast<IShellExtInit*>(this);
      } else if (iid == IID_IShellPropSheetExt) {
        *object = static_cast<IShellPropSheetExt*>(this);
      } else if (iid == IID_IContextMenu) {
        *object = static_cast<IContextMenu*>(this);
      } else {
        *object = nullptr;
        return E_NOINTERFACE;
      }
      AddRef();
      return S_OK;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return ++_references; }

    ULONG STDMETHODCALLTYPE Release() override {
      const auto references = --_references;
      if (references == 0)
        delete this;
      return references;
    }

    // IShellExtInit
    HRESULT STDMETHODCALLTYPE Initialize(
      _In_opt_ PCIDLIST_ABSOLUTE,
      _In_opt_ IDataObject* data,
      _In_opt_ HKEY
    ) override {
      INITCOMMONCONTROLSEX controls{
        sizeof(INITCOMMONCONTROLSEX),
        ICC_WIN95_CLASSES
      };
      InitCommonControlsEx(&controls);

      ComPtr<IShellItemArray> items;
      if (FAILED(SHCreateShellItemArrayFromDataObject(data, IID_PPV_ARGS(&items))))
        return E_INVALIDARG;

      DWORD file_count = 0;
      if (FAILED(items->GetCount(&file_count)))
        return E_INVALIDARG;

      // The shell may initialize the same instance more than once.
      _paths.clear();
      for (auto i = 0u; i < file_count; i++) {
        ComPtr<IShellItem> item;
        PWSTR name = nullptr;
        if (FAILED(items->GetItemAt(i, &item)) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &name)))
          continue;
        const std::unique_ptr<wchar_t, CoTaskMemDeleter> name_owner{name};

        nt::Path path;
        if (NT_SUCCESS(nt::Path::FromWin32(name, path)))
          _paths.push_back(std::move(path));
      }

      // Return E_FAIL if no filesystem paths were found so Explorer skips this extension.
      return _paths.empty() ? E_FAIL : S_OK;
    }

    // IShellPropSheetExt
    HRESULT STDMETHODCALLTYPE AddPages(
      _In_ LPFNSVADDPROPSHEETPAGE add_page_proc,
      _In_ LPARAM lparam
    ) override {
      // Initialize rejects empty selections, so this is just a defensive guard.
      assert(!_paths.empty());
      if (_paths.empty())
        return S_OK;

      auto paths = std::make_unique<PagePaths>(_paths);

      PROPSHEETPAGEW page{};
      page.dwSize = sizeof(PROPSHEETPAGEW);
      page.dwFlags = PSP_USEREFPARENT | PSP_USETITLE | PSP_USECALLBACK;
      page.hInstance = utl::GetInstance();
      page.pszTemplate = MAKEINTRESOURCEW(IDD_MAIN);
      page.pszTitle = GetString(IDS_HASHES_TAB);
      page.pfnDlgProc = &PropertyPageDialogProc;
      page.lParam = reinterpret_cast<LPARAM>(paths.get());
      page.pfnCallback = &PropertyPageCallback;
      page.pcRefParent = reinterpret_cast<UINT*>(&s_module_references);

      const auto page_handle = CreatePropertySheetPageW(&page);
      if (!page_handle)
        return S_OK;

      // PropertyPageCallback owns paths from here (including if DestroyPropertySheetPage is called).
      (void)paths.release();
      if (!add_page_proc(page_handle, lparam))
        DestroyPropertySheetPage(page_handle);

      return S_OK;
    }

    HRESULT STDMETHODCALLTYPE ReplacePage(
      _In_ EXPPS,
      _In_ LPFNSVADDPROPSHEETPAGE,
      _In_ LPARAM
    ) override {
      return E_NOTIMPL;
    }

    // IContextMenu
    HRESULT STDMETHODCALLTYPE QueryContextMenu(
      _In_ HMENU menu,
      _In_ UINT index,
      _In_ UINT first_command,
      _In_ UINT,
      _In_ UINT flags
    ) override {
      // Skip default-action queries (e.g. double-click) and shortcut menus.
      if (flags & CMF_DEFAULTONLY)
        return S_OK;

      if (flags & CMF_VERBSONLY)
        return S_OK;

      // Don't replace an existing bitmap in case an earlier menu is still using it.
      if (!_menu_bitmap)
        _menu_bitmap = utl::LoadMenuBitmap(IDI_ICON_MAIN);

      MENUITEMINFOW item{};
      item.cbSize = sizeof(item);
      item.fMask = MIIM_ID | MIIM_STRING | MIIM_BITMAP;
      item.wID = first_command;
      item.dwTypeData = const_cast<wchar_t*>(GetString(IDS_HASHES_MENU));
      item.hbmpItem = _menu_bitmap.get();
      InsertMenuItemW(menu, index, TRUE, &item);

      return MAKE_HRESULT(SEVERITY_SUCCESS, FACILITY_NULL, 1);
    }

    HRESULT STDMETHODCALLTYPE InvokeCommand(
      _In_ CMINVOKECOMMANDINFO* info
    ) override {
      if (IS_INTRESOURCE(info->lpVerb) && (UINT)(UINT_PTR)info->lpVerb == 0) {
        auto paths = std::make_unique<std::vector<nt::Path>>(_paths);
        // Hold a module reference and shell process ref until the standalone dialog thread exits.
        InterlockedIncrement(&s_module_references);
        if (!SHCreateThread(&StandaloneDialogThread, paths.get(), CTF_COINIT_STA | CTF_PROCESS_REF | CTF_FREELIBANDEXIT, nullptr)) {
          InterlockedDecrement(&s_module_references);
          return E_FAIL;
        }

        (void)paths.release();
        return S_OK;
      }

      return E_INVALIDARG;
    }

    HRESULT STDMETHODCALLTYPE GetCommandString(
      _In_ UINT_PTR command,
      _In_ UINT type,
      _Reserved_ UINT*,
      _Out_writes_bytes_((type & GCS_UNICODE) ? (size * sizeof(wchar_t)) : size) _When_(!(type & (GCS_VALIDATEA | GCS_VALIDATEW)), _Null_terminated_) CHAR* name,
      _In_ UINT size
    ) override {
      if (0 != command)
        return E_INVALIDARG;

      if (type == GCS_HELPTEXTW) {
        lstrcpynW(reinterpret_cast<LPWSTR>(name), GetString(IDS_HASHES_HELP), static_cast<int>(size));
        return S_OK;
      }

      return E_INVALIDARG;
    }
  };

  // Static singleton; AddRef/Release only track DLL lifetime.
  class ClassFactory final : public IClassFactory {
  public:
    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** object) override {
      if (iid != IID_IUnknown && iid != IID_IClassFactory) {
        *object = nullptr;
        return E_NOINTERFACE;
      }
      *object = static_cast<IClassFactory*>(this);
      AddRef();
      return S_OK;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&s_module_references)); }

    ULONG STDMETHODCALLTYPE Release() override { return static_cast<ULONG>(InterlockedDecrement(&s_module_references)); }

    // IClassFactory
    HRESULT STDMETHODCALLTYPE CreateInstance(_In_opt_ IUnknown* outer, _In_ REFIID iid, _COM_Outptr_ void** object) override {
      *object = nullptr;
      if (outer)
        return CLASS_E_NOAGGREGATION;

      const auto extension = new (std::nothrow) ShellExtension;
      if (!extension)
        return E_OUTOFMEMORY;
      const auto result = extension->QueryInterface(iid, object);
      extension->Release();
      return result;
    }

    HRESULT STDMETHODCALLTYPE LockServer(BOOL lock) override {
      if (lock)
        InterlockedIncrement(&s_module_references);
      else
        InterlockedDecrement(&s_module_references);
      return S_OK;
    }
  };

  constinit ClassFactory s_class_factory;
} // namespace

_Use_decl_annotations_ STDAPI DllCanUnloadNow() {
  return ReadAcquire(&s_module_references) == 0 ? S_OK : S_FALSE;
}

_Use_decl_annotations_ STDAPI DllGetClassObject(
  _In_ REFCLSID clsid,
  _In_ REFIID iid,
  _Outptr_ LPVOID* object
) {
  if (clsid != k_clsid) {
    *object = nullptr;
    return CLASS_E_CLASSNOTAVAILABLE;
  }
  return s_class_factory.QueryInterface(iid, object);
}
