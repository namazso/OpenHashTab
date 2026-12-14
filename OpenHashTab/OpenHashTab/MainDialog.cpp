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

#include "Localization.h"
#include "Settings.h"
#include "SettingsDialog.h"
#include "utl.h"
#include "virustotal.h"
#include "wnd.h"

#include <AlgorithmSelection.h>
#include <Hex.h>
#include <SumFile.h>
#include <Utf8.h>

struct Column {
  StringId title;
  RegistrySetting<int> Settings::* width;
};

// Matches ColIndex order.
static constexpr Column k_columns[] = {
  { IDS_FILENAME,      &Settings::column_width_name},
  {IDS_ALGORITHM, &Settings::column_width_algorithm},
  {     IDS_HASH,      &Settings::column_width_hash},
};

static bool ColorLine(const Settings& settings, LPNMLVCUSTOMDRAW plvcd, HashColorType type) {
  const auto& color = settings.Color(type);
  if (color.fg_enabled)
    plvcd->clrText = color.fg_color;
  if (color.bg_enabled)
    plvcd->clrTextBk = color.bg_color;
  return color.fg_enabled || color.bg_enabled;
}

static HashColorType HashColorTypeForFile(const FileList::File& file, HashAlgorithm::Id algorithm) {
  if (file.error != ERROR_SUCCESS)
    return HashColorType::Error;

  const auto& verification = file.verification;
  if (verification.matched[algorithm])
    return HashAlgorithm::All()[algorithm].is_secure ? HashColorType::Match : HashColorType::Insecure;

  // Unmatched rows show mismatch if any expected hash for the file failed.
  if (verification.GetVerdict() == Verification::Verdict::Mismatch)
    return HashColorType::Mismatch;

  return HashColorType::Unknown;
}

// Clipboard output always uses CRLF and omits the banner.
static ExportOptions GetExportOptions(const Settings& settings, bool for_clipboard) {
  return {
    .uppercase = settings.sumfile_uppercase,
    .lf = !for_clipboard && settings.sumfile_lf,
    .double_space = settings.sumfile_double_space,
    .forward_slashes = settings.sumfile_slashes,
    .dot_hash = settings.sumfile_dot_hash,
    .banner = !for_clipboard && settings.sumfile_banner,
    .banner_date = settings.sumfile_banner_date ? std::optional{time(nullptr)} : std::nullopt,
  };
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
    names[algorithm.id] = UTF8ToWide(algorithm.name);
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

  DigestSizes found;
  for (const auto& hash : FindHashes(clip, settings.check_strict))
    found.Add(hash.size());
  return AutoEnable(enabled, found, {.if_none = settings.autoenable_if_none, .exclusive = settings.autoenable_exclusive});
}

MainDialog::MainDialog(HWND hwnd, const std::vector<nt::Path>& paths)
    : _hwnd(hwnd)
    , _files(
        paths,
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
    return GetString(IDS_ERROR);
  case Row::Kind::VirusTotal:
    return _vt_cells.at(row.file).label;
  }
  return {};
}

std::wstring MainDialog::RowText(const Row& row, ColIndex column) const {
  switch (column) {
  case ColIndex_Filename:
    return RowFile(row).name;

  case ColIndex_Algorithm:
    return std::wstring{RowLabel(row)};

  case ColIndex_Hash:
    switch (row.kind) {
    case Row::Kind::Hash:
      return HashBytesToString<wchar_t>(RowFile(row).digests[row.algorithm], _settings.display_uppercase);
    case Row::Kind::Error:
      return utl::ErrorToString(RowFile(row).error);
    case Row::Kind::VirusTotal:
      return _vt_cells.at(row.file).link.value_or(GetString(IDS_VT_NOT_FOUND));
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
    const std::wstring_view name{RowFile(row).name};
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
    if (file.error != ERROR_SUCCESS) {
      _rows.push_back({.file = index, .kind = Row::Kind::Error, .algorithm = {}, .color = HashColorType::Error, .state = 0});
      continue;
    }

    for (const auto& algorithm : HashAlgorithm::All())
      if (!file.digests[algorithm.id].empty())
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
      return RowFile(a).name <=> RowFile(b).name;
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

void MainDialog::SelectHashRow(uint32_t file, HashAlgorithm::Id algorithm) {
  const auto list = _hwnd_HASH_LIST;
  const auto row = std::ranges::find_if(_rows, [&](const Row& candidate) {
    return candidate.kind == Row::Kind::Hash && candidate.file == file && candidate.algorithm == algorithm;
  });
  if (row == _rows.end())
    return;

  const auto item = static_cast<int>(row - _rows.begin());
  SetItemState(list, -1, 0, LVIS_SELECTED);
  SetItemState(list, item, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
  ListView_EnsureVisible(list, item, FALSE);
}

void MainDialog::ListDoubleClick(int item, int subitem) {
  if (item < 0 || static_cast<size_t>(item) >= _rows.size())
    return;

  const auto& row = _rows[static_cast<size_t>(item)];
  if (row.kind == Row::Kind::VirusTotal) {
    if (const auto& link = _vt_cells.at(row.file).link) {
      utl::OpenLink(_hwnd, link->c_str());
      return;
    }
  }

  // Copy just the hash if that column was clicked; otherwise copy a full sumfile line.
  if (row.kind == Row::Kind::Hash && subitem != ColIndex_Hash)
    CopyToClipboard(UTF8ToWide(ExportLine(GetExportOptions(_settings, true), RowFile(row), row.algorithm)));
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

  static constexpr std::pair<UINT, StringId> k_commands[] = {
    {IDM_COPY_HASH, IDS_COPY_HASH},
    {IDM_COPY_LINE, IDS_COPY_LINE},
    {IDM_COPY_NAME, IDS_COPY_NAME},
    { IDM_COPY_ALL,  IDS_COPY_ALL},
  };
  for (const auto [command, string_id] : k_commands)
    AppendMenuW(menu, MF_STRING, command, GetString(string_id));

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

void MainDialog::ListCopySelection() {
  const auto list = _hwnd_HASH_LIST;

  std::wstring hashes;
  for (auto i = ListView_GetNextItem(list, -1, LVNI_SELECTED); i != -1; i = ListView_GetNextItem(list, i, LVNI_SELECTED)) {
    if (!hashes.empty())
      hashes += L"\r\n";
    hashes += RowText(_rows[static_cast<size_t>(i)], ColIndex_Hash);
  }

  // Don't clear the clipboard if nothing is selected.
  if (!hashes.empty())
    CopyToClipboard(hashes);
}

bool MainDialog::IsStandalone() const {
  return !(GetWindowStyle(_hwnd) & WS_CHILD);
}

SIZE MainDialog::GetRestoredSize() const {
  WINDOWPLACEMENT placement{};
  placement.length = sizeof(placement);
  GetWindowPlacement(_hwnd, &placement);
  const auto& rect = placement.rcNormalPosition;
  return {
    utl::GetDPIUnscaledPixels(_hwnd, rect.right - rect.left),
    utl::GetDPIUnscaledPixels(_hwnd, rect.bottom - rect.top),
  };
}

void MainDialog::RestoreWindowSize() {
  if (_settings.window_width > 0 && _settings.window_height > 0) {
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    GetMonitorInfoW(MonitorFromWindow(_hwnd, MONITOR_DEFAULTTONEAREST), &monitor);
    const auto& work = monitor.rcWork;
    RECT rect;
    GetWindowRect(_hwnd, &rect);

    // Clamp to the current monitor in case the saved size is too big.
    const auto width = std::min(utl::GetDPIScaledPixels(_hwnd, _settings.window_width), static_cast<int>(work.right - work.left));
    const auto height = std::min(utl::GetDPIScaledPixels(_hwnd, _settings.window_height), static_cast<int>(work.bottom - work.top));
    const auto x = std::clamp(rect.left, work.left, work.right - width);
    const auto y = std::clamp(rect.top, work.top, work.bottom - height);
    SetWindowPos(_hwnd, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
  }
  _initial_size = GetRestoredSize();
}

std::optional<ExportFormat> MainDialog::GetSelectedExportFormat() const {
  const auto selected = ComboBox_GetCurSel(_hwnd_COMBO_EXPORT);
  if (selected < 0 || static_cast<size_t>(selected) >= _export_formats.size())
    return std::nullopt;
  return _export_formats[static_cast<size_t>(selected)];
}

std::string MainDialog::GetSumfileAsString(const ExportFormat& format, bool for_clipboard) {
  return Export(format, GetExportOptions(_settings, for_clipboard), _files.GetFiles());
}

std::wstring MainDialog::ExportBaseName() const {
  const auto& files = _files.GetFiles();
  if (files.size() != 1)
    return L"checksums";
  // Extract the filename; npos + 1 wraps to 0 when there is no backslash.
  const auto& name = files.front().name;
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
  auto hash = HashStringToBytes(text.substr(begin, text.find_last_not_of(whitespace) + 1 - begin));
  if (!hash.empty())
    hashes.push_back(std::move(hash));
  return hashes;
}

void MainDialog::CopyToClipboard(std::wstring_view text) {
  const auto error = utl::SetClipboardText(_hwnd, text);
  if (error == ERROR_SUCCESS)
    SetTempStatus(GetString(IDS_COPIED), 1000);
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

  if (!_temporary_status)
    SetWindowTextW(_hwnd_STATIC_PROCESSING, GetString(_files.IsFinished() ? IDS_DONE : IDS_PROCESSING));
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

  const auto is_ours = wparam == wnd::k_user_magic_wparam;

  switch (msg) {
  case WM_INITDIALOG:
    OnInitDialog();
    return FALSE; // Prevent the dialog manager from focusing a default control

  case WM_CLOSE:
    OnClose();
    return TRUE;

  case WM_DESTROY:
    OnDestroy();
    return FALSE;

  case WM_WINDOWPOSCHANGING:
  case WM_WINDOWPOSCHANGED:
    _layout.Adjust();
    return FALSE;

  case WM_TIMER:
    if (wparam != k_status_update_timer_id)
      return FALSE;
    OnStatusUpdateTimer();
    return TRUE;

  case WM_NOTIFY:
    // WM_NOTIFY docs say wParam isn't guaranteed to match idFrom.
    return reinterpret_cast<const NMHDR*>(lparam)->idFrom == IDC_HASH_LIST ? OnHashListNotify(lparam) : FALSE;

  case WM_COMMAND:
    return OnCommand(LOWORD(wparam), HIWORD(wparam));

  case WM_CTLCOLOREDIT:
    return reinterpret_cast<HWND>(lparam) == _hwnd_EDIT_HASH ? OnEditColor(reinterpret_cast<HDC>(wparam)) : FALSE;

  case wnd::WM_APP_HASH_EVENTS:
    if (is_ours)
      OnHashEvents();
    return is_ours;

  case wnd::WM_APP_VT_FINISHED:
    if (is_ours)
      OnVTFinished();
    return is_ours;

  case wnd::WM_APP_EXPORT_FINISHED:
    if (is_ours)
      OnExportFinished();
    return is_ours;

  default:
    return FALSE;
  }
}

INT_PTR MainDialog::OnCommand(WORD id, WORD code) {
  if (id == IDC_EDIT_HASH && code == EN_CHANGE) {
    OnHashEditChanged();
    return TRUE;
  }
  if (id == IDC_COMBO_EXPORT && code == CBN_SELCHANGE) {
    OnExportFormatSelected();
    return TRUE;
  }
  if (code != BN_CLICKED)
    return FALSE;

  switch (id) {
  case IDC_BUTTON_CLIPBOARD:
    OnClipboardClicked();
    return TRUE;
  case IDC_BUTTON_SETTINGS:
    OnSettingsClicked();
    return TRUE;
  case IDC_BUTTON_EXPORT:
    OnExportClicked();
    return TRUE;
  case IDC_BUTTON_CANCEL:
    OnCancelClicked();
    return TRUE;
  case IDC_BUTTON_VT:
    OnVTClicked();
    return TRUE;
  case IDC_BUTTON_SUMMARY:
    OnSummaryClicked();
    return TRUE;
  case IDCANCEL:
    // Escape in standalone mode; property sheets handle it themselves.
    OnClose();
    return TRUE;
  default:
    return FALSE;
  }
}

void MainDialog::OnInitDialog() {
  const auto icon = LoadIconW(utl::GetInstance(), MAKEINTRESOURCEW(IDI_ICON1));
  SendMessageW(_hwnd, WM_SETICON, ICON_BIG, (LPARAM)icon);

  if (IsStandalone())
    RestoreWindowSize();

  utl::SetFontForChildren(_hwnd, _font.get());

  _summary_icon = utl::SetIconButton(_hwnd_BUTTON_SUMMARY, IDI_ICON_SUM);
  _vt_icon = utl::SetIconButton(_hwnd_BUTTON_VT, IDI_ICON_VT);
  _settings_icon = utl::SetIconButton(_hwnd_BUTTON_SETTINGS, IDI_ICON_COG);

  // Icon-only buttons still get text for screen readers.
  SetWindowTextW(_hwnd_BUTTON_SUMMARY, GetString(IDS_SUMMARY_BTN));
  SetWindowTextW(_hwnd_BUTTON_VT, GetString(IDS_VT_BTN));
  SetWindowTextW(_hwnd_BUTTON_SETTINGS, GetString(IDS_SETTINGS_BTN));
  // Use the same text for tooltips.
  utl::AddTextTooltips(_hwnd, {_hwnd_BUTTON_SUMMARY, _hwnd_BUTTON_VT, _hwnd_BUTTON_SETTINGS});

  SetWindowTextW(_hwnd_STATIC_CHECK_AGAINST, GetString(IDS_CHECK_AGAINST));
  SetWindowTextW(_hwnd_STATIC_EXPORT_TO, GetString(IDS_EXPORT_TO));
  SetWindowTextW(_hwnd_BUTTON_EXPORT, GetString(IDS_EXPORT_BTN));
  SetWindowTextW(_hwnd_STATIC_PROCESSING, GetString(IDS_PROCESSING));
  SetWindowTextW(_hwnd_BUTTON_CLIPBOARD, GetString(IDS_EXPORT_COPY));
  SetWindowTextW(_hwnd_BUTTON_CANCEL, GetString(IDS_STOP));

  SendMessageW(_hwnd_HASH_LIST, LVM_SETTEXTBKCOLOR, 0, static_cast<LPARAM>(CLR_NONE));
  // Show tooltips for clipped cells.
  SendMessageW(_hwnd_HASH_LIST, LVM_SETEXTENDEDLISTVIEWSTYLE, 0, LVS_EX_FULLROWSELECT | LVS_EX_LABELTIP);

  for (const auto [index, column] : std::views::enumerate(k_columns)) {
    std::wstring title{GetString(column.title)};
    LVCOLUMNW col{};
    col.mask = LVCF_FMT | LVCF_WIDTH | LVCF_TEXT;
    col.fmt = LVCFMT_LEFT;
    col.cx = utl::GetDPIScaledPixels(_hwnd, _settings.*column.width);
    col.pszText = title.data();
    ListView_InsertColumn(_hwnd_HASH_LIST, index, &col);
  }

  SendMessageW(_hwnd_PROGRESS, PBM_SETRANGE32, 0, k_progress_resolution);

  SetWindowSubclass(_hwnd_EDIT_HASH, &HashEditSubclassProc, 0, reinterpret_cast<DWORD_PTR>(this));

  // Handle empty/immediately-failed inputs that won't post an event.
  if (_files.IsFinished())
    AllFilesFinished();
}

void MainDialog::OnHashEvents() {
  // Ignore stray notifications posted after finishing.
  if (_files.IsFinished())
    return;

  if (_files.Process())
    AllFilesFinished();
  else
    SendMessageW(_hwnd_PROGRESS, PBM_SETPOS, _files.GetProgress(k_progress_resolution), 0);
}

void MainDialog::AllFilesFinished() {
  // Populate the export formats now that any extra sumfile algorithms are known.
  _export_formats = GetExportFormats(_files.GetAlgorithms());
  for (const auto& format : _export_formats)
    ComboBox_AddString(_hwnd_COMBO_EXPORT, UTF8ToWide(format.GetName()).c_str());

  // Select the last used format, or fall back to the first one.
  const auto last = ComboBox_FindStringExact(_hwnd_COMBO_EXPORT, -1, _settings.export_format.Get().c_str());
  ComboBox_SetCurSel(_hwnd_COMBO_EXPORT, std::max(last, 0));

  if (_files.GetSumfile())
    SetWindowTextW(_hwnd_STATIC_SUMFILE, GetString(IDS_SUMFILE));

  if (_files.GetFiles().size() == 1)
    ListView_SetColumnWidth(_hwnd_HASH_LIST, ColIndex_Filename, 0);

  AddFileRows();
  SortRows(ColIndex_Filename, false);

  // Keep controls disabled until hashing completes to avoid mid-run algorithm changes.
  Button_Enable(_hwnd_BUTTON_SETTINGS, true);
  Button_Enable(_hwnd_BUTTON_EXPORT, true);
  Button_Enable(_hwnd_BUTTON_CLIPBOARD, true);

  const auto is_hashed = [](const FileList::File& file) { return file.error == ERROR_SUCCESS; };
  if (std::ranges::any_of(_files.GetFiles(), is_hashed) && !IsVirusTotalDisabledByPolicy())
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
    OnHashEditChanged(); // Trigger check/autoformat as if pasted
    _pasting = false;
  }
}

void MainDialog::OnStatusUpdateTimer() {
  KillTimer(_hwnd, k_status_update_timer_id);
  UpdateDefaultStatus(true);
}

INT_PTR MainDialog::OnHashListNotify(LPARAM lparam) {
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

  case LVN_KEYDOWN:
    // Ignore AltGr+C, which also reports Ctrl as down.
    if (reinterpret_cast<const NMLVKEYDOWN*>(lparam)->wVKey == 'C' && GetKeyState(VK_CONTROL) < 0 && GetKeyState(VK_MENU) >= 0)
      ListCopySelection();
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

void MainDialog::OnExportFormatSelected() {
  if (const auto format = GetSelectedExportFormat())
    _settings.export_format.Set(UTF8ToWide(format->GetName()));
}

void MainDialog::OnExportClicked() {
  const auto format = GetSelectedExportFormat();
  if (format && !_files.GetFiles().empty()) {
    const auto ext = UTF8ToWide(format->GetExtension());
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
        [path = sumfile_path, content = GetSumfileAsString(*format, false)] {
          return nt::WriteFile(path, std::as_bytes(std::span{content}));
        }
      );
    }
  }
}

void MainDialog::OnExportFinished() {
  if (!_export_status.valid())
    return;

  Button_Enable(_hwnd_BUTTON_EXPORT, true);
  if (const auto status = _export_status.get(); !NT_SUCCESS(status))
    utl::ErrorMessageBox(_hwnd, IDS_SAVE_FAILED, RtlNtStatusToDosError(status));
  if (_closing)
    DestroyWindow(_hwnd);
}

void MainDialog::OnCancelClicked() {
  _files.Cancel();
}

void MainDialog::OnVTClicked() {
  if (vt::CheckForToS(_settings, _hwnd)) {
    const auto& files = _files.GetFiles();
    const HashAlgorithm::Id algos[] = {
      HashAlgorithm::Sha256,
      HashAlgorithm::Sha1,
      HashAlgorithm::Md5
    };
    // Pick the strongest algorithm computed for all hashed files.
    const auto algo = std::ranges::find_if(algos, [&](const HashAlgorithm::Id v) {
      const auto has_hash = [v](const FileList::File& f) { return f.error != ERROR_SUCCESS || !f.digests[v].empty(); };
      return std::ranges::all_of(files, has_hash);
    });
    if (algo == std::end(algos)) {
      MessageBoxW(
        _hwnd,
        GetString(IDS_VT_NO_HASH),
        GetString(IDS_ERROR),
        MB_ICONERROR | MB_OK
      );
    } else {
      Button_Enable(_hwnd_BUTTON_VT, false);
      _vt_algorithm = *algo;
      _vt_reports = wnd::RunInBackground(_hwnd, wnd::WM_APP_VT_FINISHED, [query = vt::MakeQuery(files, _vt_algorithm)] {
        return vt::Query(query);
      });
    }
  }
}

void MainDialog::OnVTFinished() {
  if (!_vt_reports.valid())
    return;

  const auto reports = _vt_reports.get();
  if (!reports) {
    Button_Enable(_hwnd_BUTTON_VT, true);
    MessageBoxW(_hwnd, reports.error().c_str(), GetString(IDS_ERROR), MB_ICONERROR | MB_OK);
    return;
  }

  const auto& files = _files.GetFiles();
  for (uint32_t index = 0; index < files.size(); ++index) {
    const auto& file = files[index];
    if (file.error != ERROR_SUCCESS)
      continue;
    const auto report = reports->find(HashBytesToString<char>(file.digests[_vt_algorithm]));
    if (report == reports->end())
      continue;
    const auto& r = report->second;
    _vt_cells.insert_or_assign(
      index,
      VirusTotalCells{
        .label = r.found ? std::format(L"VT ({}/{})", r.positives, r.total) : L"VT",
        .link = r.found ? std::optional{UTF8ToWide(r.permalink)} : std::nullopt,
      }
    );
    _rows.push_back({.file = index, .kind = Row::Kind::VirusTotal, .algorithm = {}, .color = {}, .state = 0});
  }
  ListView_SetItemCountEx(_hwnd_HASH_LIST, _rows.size(), LVSICF_NOINVALIDATEALL | LVSICF_NOSCROLL);
}

void MainDialog::OnSummaryClicked() {
  unsigned match = 0;
  unsigned mismatch = 0;
  unsigned unknown = 0;
  unsigned error = 0;
  for (const auto& file : _files.GetFiles()) {
    if (file.error != ERROR_SUCCESS) {
      ++error;
      continue;
    }
    switch (file.verification.GetVerdict()) {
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

  const std::pair<StringId, unsigned> categories[] = {
    {   IDS_MATCH_GROUP,    match},
    {IDS_MISMATCH_GROUP, mismatch},
    { IDS_UNKNOWN_GROUP,  unknown},
    {   IDS_ERROR_GROUP,    error},
  };

  std::wstring msg;
  for (const auto& [label, count] : categories) {
    if (!msg.empty())
      msg += L"\r\n";
    msg += FormatString(IDS_SUMMARY_LINE, GetPlainString(label), count);
  }
  MessageBoxW(_hwnd, msg.c_str(), GetString(IDS_SUMMARY), MB_OK);
}

void MainDialog::OnClose() {
  // WM_CLOSE only arrives in standalone mode; hide and defer destruction if an export is still writing.
  if (_export_status.valid()) {
    _closing = true;
    ShowWindow(_hwnd, SW_HIDE);
  } else {
    DestroyWindow(_hwnd);
  }
}

void MainDialog::OnDestroy() {
  // Only save widths and size if they changed, so untouched windows don't overwrite settings.
  for (const auto [index, column] : std::views::enumerate(k_columns)) {
    auto& saved = _settings.*column.width;
    const auto width = utl::GetDPIUnscaledPixels(_hwnd, ListView_GetColumnWidth(_hwnd_HASH_LIST, index));
    // Skip hidden columns (like Name for a single file).
    if (width > 0 && width != saved)
      saved.Set(width);
  }

  if (!IsStandalone())
    return;

  const auto size = GetRestoredSize();
  if (size.cx != _initial_size.cx || size.cy != _initial_size.cy) {
    _settings.window_width.Set(size.cx);
    _settings.window_height.Set(size.cy);
  }
}

void MainDialog::OnHashEditChanged() {
  const auto hashes = FindHashes(utl::GetWindowTextString(_hwnd_EDIT_HASH), _settings.check_strict);

  const FileList::File* match_file = nullptr;
  const HashAlgorithm* match_algorithm = nullptr;
  for (const auto& file : _files.GetFiles())
    for (const auto& algorithm : HashAlgorithm::All()) {
      const auto result = file.digests[algorithm.id];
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
    const auto hash = match_file ? match_file->digests[match_algorithm->id] : std::span<const uint8_t>{hashes.front()};
    const auto hash_str = HashBytesToString<wchar_t>(hash, _settings.display_uppercase);
    SetWindowTextW(_hwnd_EDIT_HASH, hash_str.c_str());
  }
  HashColorType color = HashColorType::Unknown;
  std::wstring text{};
  if (match_file) {
    color = match_algorithm->is_secure ? HashColorType::Match : HashColorType::Insecure;
    text = _algorithm_names[match_algorithm->id] + L" / " + match_file->name;
    SelectHashRow(static_cast<uint32_t>(match_file - _files.GetFiles().data()), match_algorithm->id);
  } else if (!hashes.empty()) {
    color = HashColorType::Mismatch;
    text = GetString(IDS_NOMATCH);
  }

  SetWindowTextW(_hwnd_STATIC_CHECK_RESULT, text.c_str());
  _check_against_color = color;
  InvalidateRect(_hwnd_EDIT_HASH, nullptr, FALSE);
}

INT_PTR MainDialog::OnEditColor(HDC dc) {
  const auto& color = _settings.Color(_check_against_color);

  SetBkMode(dc, TRANSPARENT);
  // DC_BRUSH defaults to white; fall back to COLOR_WINDOW when no background is set.
  SetDCBrushColor(dc, color.bg_enabled ? color.bg_color : GetSysColor(COLOR_WINDOW));

  if (color.fg_enabled)
    SetTextColor(dc, color.fg_color);

  return (INT_PTR)GetStockBrush(DC_BRUSH);
}

void MainDialog::OnClipboardClicked() {
  const auto format = GetSelectedExportFormat();
  if (format && !_files.GetFiles().empty())
    CopyToClipboard(UTF8ToWide(GetSumfileAsString(*format, true)));
}

void MainDialog::OnSettingsClicked() {
  DialogBoxParamW(
    utl::GetInstance(),
    MAKEINTRESOURCEW(IDD_SETTINGS),
    _hwnd,
    &wnd::DlgProcClassBinder<SettingsDialog, Settings>,
    reinterpret_cast<LPARAM>(&_settings)
  );

  // Repaint to pick up any display or color setting changes.
  InvalidateRect(_hwnd_HASH_LIST, nullptr, FALSE);
  InvalidateRect(_hwnd_EDIT_HASH, nullptr, TRUE);
}
