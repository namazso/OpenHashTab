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
#include "MainDialog.h"

#include "Coordinator.h"
#include "Exporter.h"
#include "hash_colors.h"
#include "Settings.h"
#include "SettingsDialog.h"
#include "utl.h"
#include "virustotal.h"
#include "wnd.h"

#include <SumFile.h>

static bool ColorLine(const Settings& settings, LPNMLVCUSTOMDRAW plvcd, HashColorType type) {
  auto& entry = HASH_COLOR_SETTING_MAP[(size_t)type];
  bool was_set = false;
  if (settings.*entry.fg_enabled) {
    was_set = true;
    plvcd->clrText = settings.*entry.fg_color;
  }
  if (settings.*entry.bg_enabled) {
    was_set = true;
    plvcd->clrTextBk = settings.*entry.bg_color;
  }
  return was_set;
}

static HashColorType HashColorTypeForFile(const FileList::File* file, size_t hasher) {
  if (file->GetError() != ERROR_SUCCESS)
    return HashColorType::Error;

  const auto match = file->GetMatchState();
  if (match == FileList::File::MatchState_Mismatch)
    return HashColorType::Mismatch;

  if (match != FileList::File::MatchState_None && static_cast<size_t>(match) == hasher) {
    if (HashAlgorithm::All()[hasher].is_secure)
      return HashColorType::Match;

    return HashColorType::Insecure;
  }
  return HashColorType::Unknown;
}

static const Exporter* GetSelectedExporter(HWND combo) {
  const auto sel = ComboBox_GetCurSel(combo);
  if (sel == CB_ERR)
    return nullptr;
  return reinterpret_cast<const Exporter*>(ComboBox_GetItemData(combo, sel));
}

static std::wstring ListView_GetItemTextStr(HWND hwnd, int item, int subitem) {
  // The longest of what the list shows is a path
  static constexpr auto k_size = UNICODE_STRING_MAX_CHARS + 1;
  const auto pbuf = std::make_unique<wchar_t[]>(k_size);
  pbuf[0] = 0;
  ListView_GetItemText(hwnd, item, subitem, pbuf.get(), k_size);
  return pbuf.get();
}

static std::pair<const FileList::File*, size_t> TaskAlgPairFromLVIndex(HWND list_view, int index) {
  LVITEMW lvitem{
    LVIF_PARAM,
    index};
  ListView_GetItem(list_view, &lvitem);
  if (!lvitem.lParam) // TODO: handle virustotal shit better
    return {nullptr, 0};
  return FileList::File::FromLparam(lvitem.lParam);
}

template <typename Fn>
int CALLBACK ListView_SortItemsTemplate_Helper(LPARAM lParam1, LPARAM lParam2, LPARAM lParamSort) {
  return (*(Fn*)lParamSort)((int)lParam1, (int)lParam2);
}

template <typename Fn>
void ListView_SortItemsTemplate(HWND lv, Fn fn) {
  ListView_SortItemsEx(lv, &ListView_SortItemsTemplate_Helper<Fn>, &fn);
}

MainDialog::MainDialog(HWND hwnd, void* prop_page)
    : _hwnd(hwnd)
    , _prop_page(static_cast<Coordinator*>(prop_page)) {
  _prop_page->RegisterWindow(hwnd);
}

MainDialog::~MainDialog() {
  _prop_page->UnregisterWindow();
}

INT_PTR MainDialog::CustomDrawListView(LPARAM lparam, HWND list) {
  const auto lplvcd = reinterpret_cast<LPNMLVCUSTOMDRAW>(lparam);

  switch (lplvcd->nmcd.dwDrawStage) {
  case CDDS_PREPAINT: // NOLINT(bugprone-branch-clone)
    return CDRF_NOTIFYITEMDRAW;

  case CDDS_ITEMPREPAINT:
    return CDRF_NOTIFYSUBITEMDRAW;

  case CDDS_SUBITEM | CDDS_ITEMPREPAINT: //Before a subitem is drawn
  {
    INT_PTR flags = CDRF_DODEFAULT;

    switch (lplvcd->iSubItem) {
    case ColIndex_Hash: {
      const auto index = static_cast<int>(lplvcd->nmcd.dwItemSpec);
      const auto file_hash = TaskAlgPairFromLVIndex(list, index);
      if (!file_hash.first)
        break; // TODO: handle virustotal shit better
      const auto file = file_hash.first;
      const auto hasher = file_hash.second;
      const auto color_type = HashColorTypeForFile(file, hasher);

      // this is horrible
      const auto dlg = (MainDialog*)GetWindowLongPtrW(GetParent(lplvcd->nmcd.hdr.hwndFrom), GWLP_USERDATA);

      if (ColorLine(dlg->_prop_page->settings, lplvcd, color_type))
        flags |= CDRF_NEWFONT;

      if (dlg->_prop_page->settings.display_monospace.Get()) {
        SelectObject(lplvcd->nmcd.hdc, dlg->_mono_font.get());
        flags |= CDRF_NEWFONT;
      }

      break;
    }
    default:
      break;
    }

    return flags;
  }

  default:
    break;
  }
  return CDRF_DODEFAULT;
}

void MainDialog::AddItemToFileList(LPCWSTR filename, LPCWSTR algorithm, LPCWSTR hash, LPARAM lparam) {
  const auto list = _hwnd_HASH_LIST;
  LVITEMW lvitem{
    LVIF_PARAM,
    INT_MAX,
    0,
    0,
    0,
    const_cast<LPWSTR>(L"")};
  lvitem.lParam = lparam;
  const auto item = ListView_InsertItem(list, &lvitem);
  lvitem = {};
  lvitem.iSubItem = ColIndex_Filename;
  lvitem.pszText = const_cast<LPWSTR>(filename);
  SendNotifyMessageW(list, LVM_SETITEMTEXT, (WPARAM)item, (LPARAM)&lvitem);
  lvitem.iSubItem = ColIndex_Algorithm;
  lvitem.pszText = const_cast<LPWSTR>(algorithm);
  SendNotifyMessageW(list, LVM_SETITEMTEXT, (WPARAM)item, (LPARAM)&lvitem);
  lvitem.iSubItem = ColIndex_Hash;
  lvitem.pszText = const_cast<LPWSTR>(hash);
  SendNotifyMessageW(list, LVM_SETITEMTEXT, (WPARAM)item, (LPARAM)&lvitem);
}

void MainDialog::ListDoubleClick(int item, int subitem) {
  if (item == -1)
    return;
  const auto list = _hwnd_HASH_LIST;
  // It's possible it will hold an error message
  const auto hash = ListView_GetItemTextStr(list, item, ColIndex_Hash);
  if (subitem == ColIndex_Hash) {
    CopyToClipboard(hash);
  } else {
    const auto name = ListView_GetItemTextStr(list, item, ColIndex_Filename);
    CopyToClipboard(std::wstring{hash} + L" *" + name);
  }
}

void MainDialog::ListPopupMenu(POINT pt) {
  const auto list = _hwnd_HASH_LIST;

  const auto count = ListView_GetItemCount(list);
  if (!count)
    return;

  LVHITTESTINFO lvhtinfo = {pt};
  const auto item = ListView_HitTest(list, &lvhtinfo);

  MapWindowPoints(list, HWND_DESKTOP, &pt, 1);
  const auto menu = CreatePopupMenu();

#define CTLSTR(name) IDM_##name, utl::GetString(IDS_##name).c_str()

  AppendMenuW(menu, 0, CTLSTR(COPY_HASH));
  AppendMenuW(menu, 0, CTLSTR(COPY_LINE));
  AppendMenuW(menu, 0, CTLSTR(COPY_NAME));
  AppendMenuW(menu, 0, CTLSTR(COPY_ALL));

#undef CTLSTR

  const auto selection = (int)TrackPopupMenuEx(
    menu,
    TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RETURNCMD,
    pt.x,
    pt.y,
    _hwnd,
    nullptr
  );

  DestroyMenu(menu);

  if (!selection)
    return;

  if (selection != IDM_COPY_ALL && item == -1)
    return;

  if (selection == IDM_COPY_HASH || selection == IDM_COPY_NAME) {
    const auto col = selection == IDM_COPY_HASH ? ColIndex_Hash : ColIndex_Filename;
    CopyToClipboard(ListView_GetItemTextStr(list, item, col));
  } else if (selection == IDM_COPY_LINE) {
    const auto str = ListView_GetItemTextStr(list, item, ColIndex_Filename)
                     + L"\t" + ListView_GetItemTextStr(list, item, ColIndex_Algorithm)
                     + L"\t" + ListView_GetItemTextStr(list, item, ColIndex_Hash);
    CopyToClipboard(str);
  } else {
    std::wstringstream clipboard;
    for (auto i = 0; i < count; ++i) {
      clipboard
        << ListView_GetItemTextStr(list, i, ColIndex_Filename) << L"\t"
        << ListView_GetItemTextStr(list, i, ColIndex_Algorithm) << L"\t"
        << ListView_GetItemTextStr(list, i, ColIndex_Hash) << L"\r\n";
    }
    CopyToClipboard(clipboard.str());
  }
}

void MainDialog::ListSort(ColIndex col, bool desc) {
  const auto lv = _hwnd_HASH_LIST;
  if (col == ColIndex_Hash) {
    ListView_SortItemsTemplate(lv, [lv, desc](int idx1, int idx2) -> int {
      int color1 = -1;
      int color2 = -1;
      const auto pair1 = TaskAlgPairFromLVIndex(lv, idx1);
      const auto pair2 = TaskAlgPairFromLVIndex(lv, idx2);
      if (pair1.first)
        color1 = (int)HashColorTypeForFile(pair1.first, pair1.second);
      if (pair2.first)
        color2 = (int)HashColorTypeForFile(pair2.first, pair2.second);
      return (color1 < color2 ? -1 : color1 == color2 ? 0
                                                      : 1)
             * (desc ? -1 : 1);
    });
  } else {
    ListView_SortItemsTemplate(lv, [lv, col, desc](int idx1, int idx2) -> int {
      const auto str1 = ListView_GetItemTextStr(lv, idx1, col);
      const auto str2 = ListView_GetItemTextStr(lv, idx2, col);
      return str1.compare(str2) * (desc ? -1 : 1);
    });
  }
}

std::string MainDialog::GetSumfileAsString(const Exporter* exporter, bool for_clipboard) {
  std::list<const FileList::File*> files;
  for (const auto& file : _prop_page->GetFiles())
    files.push_back(&file);
  return exporter->GetExportString(&_prop_page->settings, for_clipboard, files);
}

std::vector<std::vector<uint8_t>> MainDialog::FindHashes(std::wstring_view text) const {
  std::vector<std::vector<uint8_t>> hashes;
  if (!_prop_page->settings.check_strict) {
    const std::span bytes{reinterpret_cast<const uint8_t*>(text.data()), text.size() * sizeof(wchar_t)};
    sumfile::FindDigests(bytes, sumfile::Encoding::Utf16LE, [&](const sumfile::Digest& digest) {
      const auto found = digest.View();
      hashes.emplace_back(found.begin(), found.end());
    });
    return hashes;
  }

  static constexpr std::wstring_view whitespace = L" \t\r\n";
  const auto begin = text.find_first_not_of(whitespace);
  if (begin == text.npos)
    return hashes;
  auto hash = utl::HashStringToBytes(text.substr(begin, text.find_last_not_of(whitespace) + 1 - begin));
  if (!hash.empty())
    hashes.push_back(std::move(hash));
  return hashes;
}

void MainDialog::CopyToClipboard(std::wstring_view text) {
  const auto error = utl::SetClipboardText(_hwnd, text);
  if (error == ERROR_SUCCESS)
    SetTempStatus(utl::GetString(IDS_COPIED).c_str(), 1000);
  else
    utl::ErrorMessageBox(_hwnd, IDS_COPY_FAILED, error);
}

void MainDialog::SetTempStatus(LPCWSTR status, UINT time) {
  _temporary_status = true;
  SetWindowTextW(_hwnd_STATIC_PROCESSING, status);
  SetTimer(_hwnd, k_status_update_timer_id, time, nullptr);
}

void MainDialog::UpdateDefaultStatus(bool force_reset) {
  if (force_reset)
    _temporary_status = false;

  if (!_temporary_status) {
    const auto msg = _finished ? IDS_DONE : IDS_PROCESSING;
    SetWindowTextW(_hwnd_STATIC_PROCESSING, utl::GetString(msg).c_str());
  }
}

LRESULT CALLBACK MainDialog::HashEditSubclassProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, UINT_PTR id, DWORD_PTR ref) {
  if (msg == WM_NCDESTROY)
    RemoveWindowSubclass(hwnd, &HashEditSubclassProc, id);

  if (msg != WM_PASTE)
    return DefSubclassProc(hwnd, msg, wparam, lparam);

  const auto dialog = reinterpret_cast<MainDialog*>(ref);
  dialog->_pasting = true;
  const auto ret = DefSubclassProc(hwnd, msg, wparam, lparam);
  dialog->_pasting = false;
  return ret;
}

INT_PTR MainDialog::DlgProc(UINT msg, WPARAM wparam, LPARAM lparam) {
  DebugMsg("DlgProc uMsg: %04X wParam: %08X lParam: %016X\n", msg, wparam, lparam);

  // clang-format off
  constexpr static wnd::MessageMatcher<MainDialog> matchers[] = {
    { &MainDialog::OnInitDialog,        WM_INITDIALOG },
    { &MainDialog::OnClose,             WM_CLOSE },
    { &MainDialog::OnNeedAdjust,        WM_WINDOWPOSCHANGING },
    { &MainDialog::OnNeedAdjust,        WM_WINDOWPOSCHANGED },
    { &MainDialog::OnHashEvents,        wnd::WM_USER_HASH_EVENTS, wnd::Match_w, wnd::k_user_magic_wparam },
    { &MainDialog::OnVTFinished,        wnd::WM_USER_VT_FINISHED, wnd::Match_w, wnd::k_user_magic_wparam },
    { &MainDialog::OnExportFinished,    wnd::WM_USER_EXPORT_FINISHED, wnd::Match_w, wnd::k_user_magic_wparam },
    { &MainDialog::OnStatusUpdateTimer, WM_TIMER,   wnd::Match_w,   k_status_update_timer_id },
    { &MainDialog::OnHashListNotify,    WM_NOTIFY,  wnd::Match_w,   IDC_HASH_LIST },
    { &MainDialog::OnHashEditChanged,   WM_COMMAND, wnd::Match_wlh, MAKELONG(IDC_EDIT_HASH, EN_CHANGE) },
    { &MainDialog::OnClipboardClicked,  WM_COMMAND, wnd::Match_wlh, MAKELONG(IDC_BUTTON_CLIPBOARD, BN_CLICKED) },
    { &MainDialog::OnSettingsClicked,   WM_COMMAND, wnd::Match_wlh, MAKELONG(IDC_BUTTON_SETTINGS, BN_CLICKED) },
    { &MainDialog::OnExportClicked,     WM_COMMAND, wnd::Match_wlh, MAKELONG(IDC_BUTTON_EXPORT, BN_CLICKED) },
    { &MainDialog::OnCancelClicked,     WM_COMMAND, wnd::Match_wlh, MAKELONG(IDC_BUTTON_CANCEL, BN_CLICKED) },
    { &MainDialog::OnVTClicked,         WM_COMMAND, wnd::Match_wlh, MAKELONG(IDC_BUTTON_VT, BN_CLICKED) },
    { &MainDialog::OnSummaryClicked,    WM_COMMAND, wnd::Match_wlh, MAKELONG(IDC_BUTTON_SUMMARY, BN_CLICKED) },
    { &MainDialog::OnEditColor,         WM_CTLCOLOREDIT, wnd::Match_all, 0 },
  };
  // clang-format on

  INT_PTR ret = FALSE;
  if (RouteMessage(this, std::begin(matchers), std::end(matchers), msg, wparam, lparam, ret))
    return ret;

  return FALSE;
}

INT_PTR MainDialog::OnInitDialog(UINT, WPARAM, LPARAM) {
  const auto icon = LoadIconW(utl::GetInstance(), MAKEINTRESOURCEW(IDI_ICON1));
  SendMessageW(_hwnd, WM_SETICON, ICON_BIG, (LPARAM)icon);

  utl::SetFontForChildren(_hwnd, _font.get());

  _summary_icon = utl::SetIconButton(_hwnd_BUTTON_SUMMARY, IDI_ICON_SUM);
  _vt_icon = utl::SetIconButton(_hwnd_BUTTON_VT, IDI_ICON_VT);
  _settings_icon = utl::SetIconButton(_hwnd_BUTTON_SETTINGS, IDI_ICON_COG);

  // The icon buttons draw no text, theirs is the name that screen readers announce.
  utl::SetWindowTextStringFromTable(_hwnd_BUTTON_SUMMARY, IDS_SUMMARY_BTN);
  utl::SetWindowTextStringFromTable(_hwnd_BUTTON_VT, IDS_VT_BTN);
  utl::SetWindowTextStringFromTable(_hwnd_BUTTON_SETTINGS, IDS_SETTINGS_BTN);

  utl::SetWindowTextStringFromTable(_hwnd_STATIC_CHECK_AGAINST, IDS_CHECK_AGAINST);
  utl::SetWindowTextStringFromTable(_hwnd_STATIC_EXPORT_TO, IDS_EXPORT_TO);
  utl::SetWindowTextStringFromTable(_hwnd_BUTTON_EXPORT, IDS_EXPORT_BTN);
  utl::SetWindowTextStringFromTable(_hwnd_STATIC_PROCESSING, IDS_PROCESSING);
  utl::SetWindowTextStringFromTable(_hwnd_BUTTON_CLIPBOARD, IDS_EXPORT_COPY);
  utl::SetWindowTextStringFromTable(_hwnd_BUTTON_CANCEL, IDS_STOP);

  SendMessageW(_hwnd_HASH_LIST, LVM_SETTEXTBKCOLOR, 0, CLR_NONE);
  SendMessageW(_hwnd_HASH_LIST, LVM_SETEXTENDEDLISTVIEWSTYLE, 0, LVS_EX_FULLROWSELECT);

  // we put the string table ID in the text length field, to fix it up later
  LVCOLUMN cols[] =
    {
      {LVCF_FMT | LVCF_WIDTH | LVCF_TEXT, LVCFMT_LEFT, utl::GetDPIScaledPixels(_hwnd,  140), nullptr,  IDS_FILENAME},
      {LVCF_FMT | LVCF_WIDTH | LVCF_TEXT, LVCFMT_LEFT, utl::GetDPIScaledPixels(_hwnd,   80), nullptr, IDS_ALGORITHM},
      {LVCF_FMT | LVCF_WIDTH | LVCF_TEXT, LVCFMT_LEFT, utl::GetDPIScaledPixels(_hwnd, 1100), nullptr,      IDS_HASH},
  };

  for (auto i = 0u; i < std::size(cols); ++i) {
    auto& col = cols[i];
    const auto wstr = utl::GetString(col.cchTextMax);
    col.pszText = const_cast<LPWSTR>(wstr.c_str());
    ListView_InsertColumn(_hwnd_HASH_LIST, i, &cols[i]);
  }

  SendMessageW(_hwnd_PROGRESS, PBM_SETRANGE32, 0, Coordinator::k_progress_resolution);

  SetWindowSubclass(_hwnd_EDIT_HASH, &HashEditSubclassProc, 0, reinterpret_cast<DWORD_PTR>(this));

  if (_prop_page->settings.autoenable) {
    const auto clip = utl::GetClipboardText(_hwnd);
    // just ignore stupid long clibpoard contents
    if (clip.size() < std::numeric_limits<short>::max()) {
      const auto algorithms = HashAlgorithm::All();
      auto& enabled = _prop_page->enabled_algorithms;
      bool size_found[HashAlgorithm::k_max_digest_size + 1]{};
      bool size_enabled[HashAlgorithm::k_max_digest_size + 1]{};
      for (const auto& hash : FindHashes(clip))
        if (hash.size() < std::size(size_found))
          size_found[hash.size()] = true;
      for (const auto& algo : algorithms)
        if (enabled[algo.id])
          size_enabled[algo.digest_size] = true;
      const auto autoenable = [&](const HashAlgorithm& algo) {
        return size_found[algo.digest_size] && !(_prop_page->settings.autoenable_if_none && size_enabled[algo.digest_size]);
      };
      if (std::any_of(std::begin(algorithms), std::end(algorithms), autoenable))
        for (const auto& algo : algorithms) {
          if (autoenable(algo))
            enabled[algo.id] = true;
          else if (_prop_page->settings.autoenable_exclusive && !size_found[algo.digest_size])
            enabled[algo.id] = false;
        }
    }
  }

  // The files are found and hashed elsewhere from here on. What comes of that is told by messages.
  _prop_page->Start();

  return FALSE;
}

void MainDialog::FileFinished(const FileList::File& file) {
  if (const auto error = file.GetError(); error == ERROR_SUCCESS) {
    switch (file.GetMatchState()) {
    case FileList::File::MatchState_None:
      ++_count_unknown;
      break;
    case FileList::File::MatchState_Mismatch:
      ++_count_mismatch;
      break;
    default:
      ++_count_match;
      break;
    }

    for (auto i = 0u; i < HashAlgorithm::k_count; ++i) {
      const auto result = file.GetHash(i);
      if (!result.empty()) {
        const auto hash_str = utl::HashBytesToString<wchar_t>(result, _prop_page->settings.display_uppercase);
        const auto tname = utl::UTF8ToWide(HashAlgorithm::All()[i].name);
        AddItemToFileList(file.GetDisplayName().c_str(), tname.c_str(), hash_str.c_str(), file.ToLparam(i));
      }
    }
  } else {
    ++_count_error;
    AddItemToFileList(
      file.GetDisplayName().c_str(),
      utl::GetString(IDS_ERROR).c_str(),
      utl::ErrorToString(error).c_str(),
      file.ToLparam(0)
    );
  }
}

INT_PTR MainDialog::OnHashEvents(UINT, WPARAM, LPARAM) {
  if (_prop_page->Process())
    AllFilesFinished();
  else if (!_finished)
    SendMessageW(_hwnd_PROGRESS, PBM_SETPOS, _prop_page->GetProgress(), 0);
  return FALSE;
}

void MainDialog::AllFilesFinished() {
  // Only now is it known what the files were hashed with, as a sumfile may be of an algorithm that is not enabled
  for (const auto& exporter : Exporter::k_exporters)
    if (exporter->IsEnabled(_prop_page->enabled_algorithms)) {
      const auto item = ComboBox_AddString(_hwnd_COMBO_EXPORT, utl::UTF8ToWide(exporter->GetName()).c_str());
      ComboBox_SetItemData(_hwnd_COMBO_EXPORT, item, exporter);
    }

  ComboBox_SetCurSel(_hwnd_COMBO_EXPORT, 0);

  if (_prop_page->IsSumfile())
    utl::SetWindowTextStringFromTable(_hwnd_STATIC_SUMFILE, IDS_SUMFILE);

  if (_prop_page->GetFiles().size() == 1)
    ListView_SetColumnWidth(_hwnd_HASH_LIST, ColIndex_Filename, 0);

  for (const auto& file : _prop_page->GetFiles())
    FileFinished(file);

  _finished = true;

  // We only enable settings button after processing is done because changing enabled algorithms could result
  // in much more problems
  Button_Enable(_hwnd_BUTTON_SETTINGS, true);
  Button_Enable(_hwnd_BUTTON_EXPORT, true);
  Button_Enable(_hwnd_BUTTON_CLIPBOARD, true);

  if (_count_error != _prop_page->GetFiles().size() && detail::GetMachineSettingDWORD("ForceDisableVT", 0) == 0)
    Button_Enable(_hwnd_BUTTON_VT, true);

  Button_Enable(_hwnd_BUTTON_SUMMARY, true);

  Edit_Enable(_hwnd_EDIT_HASH, true);

  ShowWindow(_hwnd_PROGRESS, 0);
  ShowWindow(_hwnd_BUTTON_CANCEL, 0);

  UpdateDefaultStatus();

  const auto clip = utl::GetClipboardText(_hwnd);
  // just ignore stupid long clipboard contents
  if (clip.size() < std::numeric_limits<short>::max() && !FindHashes(clip).empty()) {
    _pasting = true;
    SetWindowTextW(_hwnd_EDIT_HASH, (clip.c_str()));
    OnHashEditChanged(0, 0, 0); // fake a change as if the user pasted it
    _pasting = false;
  }

  ListSort(ColIndex_Filename, false);
}

INT_PTR MainDialog::OnStatusUpdateTimer(UINT, WPARAM, LPARAM) {
  KillTimer(_hwnd, k_status_update_timer_id);
  UpdateDefaultStatus(true);
  return FALSE;
}

INT_PTR MainDialog::OnHashListNotify(UINT, WPARAM, LPARAM lparam) {
  const auto phdr = reinterpret_cast<LPNMHDR>(lparam);
  switch (phdr->code) {
  case NM_CUSTOMDRAW:
    SetWindowLongPtrW(_hwnd, DWLP_MSGRESULT, CustomDrawListView(lparam, _hwnd_HASH_LIST));
    return TRUE;

  case NM_DBLCLK: {
    const auto lpnmia = reinterpret_cast<LPNMITEMACTIVATE>(lparam);
    LVHITTESTINFO lvhtinfo = {lpnmia->ptAction};
    ListView_SubItemHitTest(_hwnd_HASH_LIST, &lvhtinfo);
    ListDoubleClick(lvhtinfo.iItem, lvhtinfo.iSubItem);
    break;
  }

  case NM_RCLICK:
    ListPopupMenu(reinterpret_cast<LPNMITEMACTIVATE>(lparam)->ptAction);
    break;

  case LVN_COLUMNCLICK: {
    const auto plv = (LPNMLISTVIEW)lparam;
    const auto col = (ColIndex)plv->iSubItem;
    if (_last_sort_col != col)
      _last_sort_asc = false; // when sorting by new column, always start with ascending
    _last_sort_col = col;
    _last_sort_asc ^= 1;
    ListSort(col, !_last_sort_asc);
    break;
  }

  default:
    break;
  }
  return FALSE;
}

INT_PTR MainDialog::OnExportClicked(UINT, WPARAM, LPARAM) {
  const auto exporter = GetSelectedExporter(_hwnd_COMBO_EXPORT);
  if (exporter && !_prop_page->GetFiles().empty()) {
    const auto ext = utl::UTF8ToWide(exporter->GetExtension());
    const auto [directory, basename] = _prop_page->GetSumfileDefaultSavePathAndBaseName();
    const auto name = basename + L"." + ext;
    const auto is_shift = !!HIBYTE(GetKeyState(VK_SHIFT));
    const auto sumfile_path = is_shift && !directory.IsEmpty()
                                ? directory / name
                                : utl::SaveDialog(_hwnd, directory, name.c_str());
    if (!sumfile_path.IsEmpty()) {
      // Not written here, as where it goes may take its time to answer
      Button_Enable(_hwnd_BUTTON_EXPORT, false);
      _export_status = wnd::RunInBackground(
        _hwnd,
        wnd::WM_USER_EXPORT_FINISHED,
        [path = sumfile_path, content = GetSumfileAsString(exporter, false)] {
          return nt::WriteFile(path, std::as_bytes(std::span{content}));
        }
      );
    }
  }

  return FALSE;
}

INT_PTR MainDialog::OnExportFinished(UINT, WPARAM, LPARAM) {
  if (!_export_status.valid())
    return FALSE;

  Button_Enable(_hwnd_BUTTON_EXPORT, true);
  if (const auto status = _export_status.get(); !NT_SUCCESS(status))
    utl::ErrorMessageBox(_hwnd, IDS_SAVE_FAILED, RtlNtStatusToDosError(status));
  if (_closing)
    DestroyWindow(_hwnd);

  return FALSE;
}

INT_PTR MainDialog::OnCancelClicked(UINT, WPARAM, LPARAM) {
  _prop_page->Cancel();

  return FALSE;
}

INT_PTR MainDialog::OnVTClicked(UINT, WPARAM, LPARAM) {
  if (vt::CheckForToS(&_prop_page->settings, _hwnd)) {
    std::list<const FileList::File*> l;
    for (const auto& f : _prop_page->GetFiles())
      if (!f.GetError())
        l.push_back(&f);
    const HashAlgorithm::Id algos[] = {
      HashAlgorithm::Sha256,
      HashAlgorithm::Sha1,
      HashAlgorithm::Md5};
    const auto algo = std::find_if(std::begin(algos), std::end(algos), [&](const HashAlgorithm::Id v) {
      const auto has_hash = [v](const FileList::File* f) { return !f->GetHash(v).empty(); };
      return std::all_of(l.begin(), l.end(), has_hash);
    });
    if (algo == std::end(algos)) {
      MessageBoxW(
        _hwnd,
        utl::GetString(IDS_VT_NO_HASH).c_str(),
        utl::GetString(IDS_ERROR).c_str(),
        MB_ICONERROR | MB_OK
      );
    } else {
      Button_Enable(_hwnd_BUTTON_VT, false);
      _vt_algorithm = *algo;
      _vt_reports = wnd::RunInBackground(_hwnd, wnd::WM_USER_VT_FINISHED, [query = vt::MakeQuery(l, _vt_algorithm)] {
        return vt::Query(query);
      });
    }
  }

  return FALSE;
}

INT_PTR MainDialog::OnVTFinished(UINT, WPARAM, LPARAM) {
  if (!_vt_reports.valid())
    return FALSE;

  try {
    const auto reports = _vt_reports.get();
    for (const auto& file : _prop_page->GetFiles()) {
      if (file.GetError())
        continue;
      const auto report = reports.find(utl::HashBytesToString<char>(file.GetHash(_vt_algorithm)));
      if (report == reports.end())
        continue;
      const auto& r = report->second;
      AddItemToFileList(
        file.GetDisplayName().c_str(),
        r.found ? utl::FormatString(L"VT (%d/%d)", r.positives, r.total).c_str() : L"VT",
        r.found ? utl::UTF8ToWide(r.permalink.c_str()).c_str() : utl::GetString(IDS_VT_NOT_FOUND).c_str(),
        (LPARAM)0
      );
    }
  } catch (const std::runtime_error& e) {
    Button_Enable(_hwnd_BUTTON_VT, true);
    MessageBoxW(
      _hwnd,
      utl::UTF8ToWide(e.what()).c_str(),
      utl::GetString(IDS_ERROR).c_str(),
      MB_ICONERROR | MB_OK
    );
  }

  return FALSE;
}

INT_PTR MainDialog::OnSummaryClicked(UINT, WPARAM, LPARAM) {
  const std::pair<UINT, unsigned> categories[] = {
    {   IDS_MATCH_GROUP,    _count_match},
    {IDS_MISMATCH_GROUP, _count_mismatch},
    { IDS_UNKNOWN_GROUP,  _count_unknown},
    {   IDS_ERROR_GROUP,    _count_error},
  };

  const auto line = utl::GetString(IDS_SUMMARY_LINE);
  std::wstring msg;
  for (const auto& [label, count] : categories) {
    if (!msg.empty())
      msg += L"\r\n";
    msg += utl::FormatString(line.c_str(), utl::GetPlainString(label).c_str(), count);
  }
  MessageBoxW(_hwnd, msg.c_str(), utl::GetString(IDS_SUMMARY).c_str(), MB_OK);
  return TRUE;
}

INT_PTR MainDialog::OnClose(UINT, WPARAM, LPARAM) {
  // we should never ever receive WM_CLOSE when running as a property sheet, so DestroyWindow is safe here.
  // The process may end with the window, so what is being exported is written before it goes.
  if (_export_status.valid()) {
    _closing = true;
    ShowWindow(_hwnd, SW_HIDE);
  } else {
    DestroyWindow(_hwnd);
  }

  return FALSE;
}

INT_PTR MainDialog::OnNeedAdjust(UINT, WPARAM, LPARAM) {
  _adapter.Adjust();

  return FALSE;
}

INT_PTR MainDialog::OnHashEditChanged(UINT, WPARAM, LPARAM) {
  const auto hashes = FindHashes(utl::GetWindowTextString(_hwnd_EDIT_HASH));

  const FileList::File* match_file = nullptr;
  const HashAlgorithm* match_algorithm = nullptr;
  for (const auto& file : _prop_page->GetFiles())
    for (const auto& algorithm : HashAlgorithm::All()) {
      const auto result = file.GetHash(algorithm.id);
      const auto is_result = [&](const std::vector<uint8_t>& hash) { return std::ranges::equal(hash, result); };
      if (result.empty() || std::ranges::none_of(hashes, is_result))
        continue;
      if (!match_algorithm || (algorithm.is_secure && !match_algorithm->is_secure)) {
        match_file = &file;
        match_algorithm = &algorithm;
      }
    }

  if (!hashes.empty() && _prop_page->settings.check_autoformat && _pasting) {
    _pasting = false;
    const auto hash = match_file ? match_file->GetHash(match_algorithm->id) : std::span<const uint8_t>{hashes.front()};
    const auto hash_str = utl::HashBytesToString<wchar_t>(hash, _prop_page->settings.display_uppercase);
    SetWindowTextW(_hwnd_EDIT_HASH, hash_str.c_str());
  }
  HashColorType color = HashColorType::Unknown;
  std::wstring text{};
  if (match_file) {
    color = match_algorithm->is_secure ? HashColorType::Match : HashColorType::Insecure;
    text = utl::UTF8ToWide(match_algorithm->name) + L" / " + match_file->GetDisplayName();
  } else if (!hashes.empty()) {
    color = HashColorType::Mismatch;
    text = utl::GetString(IDS_NOMATCH);
  }

  SetWindowTextW(_hwnd_STATIC_CHECK_RESULT, text.c_str());
  _check_against_color = color;
  //RedrawWindow(_hwnd_EDIT_HASH, nullptr, nullptr, 0);
  InvalidateRect(_hwnd_EDIT_HASH, nullptr, FALSE);

  return FALSE;
}

INT_PTR MainDialog::OnEditColor(UINT, WPARAM wparam, LPARAM lparam) {
  const auto dc = (HDC)wparam;
  const auto wnd = (HWND)lparam;
  if (wnd == _hwnd_EDIT_HASH) {
    const auto& color = HASH_COLOR_SETTING_MAP[(size_t)_check_against_color];
    const auto bg_enabled = (_prop_page->settings.*(color.bg_enabled)).Get();
    const auto bg_color = (_prop_page->settings.*(color.bg_color)).Get();
    const auto fg_enabled = (_prop_page->settings.*(color.fg_enabled)).Get();
    const auto fg_color = (_prop_page->settings.*(color.fg_color)).Get();

    SetBkMode(dc, TRANSPARENT);
    auto bg_brush = GetStockBrush(DC_BRUSH);
    if (bg_enabled) {
      bg_brush = CreateSolidBrush(bg_color);
      _check_against_brush.reset(bg_brush);
    }

    if (fg_enabled)
      SetTextColor(dc, fg_color);

    return (INT_PTR)bg_brush;
  }

  return FALSE;
}

INT_PTR MainDialog::OnClipboardClicked(UINT, WPARAM, LPARAM) {
  const auto exporter = GetSelectedExporter(_hwnd_COMBO_EXPORT);
  if (!_prop_page->GetFiles().empty() && exporter) {
    const auto str = GetSumfileAsString(exporter, true);
    CopyToClipboard(utl::UTF8ToWide(str.c_str()));
  }

  return FALSE;
}

INT_PTR MainDialog::OnSettingsClicked(UINT, WPARAM, LPARAM) {
  DialogBoxParamW(
    ATL::_AtlBaseModule.GetResourceInstance(),
    MAKEINTRESOURCEW(IDD_SETTINGS),
    _hwnd,
    &wnd::DlgProcClassBinder<SettingsDialog>,
    reinterpret_cast<LPARAM>(&_prop_page->settings)
  );

  return FALSE;
}
