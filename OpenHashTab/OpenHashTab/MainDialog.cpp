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
  auto& entry = HASH_COLOR_SETTING_MAP[std::to_underlying(type)];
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

static HashColorType HashColorTypeForFile(const FileList::File* file, HashAlgorithm::Id algorithm) {
  if (file->GetError() != ERROR_SUCCESS)
    return HashColorType::Error;

  const auto& verification = file->GetVerification();
  if (verification.matched[algorithm])
    return HashAlgorithm::All()[algorithm].is_secure ? HashColorType::Match : HashColorType::Insecure;

  // Unmatched rows show mismatch if any expected hash for the file failed.
  if (verification.GetVerdict() == Verification::Verdict::Mismatch)
    return HashColorType::Mismatch;

  return HashColorType::Unknown;
}

static const Exporter* GetSelectedExporter(HWND combo) {
  const auto sel = ComboBox_GetCurSel(combo);
  if (sel == CB_ERR)
    return nullptr;
  return reinterpret_cast<const Exporter*>(ComboBox_GetItemData(combo, sel));
}

static std::wstring ListView_GetItemTextStr(HWND hwnd, int item, int subitem) {
  // Paths are the longest strings shown in the list view.
  static constexpr auto k_size = UNICODE_STRING_MAX_CHARS + 1;
  const auto pbuf = std::make_unique<wchar_t[]>(k_size);
  pbuf[0] = 0;
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wextra-semi-stmt"
  ListView_GetItemText(hwnd, item, subitem, pbuf.get(), k_size);
#pragma clang diagnostic pop
  return pbuf.get();
}

static std::pair<const FileList::File*, HashAlgorithm::Id> TaskAlgPairFromLVIndex(HWND list_view, int index) {
  LVITEMW lvitem{};
  lvitem.mask = LVIF_PARAM;
  lvitem.iItem = index;
  ListView_GetItem(list_view, &lvitem);
  if (!lvitem.lParam) // VirusTotal rows carry a null lParam
    return {nullptr, {}};
  return FileList::File::FromLparam(lvitem.lParam);
}

// Adapter for ListView_SortItemsEx where fn compares two item indices.
template <typename Fn>
void ListView_SortItemsTemplate(HWND lv, Fn fn) {
  ListView_SortItemsEx(
    lv,
    [](LPARAM index1, LPARAM index2, LPARAM context) {
      return (*reinterpret_cast<Fn*>(context))(static_cast<int>(index1), static_cast<int>(index2));
    },
    &fn
  );
}

MainDialog::MainDialog(HWND hwnd, void* prop_page)
    : _hwnd(hwnd)
    , _prop_page(static_cast<Coordinator*>(prop_page)) {
  _prop_page->RegisterWindow(hwnd);
}

MainDialog::~MainDialog() {
  _prop_page->UnregisterWindow();
}

// Applies result colors and optional monospace font to the hash column.
INT_PTR MainDialog::CustomDrawListView(LPARAM lparam) const {
  const auto lplvcd = reinterpret_cast<LPNMLVCUSTOMDRAW>(lparam);

  switch (lplvcd->nmcd.dwDrawStage) {
  case CDDS_PREPAINT: // NOLINT(bugprone-branch-clone)
    return CDRF_NOTIFYITEMDRAW;

  case CDDS_ITEMPREPAINT:
    return CDRF_NOTIFYSUBITEMDRAW;

  case CDDS_SUBITEM | CDDS_ITEMPREPAINT: {
    INT_PTR flags = CDRF_DODEFAULT;

    switch (lplvcd->iSubItem) {
    case ColIndex_Hash: {
      const auto index = static_cast<int>(lplvcd->nmcd.dwItemSpec);
      const auto [file, algorithm] = TaskAlgPairFromLVIndex(_hwnd_HASH_LIST, index);
      if (!file)
        break; // Skip VirusTotal rows

      if (ColorLine(_prop_page->settings, lplvcd, HashColorTypeForFile(file, algorithm)))
        flags |= CDRF_NEWFONT;

      if (_prop_page->settings.display_monospace.Get()) {
        SelectObject(lplvcd->nmcd.hdc, _mono_font.get());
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
  LVITEMW lvitem{};
  lvitem.mask = LVIF_PARAM;
  lvitem.iItem = INT_MAX;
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
  // May hold an error message if hashing failed.
  const auto hash = ListView_GetItemTextStr(list, item, ColIndex_Hash);
  if (subitem == ColIndex_Hash) {
    CopyToClipboard(hash);
  } else {
    const auto name = ListView_GetItemTextStr(list, item, ColIndex_Filename);
    CopyToClipboard(std::format(L"{} *{}", hash, name));
  }
}

void MainDialog::ListPopupMenu(POINT pt) {
  const auto list = _hwnd_HASH_LIST;

  const auto count = ListView_GetItemCount(list);
  if (!count)
    return;

  LVHITTESTINFO lvhtinfo{};
  lvhtinfo.pt = pt;
  const auto item = ListView_HitTest(list, &lvhtinfo);

  MapWindowPoints(list, HWND_DESKTOP, &pt, 1);
  const auto menu = CreatePopupMenu();

  static constexpr std::pair<UINT, UINT> k_commands[] = {
    {IDM_COPY_HASH, IDS_COPY_HASH},
    {IDM_COPY_LINE, IDS_COPY_LINE},
    {IDM_COPY_NAME, IDS_COPY_NAME},
    { IDM_COPY_ALL,  IDS_COPY_ALL},
  };
  for (const auto [command, string_id] : k_commands)
    AppendMenuW(menu, MF_STRING, command, utl::GetString(string_id).c_str());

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

  const auto line = [list](int index) {
    return std::format(
      L"{}\t{}\t{}",
      ListView_GetItemTextStr(list, index, ColIndex_Filename),
      ListView_GetItemTextStr(list, index, ColIndex_Algorithm),
      ListView_GetItemTextStr(list, index, ColIndex_Hash)
    );
  };

  if (selection == IDM_COPY_HASH || selection == IDM_COPY_NAME) {
    const auto col = selection == IDM_COPY_HASH ? ColIndex_Hash : ColIndex_Filename;
    CopyToClipboard(ListView_GetItemTextStr(list, item, col));
  } else if (selection == IDM_COPY_LINE) {
    CopyToClipboard(line(item));
  } else {
    std::wstring clipboard;
    for (auto i = 0; i < count; ++i)
      clipboard.append(line(i)).append(L"\r\n");
    CopyToClipboard(clipboard);
  }
}

void MainDialog::ListSort(ColIndex col, bool desc) {
  const auto lv = _hwnd_HASH_LIST;
  const auto sign = desc ? -1 : 1;
  if (col == ColIndex_Hash) {
    const auto color = [lv](int index) {
      const auto [file, algorithm] = TaskAlgPairFromLVIndex(lv, index);
      // VirusTotal rows have no backing File and sort first.
      return file ? std::to_underlying(HashColorTypeForFile(file, algorithm)) : -1;
    };
    ListView_SortItemsTemplate(lv, [color, sign](int idx1, int idx2) { return (color(idx1) - color(idx2)) * sign; });
  } else {
    ListView_SortItemsTemplate(lv, [lv, col, sign](int idx1, int idx2) {
      return ListView_GetItemTextStr(lv, idx1, col).compare(ListView_GetItemTextStr(lv, idx2, col)) * sign;
    });
  }
}

std::string MainDialog::GetSumfileAsString(const Exporter* exporter, bool for_clipboard) {
  const auto files = _prop_page->GetFiles()
                     | std::views::transform([](const FileList::File& file) { return &file; })
                     | std::ranges::to<std::vector>();
  return exporter->GetExportString(_prop_page->settings, for_clipboard, files);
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
    const UINT msg = _finished ? IDS_DONE : IDS_PROCESSING;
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
  DebugMsg("DlgProc uMsg: {:04X} wParam: {:08X} lParam: {:016X}\n", msg, wparam, static_cast<ULONG_PTR>(lparam));

  // clang-format off
  constexpr static wnd::MessageMatcher<MainDialog> matchers[] = {
    { &MainDialog::OnInitDialog,        WM_INITDIALOG },
    { &MainDialog::OnClose,             WM_CLOSE },
    { &MainDialog::OnNeedAdjust,        WM_WINDOWPOSCHANGING },
    { &MainDialog::OnNeedAdjust,        WM_WINDOWPOSCHANGED },
    { &MainDialog::OnHashEvents,        wnd::WM_APP_HASH_EVENTS, wnd::Match_w, wnd::k_user_magic_wparam },
    { &MainDialog::OnVTFinished,        wnd::WM_APP_VT_FINISHED, wnd::Match_w, wnd::k_user_magic_wparam },
    { &MainDialog::OnExportFinished,    wnd::WM_APP_EXPORT_FINISHED, wnd::Match_w, wnd::k_user_magic_wparam },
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

  for (const auto& matcher : matchers)
    if (const auto ret = matcher.TryRoute(this, msg, wparam, lparam))
      return *ret;

  return FALSE;
}

INT_PTR MainDialog::OnInitDialog(UINT, WPARAM, LPARAM) {
  const auto icon = LoadIconW(utl::GetInstance(), MAKEINTRESOURCEW(IDI_ICON1));
  SendMessageW(_hwnd, WM_SETICON, ICON_BIG, (LPARAM)icon);

  utl::SetFontForChildren(_hwnd, _font.get());

  _summary_icon = utl::SetIconButton(_hwnd_BUTTON_SUMMARY, IDI_ICON_SUM);
  _vt_icon = utl::SetIconButton(_hwnd_BUTTON_VT, IDI_ICON_VT);
  _settings_icon = utl::SetIconButton(_hwnd_BUTTON_SETTINGS, IDI_ICON_COG);

  // Icon-only buttons still get text for screen readers.
  utl::SetWindowTextStringFromTable(_hwnd_BUTTON_SUMMARY, IDS_SUMMARY_BTN);
  utl::SetWindowTextStringFromTable(_hwnd_BUTTON_VT, IDS_VT_BTN);
  utl::SetWindowTextStringFromTable(_hwnd_BUTTON_SETTINGS, IDS_SETTINGS_BTN);

  utl::SetWindowTextStringFromTable(_hwnd_STATIC_CHECK_AGAINST, IDS_CHECK_AGAINST);
  utl::SetWindowTextStringFromTable(_hwnd_STATIC_EXPORT_TO, IDS_EXPORT_TO);
  utl::SetWindowTextStringFromTable(_hwnd_BUTTON_EXPORT, IDS_EXPORT_BTN);
  utl::SetWindowTextStringFromTable(_hwnd_STATIC_PROCESSING, IDS_PROCESSING);
  utl::SetWindowTextStringFromTable(_hwnd_BUTTON_CLIPBOARD, IDS_EXPORT_COPY);
  utl::SetWindowTextStringFromTable(_hwnd_BUTTON_CANCEL, IDS_STOP);

  SendMessageW(_hwnd_HASH_LIST, LVM_SETTEXTBKCOLOR, 0, static_cast<LPARAM>(CLR_NONE));
  SendMessageW(_hwnd_HASH_LIST, LVM_SETEXTENDEDLISTVIEWSTYLE, 0, LVS_EX_FULLROWSELECT);

  const auto insert_column = [this](ColIndex index, UINT name_id, int width) {
    auto name = utl::GetString(name_id);
    LVCOLUMNW col{};
    col.mask = LVCF_FMT | LVCF_WIDTH | LVCF_TEXT;
    col.fmt = LVCFMT_LEFT;
    col.cx = utl::GetDPIScaledPixels(_hwnd, width);
    col.pszText = name.data();
    ListView_InsertColumn(_hwnd_HASH_LIST, index, &col);
  };
  insert_column(ColIndex_Filename, IDS_FILENAME, 140);
  insert_column(ColIndex_Algorithm, IDS_ALGORITHM, 80);
  insert_column(ColIndex_Hash, IDS_HASH, 1100);

  SendMessageW(_hwnd_PROGRESS, PBM_SETRANGE32, 0, Coordinator::k_progress_resolution);

  SetWindowSubclass(_hwnd_EDIT_HASH, &HashEditSubclassProc, 0, reinterpret_cast<DWORD_PTR>(this));

  // Auto-enable algorithms matching any hash currently on the clipboard.
  if (_prop_page->settings.autoenable) {
    const auto clip = utl::GetClipboardText(_hwnd);
    // Ignore oversized clipboard contents.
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
      if (std::ranges::any_of(algorithms, autoenable))
        for (const auto& algo : algorithms) {
          if (autoenable(algo))
            enabled[algo.id] = true;
          else if (_prop_page->settings.autoenable_exclusive && !size_found[algo.digest_size])
            enabled[algo.id] = false;
        }
    }
  }

  _prop_page->Start();

  return FALSE;
}

void MainDialog::FileFinished(const FileList::File& file) {
  if (const auto error = file.GetError(); error == ERROR_SUCCESS) {
    switch (file.GetVerification().GetVerdict()) {
    case Verification::Verdict::Unchecked:
      ++_count_unknown;
      break;
    case Verification::Verdict::Mismatch:
      ++_count_mismatch;
      break;
    case Verification::Verdict::Match:
      ++_count_match;
      break;
    }

    for (const auto& algorithm : HashAlgorithm::All()) {
      const auto result = file.GetHash(algorithm.id);
      if (!result.empty()) {
        const auto hash_str = utl::HashBytesToString<wchar_t>(result, _prop_page->settings.display_uppercase);
        const auto tname = utl::UTF8ToWide(algorithm.name);
        AddItemToFileList(file.GetDisplayName().c_str(), tname.c_str(), hash_str.c_str(), file.ToLparam(algorithm.id));
      }
    }
  } else {
    ++_count_error;
    AddItemToFileList(
      file.GetDisplayName().c_str(),
      utl::GetString(IDS_ERROR).c_str(),
      utl::ErrorToString(error).c_str(),
      file.ToLparam({})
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
  // Populate exporters now that any extra sumfile algorithms are known.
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

  // Keep controls disabled until hashing completes to avoid mid-run algorithm changes.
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

  // Pre-fill the check box if the clipboard holds a hash.
  const auto clip = utl::GetClipboardText(_hwnd);
  if (clip.size() < std::numeric_limits<short>::max() && !FindHashes(clip).empty()) {
    _pasting = true;
    SetWindowTextW(_hwnd_EDIT_HASH, (clip.c_str()));
    OnHashEditChanged(0, 0, 0); // Trigger check/autoformat as if pasted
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
    SetWindowLongPtrW(_hwnd, DWLP_MSGRESULT, CustomDrawListView(lparam));
    return TRUE;

  case NM_DBLCLK: {
    const auto lpnmia = reinterpret_cast<LPNMITEMACTIVATE>(lparam);
    LVHITTESTINFO lvhtinfo{};
    lvhtinfo.pt = lpnmia->ptAction;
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
      _last_sort_asc = false; // Start newly clicked columns in ascending order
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
    // Shift-click saves directly to the default path without showing a dialog.
    const auto is_shift = !!HIBYTE(GetKeyState(VK_SHIFT));
    const auto sumfile_path = is_shift && !directory.IsEmpty()
                                ? directory / name
                                : utl::SaveDialog(_hwnd, directory, name.c_str());
    if (!sumfile_path.IsEmpty()) {
      // Write off the UI thread in case the destination is slow (e.g. a network share).
      Button_Enable(_hwnd_BUTTON_EXPORT, false);
      _export_status = wnd::RunInBackground(
        _hwnd,
        wnd::WM_APP_EXPORT_FINISHED,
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
  if (vt::CheckForToS(_prop_page->settings, _hwnd)) {
    const auto l = _prop_page->GetFiles()
                   | std::views::filter([](const FileList::File& f) { return f.GetError() == ERROR_SUCCESS; })
                   | std::views::transform([](const FileList::File& f) { return &f; })
                   | std::ranges::to<std::vector>();
    const HashAlgorithm::Id algos[] = {
      HashAlgorithm::Sha256,
      HashAlgorithm::Sha1,
      HashAlgorithm::Md5
    };
    const auto algo = std::ranges::find_if(algos, [&](const HashAlgorithm::Id v) {
      const auto has_hash = [v](const FileList::File* f) { return !f->GetHash(v).empty(); };
      return std::ranges::all_of(l, has_hash);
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
      _vt_reports = wnd::RunInBackground(_hwnd, wnd::WM_APP_VT_FINISHED, [query = vt::MakeQuery(l, _vt_algorithm)] {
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
        r.found ? std::format(L"VT ({}/{})", r.positives, r.total).c_str() : L"VT",
        r.found ? utl::UTF8ToWide(r.permalink).c_str() : utl::GetString(IDS_VT_NOT_FOUND).c_str(),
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

  std::wstring msg;
  for (const auto& [label, count] : categories) {
    if (!msg.empty())
      msg += L"\r\n";
    msg += utl::FormatString(IDS_SUMMARY_LINE, utl::GetPlainString(label), count);
  }
  MessageBoxW(_hwnd, msg.c_str(), utl::GetString(IDS_SUMMARY).c_str(), MB_OK);
  return TRUE;
}

INT_PTR MainDialog::OnClose(UINT, WPARAM, LPARAM) {
  // WM_CLOSE only arrives in standalone mode; hide and defer destruction if an export is still writing.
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
  InvalidateRect(_hwnd_EDIT_HASH, nullptr, FALSE);

  return FALSE;
}

INT_PTR MainDialog::OnEditColor(UINT, WPARAM wparam, LPARAM lparam) {
  const auto dc = (HDC)wparam;
  const auto wnd = (HWND)lparam;
  if (wnd == _hwnd_EDIT_HASH) {
    const auto& color = HASH_COLOR_SETTING_MAP[std::to_underlying(_check_against_color)];
    const auto bg_enabled = (_prop_page->settings.*(color.bg_enabled)).Get();
    const auto bg_color = (_prop_page->settings.*(color.bg_color)).Get();
    const auto fg_enabled = (_prop_page->settings.*(color.fg_enabled)).Get();
    const auto fg_color = (_prop_page->settings.*(color.fg_color)).Get();

    SetBkMode(dc, TRANSPARENT);
    // DC_BRUSH defaults to white; fall back to COLOR_WINDOW when no background is set.
    SetDCBrushColor(dc, bg_enabled ? bg_color : GetSysColor(COLOR_WINDOW));

    if (fg_enabled)
      SetTextColor(dc, fg_color);

    return (INT_PTR)GetStockBrush(DC_BRUSH);
  }

  return FALSE;
}

INT_PTR MainDialog::OnClipboardClicked(UINT, WPARAM, LPARAM) {
  const auto exporter = GetSelectedExporter(_hwnd_COMBO_EXPORT);
  if (!_prop_page->GetFiles().empty() && exporter) {
    const auto str = GetSumfileAsString(exporter, true);
    CopyToClipboard(utl::UTF8ToWide(str));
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
