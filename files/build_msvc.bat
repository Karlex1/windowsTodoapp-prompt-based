@echo off
:: ============================================================
::  build_msvc.bat  –  Build TodoWidget with MSVC (cl.exe)
::  Run from "Developer Command Prompt for VS 2019/2022"
:: ============================================================

set SRC=todo_widget.cpp
set OUT=TodoWidget.exe

:: Optional resource compilation
if exist widget.rc (
    rc widget.rc
    set RES=widget.res
) else (
    set RES=
)

cl.exe /std:c++17 /O2 /EHsc /W3 /nologo ^
    /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN ^
    %SRC% %RES% ^
    /Fe:%OUT% ^
    /link ^
    gdiplus.lib ^
    dwmapi.lib ^
    shell32.lib ^
    comctl32.lib ^
    ole32.lib ^
    user32.lib ^
    gdi32.lib ^
    /SUBSYSTEM:WINDOWS ^
    /ENTRY:wWinMainCRTStartup

if %ERRORLEVEL% == 0 (
    echo.
    echo  [OK]  Built: %OUT%
) else (
    echo.
    echo  [ERROR] Build failed.
)
pause
