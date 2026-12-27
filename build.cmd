@echo off
rem Author: Pandas
rem Builds build\winmm.dll (32-bit) with llvm-mingw (https://github.com/mstorsjo/llvm-mingw).
rem Set LLVM_MINGW to the llvm-mingw folder, or put its bin folder on PATH.
setlocal
cd /d "%~dp0"
set "GXX=i686-w64-mingw32-g++.exe"
if defined LLVM_MINGW set "GXX=%LLVM_MINGW%\bin\i686-w64-mingw32-g++.exe"
set "RC=i686-w64-mingw32-windres.exe"
if defined LLVM_MINGW set "RC=%LLVM_MINGW%\bin\i686-w64-mingw32-windres.exe"
if not exist build mkdir build
rem Options-menu module: included when its sources are present.
set "MENU="
if exist src\menu\menu.cpp set "MENU=-DFF_HAS_MENU src\menu\gm.cpp src\menu\menu.cpp"
"%RC%" src\core\version.rc build\version.o
if errorlevel 1 (echo BUILD FAILED - is llvm-mingw installed? Set LLVM_MINGW to its folder. & exit /b 1)
"%GXX%" -std=c++17 -O2 -s -shared -static -Wall ^
  -o build\winmm.dll ^
  src\core\dllmain.cpp src\core\lang.cpp src\core\winmm_stubs.cpp src\fps\fps.cpp src\display\display.cpp %MENU% ^
  build\version.o src\core\winmm.def -luser32 -lkernel32 -Wl,--enable-stdcall-fixup
if errorlevel 1 (echo BUILD FAILED - is llvm-mingw installed? Set LLVM_MINGW to its folder. & exit /b 1)
echo OK: build\winmm.dll
