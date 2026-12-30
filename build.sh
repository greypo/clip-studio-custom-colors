#!/bin/bash
# Builds dist/osqp.dll. Needs: clang, lld, llvm-dlltool, and Wine's headers (/usr/include/wine).
set -e
cd "$(dirname "$0")"; mkdir -p build dist
imp() { { echo "LIBRARY $1.dll"; echo EXPORTS; printf '%s\n' ${@:2}; } > build/$1.def; llvm-dlltool -m i386:x86-64 -d build/$1.def -l build/$1.lib; }
imp kernel32 GetModuleHandleW GetModuleFileNameW GetEnvironmentVariableW CreateDirectoryW CreateFileW WriteFile CloseHandle \
  GetPrivateProfileStringW GetPrivateProfileIntW WritePrivateProfileStringW VirtualAlloc VirtualProtect FlushInstructionCache \
  GetCurrentProcess GetCurrentThreadId DisableThreadLibraryCalls LoadLibraryW GetProcAddress GetSystemDirectoryW MulDiv \
  lstrlenA lstrcmpA lstrcmpW lstrcmpiW lstrcatW lstrcpyW GetLastError GetCurrentProcessId \
  CreateThread GetPrivateProfileSectionNamesW lstrlenW VirtualFree lstrcmpiA
imp user32 wsprintfW RedrawWindow EnumThreadWindows CreateWindowExW DestroyWindow DefWindowProcW RegisterClassW LoadCursorW ShowWindow \
  SetForegroundWindow SendMessageW SendDlgItemMessageW GetDlgItem CheckDlgButton IsDlgButtonChecked InvalidateRect FillRect FrameRect \
  InflateRect DrawFocusRect DrawTextW GetSysColor GetSysColorBrush GetDC ReleaseDC MessageBoxW SetTimer KillTimer AdjustWindowRectEx \
  SetWindowsHookExW CallNextHookEx GetKeyState IsDialogMessageW IsChild wsprintfA CreateIcon GetAsyncKeyState \
  GetForegroundWindow GetWindowThreadProcessId RegisterWindowMessageW SendNotifyMessageW \
  PostMessageW GetMessageW TranslateMessage DispatchMessageW SetDlgItemTextW GetDlgItemTextW SetFocus SetScrollInfo SetScrollPos GetDlgCtrlID
imp gdi32 CreateSolidBrush DeleteObject SetBkMode SetTextColor CreateFontW GetDeviceCaps StretchDIBits
imp comdlg32 ChooseColorW
imp ole32 CoInitializeEx
imp shell32 ShellExecuteW Shell_NotifyIconW
CF="--target=x86_64-w64-windows-gnu -O2 -ffreestanding -fno-stack-protector -mno-stack-arg-probe -Wall -Wno-pragma-pack -Wno-ignored-attributes -Wno-misleading-indentation -nostdinc -isystem $(clang -print-resource-dir)/include -isystem /usr/include/wine/msvcrt -isystem /usr/include/wine/windows"
clang $CF -c src/csp_colors.c -o build/csp_colors.o
lld-link /dll /nologo /nodefaultlib /entry:DllMain /machine:x64 /subsystem:windows /dynamicbase /nxcompat /timestamp:0 \
  /def:src/osqp.def /out:dist/osqp.dll /implib:build/out.lib build/*.o build/{kernel32,user32,gdi32,comdlg32,shell32,ole32}.lib
ls -l dist/osqp.dll
