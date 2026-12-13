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
#include "FileList.h"
#include "hash_colors.h"
#include "utl.h"
#include "virustotal.h"
#include "wnd.h"

class Exporter;
class Coordinator;

// Main hashing UI, hosted either as an Explorer property page or a standalone window.
class MainDialog {
  static constexpr auto k_status_update_timer_id = (UINT_PTR)0x7c253816f7ef92ea;

  enum ColIndex : int {
    ColIndex_Filename,
    ColIndex_Algorithm,
    ColIndex_Hash
  };

  HWND _hwnd{};
  utl::UniqueFont _font{utl::GetDPIScaledFont()};
  utl::UniqueFont _mono_font{utl::GetDPIScaledFont(L"Lucida Console")};
  utl::UniqueIcon _summary_icon{};
  utl::UniqueIcon _vt_icon{};
  utl::UniqueIcon _settings_icon{};
  Coordinator* _prop_page;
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
  MAKE_IDC_MEMBER(_hwnd, ALGORITHM_LIST);
  MAKE_IDC_MEMBER(_hwnd, PROGRESS);
  MAKE_IDC_MEMBER(_hwnd, BUTTON_VT);
  MAKE_IDC_MEMBER(_hwnd, BUTTON_SUMMARY);

  unsigned _count_error{};
  unsigned _count_match{};
  unsigned _count_mismatch{};
  unsigned _count_unknown{};

  ColIndex _last_sort_col = ColIndex_Filename;
  bool _last_sort_asc = true;

  bool _temporary_status{};
  bool _finished{};
  // Re-entrancy guard during WM_PASTE; volatile prevents optimization across Win32 callbacks.
  volatile bool _pasting{};
  HashColorType _check_against_color{HashColorType::Unknown};
  utl::UniqueBrush _check_against_brush{};
  std::future<vt::Reports> _vt_reports{};
  std::future<NTSTATUS> _export_status{};
  // Deferred close while a background export is still writing.
  bool _closing{};
  size_t _vt_algorithm{};

  INT_PTR CustomDrawListView(LPARAM lparam) const;
  static LRESULT CALLBACK HashEditSubclassProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, UINT_PTR id, DWORD_PTR ref);

  std::string GetSumfileAsString(const Exporter* exporter, bool for_clipboard);
  std::vector<std::vector<uint8_t>> FindHashes(std::wstring_view text) const;
  void AddItemToFileList(LPCWSTR filename, LPCWSTR algorithm, LPCWSTR hash, LPARAM lparam);
  void CopyToClipboard(std::wstring_view text);
  void SetTempStatus(LPCWSTR status, UINT time);
  void UpdateDefaultStatus(bool force_reset = false);

  void ListDoubleClick(int item, int subitem);
  void ListPopupMenu(POINT pt);
  void ListSort(ColIndex col, bool desc);

  void FileFinished(const FileList::File& file);
  void AllFilesFinished();

public:
  MainDialog(HWND hwnd, void* prop_page);
  ~MainDialog();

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
