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

#include "Standalone.h"

#include "MainDialog.h"
#include "Resource.h"
#include "Utilities.h"

#include <NtFile.h>

#include <cstddef>
#include <span>
#include <utility>
#include <vector>

static INT_PTR CALLBACK StandaloneDialogProc(HWND dialog, UINT msg, WPARAM wparam, LPARAM lparam) {
  const auto result = wnd::DialogProcClassBinder<MainDialog, const std::vector<nt::Path>>(dialog, msg, wparam, lparam);
  if (msg == WM_NCDESTROY)
    PostQuitMessage(0);
  return result;
}

int RunStandaloneDialog(const std::vector<nt::Path>& paths, HWND parent, int show_cmd) {
  const auto dialog = wnd::CreateDialogFromChildDialogResourceParam(
    MAKEINTRESOURCEW(IDD_MAIN),
    parent,
    &StandaloneDialogProc,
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
  _In_opt_ HWND parent,
  _In_ HINSTANCE,
  _In_ LPCWSTR command_line,
  _In_ int show_cmd
) {
  if (!*command_line)
    return 0;

  auto argc = 0;
  const auto argv = CommandLineToArgvW(command_line, &argc);
  // Resolve relative paths up front before anything can change the working directory.
  std::vector<nt::Path> paths;
  for (const auto arg : std::span{argv, static_cast<size_t>(argc)})
    if (nt::Path path; NT_SUCCESS(nt::Path::FromWin32(arg, path)))
      paths.push_back(std::move(path));
  LocalFree(argv);

  if (paths.empty())
    return 0;

  // StandaloneStub sets this in its manifest, rundll32 doesn't.
  SetProcessDPIAware();

  INITCOMMONCONTROLSEX controls{
    sizeof(INITCOMMONCONTROLSEX),
    ICC_WIN95_CLASSES | ICC_LINK_CLASS
  };
  InitCommonControlsEx(&controls);

  return RunStandaloneDialog(paths, parent, show_cmd);
}
