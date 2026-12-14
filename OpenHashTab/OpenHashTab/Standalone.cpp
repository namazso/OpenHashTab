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
#include "Standalone.h"

#include "MainDialog.h"
#include "utl.h"

static INT_PTR CALLBACK StandaloneDlgProc(HWND dialog, UINT msg, WPARAM wparam, LPARAM lparam) {
  const auto result = wnd::DlgProcClassBinder<MainDialog, const std::vector<nt::Path>>(dialog, msg, wparam, lparam);
  if (msg == WM_NCDESTROY)
    PostQuitMessage(0);
  return result;
}

int RunStandaloneDialog(const std::vector<nt::Path>& paths, HWND parent, int show_cmd) {
  const auto dialog = wnd::CreateDialogFromChildDialogResourceParam(
    MAKEINTRESOURCEW(IDD_OPENHASHTAB_PROPPAGE),
    parent,
    &StandaloneDlgProc,
    reinterpret_cast<LPARAM>(&paths)
  );

  MSG msg{};

  if (dialog) {
    ShowWindow(dialog, show_cmd);

    while (GetMessageW(&msg, nullptr, 0, 0)) {
      if (!IsDialogMessageW(dialog, &msg)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
      }
    }
  }

  return (int)msg.wParam;
}

extern "C" int APIENTRY StandaloneEntryW(
  _In_opt_ HWND hWnd,
  _In_ HINSTANCE,
  _In_ LPCWSTR lpCmdLine,
  _In_ int nShowCmd
) {
  if (!*lpCmdLine)
    return 0;

  auto argc = 0;
  const auto argv = CommandLineToArgvW(lpCmdLine, &argc);
  // Resolve relative paths up front before anything can change the working directory.
  std::vector<nt::Path> files;
  for (const auto arg : std::span{argv, static_cast<size_t>(argc)})
    if (nt::Path path; NT_SUCCESS(nt::Path::FromWin32(arg, path)))
      files.push_back(std::move(path));
  LocalFree(argv);

  if (files.empty())
    return 0;

  // StandaloneStub sets this in its manifest, rundll32 doesn't.
  SetProcessDPIAware();

  INITCOMMONCONTROLSEX iccex{
    sizeof(INITCOMMONCONTROLSEX),
    ICC_WIN95_CLASSES | ICC_LINK_CLASS
  };
  InitCommonControlsEx(&iccex);

  return RunStandaloneDialog(files, hWnd, nShowCmd);
}
