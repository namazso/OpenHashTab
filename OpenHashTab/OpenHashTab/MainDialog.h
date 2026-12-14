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
#include "hash_colors.h"
#include "Settings.h"
#include "utl.h"
#include "virustotal.h"
#include "wnd.h"

#include <Export.h>
#include <FileList.h>

// Main hashing UI, hosted either as an Explorer property page or a standalone window.
class MainDialog {
  static constexpr auto k_status_update_timer_id = (UINT_PTR)0x7c253816f7ef92ea;
  static constexpr auto k_progress_resolution = 256u;

  enum ColIndex : int {
    ColIndex_Filename,
    ColIndex_Algorithm,
    ColIndex_Hash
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
    std::wstring detail;
  };

  HWND _hwnd{};
  utl::UniqueFont _font{utl::GetDPIScaledFont()};
  utl::UniqueFont _mono_font{utl::GetDPIScaledFont(L"Lucida Console")};
  utl::UniqueIcon _summary_icon{};
  utl::UniqueIcon _vt_icon{};
  utl::UniqueIcon _settings_icon{};
  Settings _settings;
  // Starts hashing immediately; posts WM_APP_HASH_EVENTS to _hwnd.
  FileList _files;
  wnd::WindowLayoutAdapter _adapter{_hwnd, IDD_OPENHASHTAB_PROPPAGE};

  MAKE_IDC_MEMBER(_hwnd, HASH_LIST);
  MAKE_IDC_MEMBER(_hwnd, EDIT_HASH);
  MAKE_IDC_MEMBER(_hwnd, COMBO_EXPORT);
  MAKE_IDC_MEMBER(_hwnd, BUTTON_EXPORT);
  MAKE_IDC_MEMBER(_hwnd, STATIC_CHECK_AGAINST);
  MAKE_IDC_MEMBER(_hwnd, STATIC_EXPORT_TO);
  MAKE_IDC_MEMBER(_hwnd, STATIC_CHECK_RESULT);
  MAKE_IDC_MEMBER(_hwnd, STATIC_SUMFILE);
  MAKE_IDC_MEMBER(_hwnd, STATIC_PROCESSING);
  MAKE_IDC_MEMBER(_hwnd, BUTTON_CLIPBOARD);
  MAKE_IDC_MEMBER(_hwnd, BUTTON_SETTINGS);
  MAKE_IDC_MEMBER(_hwnd, BUTTON_CANCEL);
  MAKE_IDC_MEMBER(_hwnd, PROGRESS);
  MAKE_IDC_MEMBER(_hwnd, BUTTON_VT);
  MAKE_IDC_MEMBER(_hwnd, BUTTON_SUMMARY);

  // Mirrors the items in COMBO_EXPORT.
  std::vector<ExportFormat> _export_formats;

  std::vector<Row> _rows;
  // Keyed by file index.
  std::unordered_map<uint32_t, VirusTotalCells> _vt_cells;
  const std::array<std::wstring, HashAlgorithm::k_count> _algorithm_names{AlgorithmNames()};
  const std::wstring _error_label{utl::GetString(IDS_ERROR)};

  ColIndex _last_sort_col = ColIndex_Filename;
  bool _last_sort_asc = true;

  bool _temporary_status{};
  // Set during WM_PASTE so only pasted text gets reformatted.
  bool _pasting{};
  HashColorType _check_against_color{HashColorType::Unknown};
  std::future<vt::Reports> _vt_reports{};
  std::future<NTSTATUS> _export_status{};
  // Deferred close while a background export is still writing.
  bool _closing{};
  HashAlgorithm::Id _vt_algorithm{};

  static std::array<std::wstring, HashAlgorithm::k_count> AlgorithmNames();
  // Returns enabled algorithms from settings, adjusted for clipboard hashes if autoenable is on.
  static HashAlgorithm::Selection InitialAlgorithms(HWND hwnd, const Settings& settings);
  // In strict mode, the entire text must be a single hex hash.
  static std::vector<std::vector<uint8_t>> FindHashes(std::wstring_view text, bool strict);

  INT_PTR CustomDrawListView(LPARAM lparam) const;
  static LRESULT CALLBACK HashEditSubclassProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, UINT_PTR id, DWORD_PTR ref);

  // nullopt until hashing finishes.
  std::optional<ExportFormat> GetSelectedExportFormat() const;
  std::string GetSumfileAsString(const ExportFormat& format, bool for_clipboard);
  // Default filename stem for exported sumfiles.
  std::wstring ExportBaseName() const;
  void CopyToClipboard(std::wstring_view text);
  void SetTempStatus(LPCWSTR status, UINT time);
  void UpdateDefaultStatus(bool force_reset = false);

  const FileList::File& RowFile(const Row& row) const;
  std::wstring_view RowLabel(const Row& row) const;
  std::wstring RowText(const Row& row, ColIndex column) const;
  // Handles LVN_ODFINDITEMW type-ahead search; returns -1 if not found.
  int FindRow(const LVFINDINFOW& find, int start) const;
  void AddFileRows();
  void SortRows(ColIndex column, bool descending);

  void ListDoubleClick(int item, int subitem);
  void ListPopupMenu(POINT pt);

  void AllFilesFinished();

public:
  // paths is a const std::vector<nt::Path>*, only read during construction.
  MainDialog(HWND hwnd, void* paths);

  INT_PTR DlgProc(UINT msg, WPARAM wparam, LPARAM lparam);

private:
  INT_PTR OnInitDialog(UINT, WPARAM, LPARAM);
  INT_PTR OnHashEvents(UINT, WPARAM, LPARAM);
  INT_PTR OnStatusUpdateTimer(UINT, WPARAM, LPARAM);
  INT_PTR OnHashListNotify(UINT, WPARAM, LPARAM lparam);
  INT_PTR OnExportClicked(UINT, WPARAM, LPARAM);
  INT_PTR OnExportFinished(UINT, WPARAM, LPARAM);
  INT_PTR OnCancelClicked(UINT, WPARAM, LPARAM);
  INT_PTR OnVTClicked(UINT, WPARAM, LPARAM);
  INT_PTR OnVTFinished(UINT, WPARAM, LPARAM);
  INT_PTR OnSummaryClicked(UINT, WPARAM, LPARAM);
  INT_PTR OnClose(UINT, WPARAM, LPARAM);
  INT_PTR OnNeedAdjust(UINT, WPARAM, LPARAM);
  INT_PTR OnHashEditChanged(UINT, WPARAM, LPARAM);
  INT_PTR OnEditColor(UINT, WPARAM, LPARAM);
  INT_PTR OnClipboardClicked(UINT, WPARAM, LPARAM);
  INT_PTR OnSettingsClicked(UINT, WPARAM, LPARAM);
};
