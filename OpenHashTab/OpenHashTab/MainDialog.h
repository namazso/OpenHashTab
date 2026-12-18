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
#include "DarkMode.h"
#include "Resource.h"
#include "Settings.h"
#include "Utilities.h"
#include "VirusTotal.h"
#include "Window.h"

#include <Export.h>
#include <FileList.h>
#include <NtFile.h>

#include <array>
#include <cstdint>
#include <future>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// Main hashing UI, hosted either as an Explorer property page or a standalone window.
class MainDialog {
  static constexpr auto k_status_update_timer_id = (UINT_PTR)0x7c253816f7ef92ea;
  static constexpr auto k_progress_resolution = 256u;

  enum class Column : int {
    Filename,
    Algorithm,
    Hash,
  };

  // Backing entry for the virtual (LVS_OWNERDATA) list view.
  struct Row {
    enum class Kind : uint8_t {
      Hash,
      Error,
      VirusTotal,
    };

    uint32_t file{};
    Kind kind{};
    // Only used for Kind::Hash.
    HashAlgorithm::Id algorithm{};
    // nullopt for VirusTotal rows (uncolored, sorted first).
    std::optional<HashColorType> color;
    // Temporarily holds LVIS_SELECTED / LVIS_FOCUSED during sorting.
    uint8_t state{};
  };

  struct VirusTotalCells {
    std::wstring label;
    // nullopt when VirusTotal has no report for the file.
    std::optional<std::wstring> link;
  };

  HWND _hwnd{};
  // Property pages must match the host property sheet.
  const DarkMode _dark{IsStandalone()};
  utl::UniqueFont _font{utl::GetDpiScaledFont()};
  utl::UniqueFont _monospace_font{utl::GetDpiScaledFont(L"Lucida Console")};
  utl::UniqueIcon _summary_icon{};
  utl::UniqueIcon _virustotal_icon{};
  utl::UniqueIcon _settings_icon{};
  Settings _settings;
  // Starts hashing immediately; posts WM_APP_HASH_EVENTS to _hwnd.
  FileList _files;

  static constexpr wnd::ControlLayout k_layout[] = {
    {           IDC_LIST_HASH, wnd::Follow::Grow, wnd::Follow::Grow},
    {      IDC_STATIC_SUMFILE, wnd::Follow::Stay, wnd::Follow::Move},
    {       IDC_STATIC_STATUS, wnd::Follow::Move, wnd::Follow::Move},
    {      IDC_BUTTON_SUMMARY, wnd::Follow::Move, wnd::Follow::Move},
    {   IDC_BUTTON_VIRUSTOTAL, wnd::Follow::Move, wnd::Follow::Move},
    {     IDC_BUTTON_SETTINGS, wnd::Follow::Move, wnd::Follow::Move},
    {IDC_STATIC_CHECK_AGAINST, wnd::Follow::Stay, wnd::Follow::Move},
    {           IDC_EDIT_HASH, wnd::Follow::Grow, wnd::Follow::Move},
    { IDC_STATIC_CHECK_RESULT, wnd::Follow::Grow, wnd::Follow::Move},
    {    IDC_STATIC_EXPORT_TO, wnd::Follow::Stay, wnd::Follow::Move},
    {        IDC_COMBO_EXPORT, wnd::Follow::Grow, wnd::Follow::Move},
    {    IDC_BUTTON_CLIPBOARD, wnd::Follow::Move, wnd::Follow::Move},
    {       IDC_BUTTON_EXPORT, wnd::Follow::Move, wnd::Follow::Move},
    {            IDC_PROGRESS, wnd::Follow::Grow, wnd::Follow::Move},
    {       IDC_BUTTON_CANCEL, wnd::Follow::Move, wnd::Follow::Move},
  };
  wnd::WindowLayoutAdapter _layout{_hwnd, k_layout};

  MAKE_IDC_MEMBER(_hwnd, LIST_HASH);
  MAKE_IDC_MEMBER(_hwnd, EDIT_HASH);
  MAKE_IDC_MEMBER(_hwnd, COMBO_EXPORT);
  MAKE_IDC_MEMBER(_hwnd, BUTTON_EXPORT);
  MAKE_IDC_MEMBER(_hwnd, STATIC_CHECK_AGAINST);
  MAKE_IDC_MEMBER(_hwnd, STATIC_EXPORT_TO);
  MAKE_IDC_MEMBER(_hwnd, STATIC_CHECK_RESULT);
  MAKE_IDC_MEMBER(_hwnd, STATIC_SUMFILE);
  MAKE_IDC_MEMBER(_hwnd, STATIC_STATUS);
  MAKE_IDC_MEMBER(_hwnd, BUTTON_CLIPBOARD);
  MAKE_IDC_MEMBER(_hwnd, BUTTON_SETTINGS);
  MAKE_IDC_MEMBER(_hwnd, BUTTON_CANCEL);
  MAKE_IDC_MEMBER(_hwnd, PROGRESS);
  MAKE_IDC_MEMBER(_hwnd, BUTTON_VIRUSTOTAL);
  MAKE_IDC_MEMBER(_hwnd, BUTTON_SUMMARY);

  // Mirrors the items in COMBO_EXPORT.
  std::vector<ExportFormat> _export_formats;

  std::vector<Row> _rows;
  // Keyed by file index.
  std::unordered_map<uint32_t, VirusTotalCells> _virustotal_cells;
  const std::array<std::wstring, HashAlgorithm::k_count> _algorithm_names{AlgorithmNames()};

  Column _last_sort_column = Column::Filename;
  bool _last_sort_ascending = true;

  // Initial standalone window size (96-DPI px), so we only save if resized.
  SIZE _initial_size{};

  bool _temporary_status{};
  // Set during WM_PASTE so only pasted text gets reformatted.
  bool _pasting{};
  HashColorType _check_against_color{HashColorType::Unknown};
  std::future<NetworkResult<vt::Reports>> _virustotal_reports{};
  std::future<NTSTATUS> _export_status{};
  // Deferred close while a background export is still writing.
  bool _closing{};
  HashAlgorithm::Id _virustotal_algorithm{};

  static std::array<std::wstring, HashAlgorithm::k_count> AlgorithmNames();
  // Returns enabled algorithms from settings, adjusted for clipboard hashes if autoenable is on.
  static HashAlgorithm::Selection InitialAlgorithms(HWND hwnd, const Settings& settings);
  // In strict mode, the entire text must be a single hex hash.
  static std::vector<std::vector<uint8_t>> FindHashes(std::wstring_view text, bool strict);

  INT_PTR CustomDrawListView(LPARAM lparam) const;
  static LRESULT CALLBACK HashEditSubclassProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, UINT_PTR id, DWORD_PTR ref);

  // nullopt until hashing finishes.
  std::optional<ExportFormat> GetSelectedExportFormat() const;
  // nullopt if no file has a digest for the selected format.
  std::optional<ExportFormat> GetExportableFormat() const;
  void UpdateExportButtons();
  // Pass an empty directory for clipboard output.
  std::string GetSumfileAsString(const ExportFormat& format, const nt::Path& directory);
  // Default filename stem for exported sumfiles.
  std::wstring ExportBaseName() const;
  void CopyToClipboard(std::wstring_view text);
  void SetTemporaryStatus(LPCWSTR status, UINT time);
  void UpdateDefaultStatus(bool force_reset = false);

  const FileList::File& RowFile(const Row& row) const;
  std::wstring_view RowLabel(const Row& row) const;
  std::wstring RowText(const Row& row, Column column) const;
  // Handles LVN_ODFINDITEMW type-ahead search; returns -1 if not found.
  int FindRow(const LVFINDINFOW& find, int start) const;
  void AddFileRows();
  void SortRows(Column column, bool descending);
  // Selects only the matching row and scrolls it into view.
  void SelectHashRow(uint32_t file, HashAlgorithm::Id algorithm);

  void ListDoubleClick(int item, int subitem);
  void ListPopupMenu(POINT point);
  // Copies selected hashes, one per line.
  void ListCopySelection();

  // False when embedded as a property page.
  bool IsStandalone() const;
  // Restored window size in 96-DPI pixels.
  SIZE GetRestoredSize() const;
  void RestoreWindowSize();

  void AllFilesFinished();

public:
  // paths is only read during construction.
  MainDialog(HWND hwnd, const std::vector<nt::Path>& paths);

  INT_PTR DialogProc(UINT msg, WPARAM wparam, LPARAM lparam);

private:
  INT_PTR OnCommand(WORD id, WORD code);
  void OnInitDialog();
  void OnHashEvents();
  void OnStatusUpdateTimer();
  INT_PTR OnHashListNotify(LPARAM lparam);
  void OnExportFormatSelected();
  void OnExportClicked();
  void OnExportFinished();
  void OnCancelClicked();
  void OnVirusTotalClicked();
  void OnVirusTotalFinished();
  void OnSummaryClicked();
  void OnClose();
  void OnDestroy();
  void OnHashEditChanged();
  INT_PTR OnEditColor(HDC dc);
  void OnClipboardClicked();
  void OnSettingsClicked();
};
