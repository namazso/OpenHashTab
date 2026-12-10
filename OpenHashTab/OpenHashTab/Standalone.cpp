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

#include "Coordinator.h"
#include "MainDialog.h"
#include "utl.h"

int RunStandaloneDialog(const std::list<nt::Path>& files, HWND parent, int show_cmd) {
  const auto coordinator = new StandaloneCoordinator(files);

  const auto dialog = wnd::CreateDialogFromChildDialogResourceParam(
    utl::GetInstance(),
    MAKEINTRESOURCEW(IDD_OPENHASHTAB_PROPPAGE),
    parent,
    &wnd::DlgProcClassBinder<MainDialog>,
    reinterpret_cast<LPARAM>(coordinator)
  );

  MSG msg{};

  if (dialog) {
    ShowWindow(dialog, show_cmd);

    // Main message loop:
    while (GetMessageW(&msg, nullptr, 0, 0)) {
      if (!IsDialogMessageW(dialog, &msg)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
      }
    }
  }

  // Whatever is still being hashed is given up on, which is not waited for
  coordinator->Dereference();

  return (int)msg.wParam;
}

// rundll32 OpenHashTab.dll,StandaloneEntry <args>
extern "C" int APIENTRY StandaloneEntryW(
  _In_opt_ HWND hWnd,
  _In_ HINSTANCE hRunDLLInstance,
  _In_ LPCWSTR lpCmdLine,
  _In_ int nShowCmd
) {
  UNREFERENCED_PARAMETER(hWnd);
  UNREFERENCED_PARAMETER(hRunDLLInstance);

  if (!*lpCmdLine)
    return 0;

  auto argc = 0;
  const auto argv = CommandLineToArgvW(lpCmdLine, &argc);
  // What is relative in the arguments is so to the current directory, so they are resolved while that is still
  // the one they were given in
  std::list<nt::Path> files;
  for (auto i = 0; i < argc; ++i)
    if (nt::Path path; NT_SUCCESS(nt::Path::FromWin32(argv[i], path)))
      files.push_back(std::move(path));
  LocalFree(argv);

  if (files.empty())
    return 0;

  // TODO: Support per monitor / v2 DPI awareness too
  SetProcessDPIAware();

  INITCOMMONCONTROLSEX iccex{
    sizeof(INITCOMMONCONTROLSEX),
    ICC_WIN95_CLASSES | ICC_LINK_CLASS
  };
  InitCommonControlsEx(&iccex);

  return RunStandaloneDialog(files, hWnd, nShowCmd);
}
