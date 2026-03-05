@echo off
:: ============================================================
::  build.bat  –  Build TodoWidget with MinGW-w64 (g++)
::  Download MinGW: https://winlibs.com  (select UCRT, Win64)
:: ============================================================

set SRC=todo_widget.cpp
set OUT=TodoWidget.exe
set ICON=widget.res

:: Optional: compile icon resource (requires windres in MinGW)
if exist widget.ico (
    windres widget.rc -O coff -o %ICON%
    set RES=%ICON%
) else (
    set RES=
)

x86_64-w64-mingw32-g++ ^
    -std=c++17 ^
    -O2 ^
    -o %OUT% ^
    %SRC% %RES% ^
    -lgdiplus ^
    -ldwmapi ^
    -lshell32 ^
    -lcomctl32 ^
    -lole32 ^
    -mwindows ^
    -municode ^
    -static-libgcc ^
    -static-libstdc++

if %ERRORLEVEL% == 0 (
    echo.
    echo  [OK]  Built: %OUT%
    echo  Size: 
    for %%F in (%OUT%) do echo        %%~zF bytes
) else (
    echo.
    echo  [ERROR] Build failed. Check errors above.
)
pause
