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

static HashColorType HashColorTypeForFile(const FileList::File& file, HashAlgorithm::Id algorithm) {
  if (file.GetError() != ERROR_SUCCESS)
    return HashColorType::Error;

  const auto& verification = file.GetVerification();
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

// Avoids the extra semicolon in the ListView_SetItemState macro (item == -1 applies to all).
static void SetItemState(HWND list, int item, UINT state, UINT mask) {
  LVITEMW lvitem{};
  lvitem.state = state;
  lvitem.stateMask = mask;
  SendMessageW(list, LVM_SETITEMSTATE, static_cast<WPARAM>(item), reinterpret_cast<LPARAM>(&lvitem));
}

std::array<std::wstring, HashAlgorithm::k_count> MainDialog::AlgorithmNames() {
  std::array<std::wstring, HashAlgorithm::k_count> names;
  for (const auto& algorithm : HashAlgorithm::All())
    names[algorithm.id] = utl::UTF8ToWide(algorithm.name);
  return names;
}

HashAlgorithm::Selection MainDialog::InitialAlgorithms(HWND hwnd, const Settings& settings) {
  HashAlgorithm::Selection enabled{};
  std::ranges::copy(settings.algorithms, enabled.begin());
  if (!settings.autoenable)
    return enabled;

  const auto clip = utl::GetClipboardText(hwnd);
  // Ignore oversized clipboard contents.
  if (clip.size() >= std::numeric_limits<short>::max())
    return enabled;

  const auto algorithms = HashAlgorithm::All();
  bool size_found[HashAlgorithm::k_max_digest_size + 1]{};
  bool size_enabled[HashAlgorithm::k_max_digest_size + 1]{};
  for (const auto& hash : FindHashes(clip, settings.check_strict))
    if (hash.size() < std::size(size_found))
      size_found[hash.size()] = true;
  for (const auto& algo : algorithms)
    if (enabled[algo.id])
      size_enabled[algo.digest_size] = true;
  const auto autoenable = [&](const HashAlgorithm& algo) {
    return size_found[algo.digest_size] && !(settings.autoenable_if_none && size_enabled[algo.digest_size]);
  };
  if (std::ranges::any_of(algorithms, autoenable))
    for (const auto& algo : algorithms) {
      if (autoenable(algo))
        enabled[algo.id] = true;
      else if (settings.autoenable_exclusive && !size_found[algo.digest_size])
        enabled[algo.id] = false;
    }
  return enabled;
}

MainDialog::MainDialog(HWND hwnd, void* paths)
    : _hwnd(hwnd)
    , _files(
        *static_cast<const std::vector<nt::Path>*>(paths),
        FileListOptions{
          .look_for_sumfiles = _settings.look_for_sumfiles,
          .hash_sumfile_too = _settings.hash_sumfile_too,
          .sumfile_algorithm_only = _settings.sumfile_algorithm_only,
        },
        InitialAlgorithms(hwnd, _settings),
        engine::Session{hwnd, wnd::WM_APP_HASH_EVENTS, wnd::k_user_magic_wparam}
      ) {}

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
      const auto index = lplvcd->nmcd.dwItemSpec;
      if (index >= _rows.size() || !_rows[index].color)
        break;

      if (ColorLine(_settings, lplvcd, *_rows[index].color))
        flags |= CDRF_NEWFONT;

      if (_settings.display_monospace.Get()) {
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

const FileList::File& MainDialog::RowFile(const Row& row) const {
  return _files.GetFiles()[row.file];
}

std::wstring_view MainDialog::RowLabel(const Row& row) const {
  switch (row.kind) {
  case Row::Kind::Hash:
    return _algorithm_names[row.algorithm];
  case Row::Kind::Error:
    return _error_label;
  case Row::Kind::VirusTotal:
    return _vt_cells.at(row.file).label;
  }
  return {};
}

std::wstring MainDialog::RowText(const Row& row, ColIndex column) const {
  switch (column) {
  case ColIndex_Filename:
    return RowFile(row).GetDisplayName();

  case ColIndex_Algorithm:
    return std::wstring{RowLabel(row)};

  case ColIndex_Hash:
    switch (row.kind) {
    case Row::Kind::Hash:
      return utl::HashBytesToString<wchar_t>(RowFile(row).GetHash(row.algorithm), _settings.display_uppercase);
    case Row::Kind::Error:
      return utl::ErrorToString(RowFile(row).GetError());
    case Row::Kind::VirusTotal:
      return _vt_cells.at(row.file).detail;
    }
  }
  return {};
}

int MainDialog::FindRow(const LVFINDINFOW& find, int start) const {
  constexpr UINT k_begins_with = LVFI_PARTIAL | LVFI_SUBSTRING;
  if (!(find.flags & (LVFI_STRING | k_begins_with)) || !find.psz)
    return -1;

  const std::wstring_view text{find.psz};
  const auto is_wanted = [&](const Row& row) {
    const std::wstring_view name{RowFile(row).GetDisplayName()};
    if (find.flags & k_begins_with ? name.size() < text.size() : name.size() != text.size())
      return false;
    const auto size = static_cast<int>(text.size());
    return CompareStringOrdinal(name.data(), size, text.data(), size, TRUE) == CSTR_EQUAL;
  };

  // ListView passes start == count when starting from the beginning.
  const auto begin = std::min(static_cast<size_t>(std::max(start, 0)), _rows.size());
  for (auto i = begin; i < _rows.size(); ++i)
    if (is_wanted(_rows[i]))
      return static_cast<int>(i);
  if (find.flags & LVFI_WRAP)
    for (size_t i = 0; i < begin; ++i)
      if (is_wanted(_rows[i]))
        return static_cast<int>(i);
  return -1;
}

void MainDialog::AddFileRows() {
  const auto& files = _files.GetFiles();
  for (uint32_t index = 0; index < files.size(); ++index) {
    const auto& file = files[index];
    if (file.GetError() != ERROR_SUCCESS) {
      _rows.push_back({.file = index, .kind = Row::Kind::Error, .algorithm = {}, .color = HashColorType::Error, .state = 0});
      continue;
    }

    for (const auto& algorithm : HashAlgorithm::All())
      if (!file.GetHash(algorithm.id).empty())
        _rows.push_back({
          .file = index,
          .kind = Row::Kind::Hash,
          .algorithm = algorithm.id,
          .color = HashColorTypeForFile(file, algorithm.id),
          .state = 0,
        });
  }
  ListView_SetItemCountEx(_hwnd_HASH_LIST, _rows.size(), LVSICF_NOSCROLL);
}

void MainDialog::SortRows(ColIndex column, bool descending) {
  const auto list = _hwnd_HASH_LIST;
  constexpr UINT k_carried = LVIS_SELECTED | LVIS_FOCUSED;

  // Virtual list views track selection/focus by index, so carry them on the rows across the sort.
  for (auto i = ListView_GetNextItem(list, -1, LVNI_SELECTED); i != -1; i = ListView_GetNextItem(list, i, LVNI_SELECTED))
    _rows[static_cast<size_t>(i)].state |= LVIS_SELECTED;
  if (const auto focused = ListView_GetNextItem(list, -1, LVNI_FOCUSED); focused != -1)
    _rows[static_cast<size_t>(focused)].state |= LVIS_FOCUSED;

  const auto order = [&](const Row& a, const Row& b) -> std::strong_ordering {
    switch (column) {
    case ColIndex_Filename:
      return RowFile(a).GetDisplayName() <=> RowFile(b).GetDisplayName();
    case ColIndex_Algorithm:
      return RowLabel(a) <=> RowLabel(b);
    case ColIndex_Hash:
      return a.color <=> b.color;
    }
    return std::strong_ordering::equal;
  };
  // Stable sort preserves prior column ordering.
  std::ranges::stable_sort(_rows, [&](const Row& a, const Row& b) { return descending ? order(b, a) < 0 : order(a, b) < 0; });

  SetItemState(list, -1, 0, k_carried);
  for (size_t i = 0; i < _rows.size(); ++i)
    if (const auto state = std::exchange(_rows[i].state, uint8_t{}))
      SetItemState(list, static_cast<int>(i), state, k_carried);
  InvalidateRect(list, nullptr, FALSE);
}

void MainDialog::ListDoubleClick(int item, int subitem) {
  if (item < 0 || static_cast<size_t>(item) >= _rows.size())
    return;

  // Copy just the hash if that column was clicked; otherwise copy a full sumfile line.
  const auto& row = _rows[static_cast<size_t>(item)];
  if (row.kind == Row::Kind::Hash && subitem != ColIndex_Hash)
    CopyToClipboard(utl::UTF8ToWide(Exporter::GetSumfileLine(_settings, RowFile(row), row.algorithm)));
  else
    CopyToClipboard(RowText(row, ColIndex_Hash));
}

void MainDialog::ListPopupMenu(POINT pt) {
  const auto list = _hwnd_HASH_LIST;

  if (_rows.empty())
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

  const auto line = [this](const Row& row) {
    return std::format(L"{}\t{}\t{}", RowText(row, ColIndex_Filename), RowLabel(row), RowText(row, ColIndex_Hash));
  };

  if (selection == IDM_COPY_ALL) {
    std::wstring clipboard;
    for (const auto& row : _rows)
      clipboard.append(line(row)).append(L"\r\n");
    CopyToClipboard(clipboard);
    return;
  }

  if (item < 0 || static_cast<size_t>(item) >= _rows.size())
    return;

  const auto& row = _rows[static_cast<size_t>(item)];
  if (selection == IDM_COPY_LINE)
    CopyToClipboard(line(row));
  else
    CopyToClipboard(RowText(row, selection == IDM_COPY_HASH ? ColIndex_Hash : ColIndex_Filename));
}

std::string MainDialog::GetSumfileAsString(const Exporter* exporter, bool for_clipboard) {
  const auto files = _files.GetFiles()
                     | std::views::transform([](const FileList::File& file) { return &file; })
                     | std::ranges::to<std::vector>();
  return exporter->GetExportString(_settings, for_clipboard, files);
}

std::wstring MainDialog::ExportBaseName() const {
  const auto& files = _files.GetFiles();
  if (files.size() != 1)
    return L"checksums";
  // Extract the filename; npos + 1 wraps to 0 when there is no backslash.
  const auto& name = files.front().GetDisplayName();
  return name.substr(name.rfind(L'\\') + 1);
}

std::vector<std::vector<uint8_t>> MainDialog::FindHashes(std::wstring_view text, bool strict) {
  std::vector<std::vector<uint8_t>> hashes;
  if (!strict) {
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
    const UINT msg = _files.IsFinished() ? IDS_DONE : IDS_PROCESSING;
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

  SendMessageW(_hwnd_PROGRESS, PBM_SETRANGE32, 0, k_progress_resolution);

  SetWindowSubclass(_hwnd_EDIT_HASH, &HashEditSubclassProc, 0, reinterpret_cast<DWORD_PTR>(this));

  // Handle empty/immediately-failed inputs that won't post an event.
  if (_files.IsFinished())
    AllFilesFinished();

  return FALSE;
}

INT_PTR MainDialog::OnHashEvents(UINT, WPARAM, LPARAM) {
  // Ignore stray notifications posted after finishing.
  if (_files.IsFinished())
    return FALSE;

  if (_files.Process())
    AllFilesFinished();
  else
    SendMessageW(_hwnd_PROGRESS, PBM_SETPOS, _files.GetProgress(k_progress_resolution), 0);
  return FALSE;
}

void MainDialog::AllFilesFinished() {
  // Populate exporters now that any extra sumfile algorithms are known.
  for (const auto& exporter : Exporter::k_exporters)
    if (exporter->IsEnabled(_files.GetAlgorithms())) {
      const auto item = ComboBox_AddString(_hwnd_COMBO_EXPORT, utl::UTF8ToWide(exporter->GetName()).c_str());
      ComboBox_SetItemData(_hwnd_COMBO_EXPORT, item, exporter);
    }

  ComboBox_SetCurSel(_hwnd_COMBO_EXPORT, 0);

  if (_files.GetSumfile())
    utl::SetWindowTextStringFromTable(_hwnd_STATIC_SUMFILE, IDS_SUMFILE);

  if (_files.GetFiles().size() == 1)
    ListView_SetColumnWidth(_hwnd_HASH_LIST, ColIndex_Filename, 0);

  AddFileRows();
  SortRows(ColIndex_Filename, false);

  // Keep controls disabled until hashing completes to avoid mid-run algorithm changes.
  Button_Enable(_hwnd_BUTTON_SETTINGS, true);
  Button_Enable(_hwnd_BUTTON_EXPORT, true);
  Button_Enable(_hwnd_BUTTON_CLIPBOARD, true);

  const auto is_hashed = [](const FileList::File& file) { return file.GetError() == ERROR_SUCCESS; };
  if (std::ranges::any_of(_files.GetFiles(), is_hashed) && detail::GetMachineSettingDWORD("ForceDisableVT", 0) == 0)
    Button_Enable(_hwnd_BUTTON_VT, true);

  Button_Enable(_hwnd_BUTTON_SUMMARY, true);

  Edit_Enable(_hwnd_EDIT_HASH, true);

  ShowWindow(_hwnd_PROGRESS, 0);
  ShowWindow(_hwnd_BUTTON_CANCEL, 0);

  UpdateDefaultStatus();

  // Pre-fill the check box if the clipboard holds a hash.
  const auto clip = utl::GetClipboardText(_hwnd);
  if (clip.size() < std::numeric_limits<short>::max() && !FindHashes(clip, _settings.check_strict).empty()) {
    _pasting = true;
    SetWindowTextW(_hwnd_EDIT_HASH, (clip.c_str()));
    OnHashEditChanged(0, 0, 0); // Trigger check/autoformat as if pasted
    _pasting = false;
  }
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

  case LVN_GETDISPINFOW: {
    auto& item = reinterpret_cast<NMLVDISPINFOW*>(lparam)->item;
    if (item.mask & LVIF_TEXT && item.cchTextMax > 0 && static_cast<size_t>(item.iItem) < _rows.size()) {
      const auto text = RowText(_rows[static_cast<size_t>(item.iItem)], static_cast<ColIndex>(item.iSubItem));
      // Truncate to the control's buffer.
      item.pszText[text.copy(item.pszText, static_cast<size_t>(item.cchTextMax) - 1)] = L'\0';
    }
    break;
  }

  case LVN_ODFINDITEMW: {
    const auto find = reinterpret_cast<const NMLVFINDITEMW*>(lparam);
    SetWindowLongPtrW(_hwnd, DWLP_MSGRESULT, FindRow(find->lvfi, find->iStart));
    return TRUE;
  }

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
    SortRows(col, !_last_sort_asc);
    break;
  }

  default:
    break;
  }
  return FALSE;
}

INT_PTR MainDialog::OnExportClicked(UINT, WPARAM, LPARAM) {
  const auto exporter = GetSelectedExporter(_hwnd_COMBO_EXPORT);
  if (exporter && !_files.GetFiles().empty()) {
    const auto ext = utl::UTF8ToWide(exporter->GetExtension());
    // Empty if the files share no common root.
    const auto& directory = _files.GetBase();
    const auto name = ExportBaseName() + L"." + ext;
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
  _files.Cancel();

  return FALSE;
}

INT_PTR MainDialog::OnVTClicked(UINT, WPARAM, LPARAM) {
  if (vt::CheckForToS(_settings, _hwnd)) {
    const auto l = _files.GetFiles()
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
    const auto& files = _files.GetFiles();
    for (uint32_t index = 0; index < files.size(); ++index) {
      const auto& file = files[index];
      if (file.GetError())
        continue;
      const auto report = reports.find(utl::HashBytesToString<char>(file.GetHash(_vt_algorithm)));
      if (report == reports.end())
        continue;
      const auto& r = report->second;
      _vt_cells.insert_or_assign(
        index,
        VirusTotalCells{
          .label = r.found ? std::format(L"VT ({}/{})", r.positives, r.total) : L"VT",
          .detail = r.found ? utl::UTF8ToWide(r.permalink) : utl::GetString(IDS_VT_NOT_FOUND),
        }
      );
      _rows.push_back({.file = index, .kind = Row::Kind::VirusTotal, .algorithm = {}, .color = {}, .state = 0});
    }
    ListView_SetItemCountEx(_hwnd_HASH_LIST, _rows.size(), LVSICF_NOINVALIDATEALL | LVSICF_NOSCROLL);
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
  unsigned match = 0;
  unsigned mismatch = 0;
  unsigned unknown = 0;
  unsigned error = 0;
  for (const auto& file : _files.GetFiles()) {
    if (file.GetError() != ERROR_SUCCESS) {
      ++error;
      continue;
    }
    switch (file.GetVerification().GetVerdict()) {
    case Verification::Verdict::Unchecked:
      ++unknown;
      break;
    case Verification::Verdict::Match:
      ++match;
      break;
    case Verification::Verdict::Mismatch:
      ++mismatch;
      break;
    }
  }

  const std::pair<UINT, unsigned> categories[] = {
    {   IDS_MATCH_GROUP,    match},
    {IDS_MISMATCH_GROUP, mismatch},
    { IDS_UNKNOWN_GROUP,  unknown},
    {   IDS_ERROR_GROUP,    error},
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
  const auto hashes = FindHashes(utl::GetWindowTextString(_hwnd_EDIT_HASH), _settings.check_strict);

  const FileList::File* match_file = nullptr;
  const HashAlgorithm* match_algorithm = nullptr;
  for (const auto& file : _files.GetFiles())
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

  if (!hashes.empty() && _settings.check_autoformat && _pasting) {
    _pasting = false;
    const auto hash = match_file ? match_file->GetHash(match_algorithm->id) : std::span<const uint8_t>{hashes.front()};
    const auto hash_str = utl::HashBytesToString<wchar_t>(hash, _settings.display_uppercase);
    SetWindowTextW(_hwnd_EDIT_HASH, hash_str.c_str());
  }
  HashColorType color = HashColorType::Unknown;
  std::wstring text{};
  if (match_file) {
    color = match_algorithm->is_secure ? HashColorType::Match : HashColorType::Insecure;
    text = _algorithm_names[match_algorithm->id] + L" / " + match_file->GetDisplayName();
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
    const auto bg_enabled = (_settings.*(color.bg_enabled)).Get();
    const auto bg_color = (_settings.*(color.bg_color)).Get();
    const auto fg_enabled = (_settings.*(color.fg_enabled)).Get();
    const auto fg_color = (_settings.*(color.fg_color)).Get();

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
  if (!_files.GetFiles().empty() && exporter) {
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
    reinterpret_cast<LPARAM>(&_settings)
  );

  // Repaint to pick up any display or color setting changes.
  InvalidateRect(_hwnd_HASH_LIST, nullptr, FALSE);
  InvalidateRect(_hwnd_EDIT_HASH, nullptr, TRUE);

  return FALSE;
}
