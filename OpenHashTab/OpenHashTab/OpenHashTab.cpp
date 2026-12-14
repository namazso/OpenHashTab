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

#include "Localization.h"
#include "MainDialog.h"
#include "Standalone.h"
#include "utl.h"

#pragma clang diagnostic ignored "-Wdeprecated-dynamic-exception-spec"
#pragma clang diagnostic ignored "-Wreserved-identifier"
#pragma clang diagnostic ignored "-Wmissing-variable-declarations"
#pragma clang diagnostic ignored "-Wglobal-constructors"
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wnon-virtual-dtor"

using namespace ATL;

class COpenHashTabModule : public ATL::CAtlDllModuleT<COpenHashTabModule> {
public:
  DECLARE_LIBID(LIBID_OpenHashTabLib)
};

COpenHashTabModule _AtlModule;

// Explorer shell extension providing the Hashes property sheet tab and context menu item.
class ATL_NO_VTABLE COpenHashTabShlExt : public CComObjectRootEx<CComSingleThreadModel>
    , public CComCoClass<COpenHashTabShlExt, &CLSID_OpenHashTabShlExt>
    , public IShellExtInit
    , public IShellPropSheetExt
    , public IContextMenu {
protected:
  std::vector<nt::Path> _files_raw;

public:
  COpenHashTabShlExt() = default;

  // IShellExtInit
  HRESULT STDMETHODCALLTYPE Initialize(
    _In_opt_ PCIDLIST_ABSOLUTE folder,
    _In_opt_ IDataObject* data,
    _In_opt_ HKEY prog_id
  ) override;

  // IShellPropSheetExt
  HRESULT STDMETHODCALLTYPE AddPages(
    _In_ LPFNSVADDPROPSHEETPAGE add_page_proc,
    _In_ LPARAM lparam
  ) override;

  HRESULT STDMETHODCALLTYPE ReplacePage(
    _In_ EXPPS page_id,
    _In_ LPFNSVADDPROPSHEETPAGE replace_with_proc,
    _In_ LPARAM lparam
  ) override;

  // IContextMenu
  HRESULT STDMETHODCALLTYPE QueryContextMenu(
    _In_ HMENU hmenu,
    _In_ UINT indexMenu,
    _In_ UINT idCmdFirst,
    _In_ UINT idCmdLast,
    _In_ UINT uFlags
  ) override;

  HRESULT STDMETHODCALLTYPE InvokeCommand(
    _In_ CMINVOKECOMMANDINFO* pici
  ) override;

  HRESULT STDMETHODCALLTYPE GetCommandString(
    _In_ UINT_PTR idCmd,
    _In_ UINT uType,
    _Reserved_ UINT* pReserved,
    _Out_writes_bytes_((uType & GCS_UNICODE) ? (cchMax * sizeof(wchar_t)) : cchMax) _When_(!(uType & (GCS_VALIDATEA | GCS_VALIDATEW)), _Null_terminated_) CHAR* pszName,
    _In_ UINT cchMax
  ) override;

  static HRESULT WINAPI UpdateRegistry(_In_ BOOL) noexcept { return S_OK; }

  DECLARE_NOT_AGGREGATABLE(COpenHashTabShlExt)

  BEGIN_COM_MAP(COpenHashTabShlExt)
  COM_INTERFACE_ENTRY(IShellExtInit)
  COM_INTERFACE_ENTRY(IShellPropSheetExt)
  COM_INTERFACE_ENTRY(IContextMenu)
  END_COM_MAP()

  DECLARE_PROTECT_FINAL_CONSTRUCT()

  HRESULT FinalConstruct() { return S_OK; }

  void FinalRelease();
};

class DECLSPEC_UUID("23b5bdd4-7669-42b8-9cdc-beebc8a5baa9") OpenHashTabShlExt;

OBJECT_ENTRY_AUTO(__uuidof(OpenHashTabShlExt), COpenHashTabShlExt)

HRESULT STDMETHODCALLTYPE COpenHashTabShlExt::Initialize(
  _In_opt_ PCIDLIST_ABSOLUTE,
  _In_opt_ IDataObject* data,
  _In_opt_ HKEY
) {
  INITCOMMONCONTROLSEX iccex{
    sizeof(INITCOMMONCONTROLSEX),
    ICC_WIN95_CLASSES
  };
  InitCommonControlsEx(&iccex);

  CComPtr<IShellItemArray> items;
  if (FAILED(SHCreateShellItemArrayFromDataObject(data, IID_PPV_ARGS(&items))))
    return E_INVALIDARG;

  DWORD file_count = 0;
  if (FAILED(items->GetCount(&file_count)))
    return E_INVALIDARG;

  // The shell may initialize the same instance more than once.
  _files_raw.clear();
  for (auto i = 0u; i < file_count; i++) {
    CComPtr<IShellItem> item;
    CComHeapPtr<wchar_t> file_name;
    if (FAILED(items->GetItemAt(i, &item)) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &file_name)))
      continue;

    nt::Path path;
    if (NT_SUCCESS(nt::Path::FromWin32(file_name.m_pData, path)))
      _files_raw.push_back(std::move(path));
  }

  // Return E_FAIL if no filesystem paths were found so Explorer skips this extension.
  return _files_raw.empty() ? E_FAIL : S_OK;
}

void COpenHashTabShlExt::FinalRelease() {
}

// Heap-allocated copy of input paths owned by the property page (can outlive the shell extension).
using PagePaths = std::vector<nt::Path>;

static UINT CALLBACK PropPageCallback(HWND, UINT msg, LPPROPSHEETPAGEW page) {
  // Always fires on page teardown, even if the user never opened the tab.
  if (msg == PSPCB_RELEASE)
    delete reinterpret_cast<PagePaths*>(page->lParam);
  // Allow page creation (PSPCB_CREATE).
  return 1;
}

static INT_PTR CALLBACK PropPageDlgProc(HWND dialog, UINT msg, WPARAM wparam, LPARAM lparam) {
  // Unwrap lParam from PROPSHEETPAGEW on WM_INITDIALOG.
  if (msg == WM_INITDIALOG)
    lparam = reinterpret_cast<const PROPSHEETPAGEW*>(lparam)->lParam;
  return wnd::DlgProcClassBinder<MainDialog, const PagePaths>(dialog, msg, wparam, lparam);
}

HRESULT STDMETHODCALLTYPE COpenHashTabShlExt::AddPages(
  _In_ LPFNSVADDPROPSHEETPAGE add_page_proc,
  _In_ LPARAM lparam
) {
  // Initialize rejects empty selections, so this is just a defensive guard.
  assert(!_files_raw.empty());
  if (_files_raw.empty())
    return S_OK;

  const auto tab_name = GetString(IDS_HASHES_TAB);
  auto paths = std::make_unique<PagePaths>(_files_raw);

  PROPSHEETPAGEW psp{};
  psp.dwSize = sizeof(PROPSHEETPAGEW);
  psp.dwFlags = PSP_USEREFPARENT | PSP_USETITLE | PSP_USECALLBACK;
  psp.hInstance = _AtlBaseModule.GetResourceInstance();
  psp.pszTemplate = MAKEINTRESOURCEW(IDD_OPENHASHTAB_PROPPAGE);
  psp.pszTitle = tab_name;
  psp.pfnDlgProc = &PropPageDlgProc;
  psp.lParam = reinterpret_cast<LPARAM>(paths.get());
  psp.pfnCallback = &PropPageCallback;
  psp.pcRefParent = reinterpret_cast<UINT*>(&_AtlModule.m_nLockCnt);

  const auto hpage = CreatePropertySheetPageW(&psp);
  if (!hpage)
    return S_OK;

  // PropPageCallback owns paths from here (including if DestroyPropertySheetPage is called).
  (void)paths.release();
  if (!add_page_proc(hpage, lparam))
    DestroyPropertySheetPage(hpage);

  return S_OK;
}

HRESULT STDMETHODCALLTYPE COpenHashTabShlExt::ReplacePage(
  _In_ EXPPS,
  _In_ LPFNSVADDPROPSHEETPAGE,
  _In_ LPARAM
) {
  return E_NOTIMPL;
}

HRESULT COpenHashTabShlExt::QueryContextMenu(
  _In_ HMENU hmenu,
  _In_ UINT indexMenu,
  _In_ UINT idCmdFirst,
  _In_ UINT,
  _In_ UINT uFlags
) {
  // Skip default-action queries (e.g. double-click) and shortcut menus.
  if (uFlags & CMF_DEFAULTONLY)
    return S_OK;

  if (uFlags & CMF_VERBSONLY)
    return S_OK;

  InsertMenuW(
    hmenu,
    indexMenu,
    MF_BYPOSITION,
    idCmdFirst,
    GetString(IDS_HASHES_MENU)
  );

  return MAKE_HRESULT(SEVERITY_SUCCESS, FACILITY_NULL, 1);
}

static DWORD WINAPI StandaloneDialogThread(void* param) {
  const std::unique_ptr<std::vector<nt::Path>> files{static_cast<std::vector<nt::Path>*>(param)};
  const auto ret = RunStandaloneDialog(*files, nullptr, SW_SHOW);
  _AtlModule.Unlock();
  return static_cast<DWORD>(ret);
}

HRESULT COpenHashTabShlExt::InvokeCommand(
  _In_ CMINVOKECOMMANDINFO* pici
) {
  if (IS_INTRESOURCE(pici->lpVerb) && (UINT)(UINT_PTR)pici->lpVerb == 0) {
    auto files = std::make_unique<std::vector<nt::Path>>(_files_raw);
    // Hold a module lock and shell process ref until the standalone dialog thread exits.
    _AtlModule.Lock();
    if (!SHCreateThread(&StandaloneDialogThread, files.get(), CTF_COINIT_STA | CTF_PROCESS_REF | CTF_FREELIBANDEXIT, nullptr)) {
      _AtlModule.Unlock();
      return E_FAIL;
    }

    files.release();
    return S_OK;
  }

  return E_INVALIDARG;
}

HRESULT COpenHashTabShlExt::GetCommandString(
  _In_ UINT_PTR idCmd,
  _In_ UINT uType,
  _Reserved_ UINT*,
  _Out_writes_bytes_((uType & GCS_UNICODE) ? (cchMax * sizeof(wchar_t)) : cchMax) _When_(!(uType & (GCS_VALIDATEA | GCS_VALIDATEW)), _Null_terminated_) CHAR* pszName,
  _In_ UINT cchMax
) {
  if (0 != idCmd)
    return E_INVALIDARG;

  if (uType == GCS_HELPTEXTW) {
    lstrcpynW(reinterpret_cast<LPWSTR>(pszName), GetString(IDS_HASHES_HELP), static_cast<int>(cchMax));
    return S_OK;
  }

  return E_INVALIDARG;
}

_Use_decl_annotations_ STDAPI DllCanUnloadNow() {
  return _AtlModule.DllCanUnloadNow();
}

_Use_decl_annotations_ STDAPI DllGetClassObject(
  _In_ REFCLSID rclsid,
  _In_ REFIID riid,
  _Outptr_ LPVOID* ppv
) {
  return _AtlModule.DllGetClassObject(rclsid, riid, ppv);
}

EXTERN_C constexpr IID LIBID_OpenHashTabLib = {
  0x715dae2b,
  0x0063,
  0x4d88,
  {0x8f, 0x94, 0x3d, 0xc0, 0x72, 0xfc, 0x3f, 0xb0}
};

EXTERN_C constexpr CLSID CLSID_OpenHashTabShlExt = {
  0x23b5bdd4,
  0x7669,
  0x42b8,
  {0x9c, 0xdc, 0xbe, 0xeb, 0xc8, 0xa5, 0xba, 0xa9}
};

EXTERN_C BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved);

EXTERN_C BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID reserved) {
  return _AtlModule.DllMain(reason, reserved);
}
