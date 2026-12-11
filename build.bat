@echo off
rem Builds wrapper\build\out\Release\d3d9.dll (32-bit) and launcher\build\Release\HarryPotterGobletOfFire.exe and copies
rem them into game\ (made by tools\build.py), with the default GoFRevived.ini. Needs Visual Studio 2022 with the C++
rem desktop tools.
setlocal
set "CMAKE=%ProgramFiles%\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
if not exist "%CMAKE%" set CMAKE=cmake
cd /d "%~dp0"
if not exist wrapper\build\CMakeCache.txt (
    "%CMAKE%" -S wrapper -B wrapper\build -A Win32 || exit /b 1
)
"%CMAKE%" --build wrapper\build --config Release -- /m /v:minimal || exit /b 1
if not exist launcher\build mkdir launcher\build
if not exist launcher\build\gof.ico if exist game\gof_icon.ico copy /y game\gof_icon.ico launcher\build\gof.ico >nul
if not exist launcher\build\CMakeCache.txt (
    "%CMAKE%" -S launcher -B launcher\build -A Win32 || exit /b 1
)
"%CMAKE%" --build launcher\build --config Release -- /m /v:minimal || exit /b 1
if exist game\gof_f.exe (
    copy /y wrapper\build\out\Release\d3d9.dll game\ >nul
    copy /y launcher\build\Release\HarryPotterGobletOfFire.exe game\ >nul
    if not exist game\GoFRevived.ini copy /y wrapper\GoFRevived.ini game\ >nul
    echo game\d3d9.dll and game\HarryPotterGobletOfFire.exe updated
) else (
    echo game\ not built yet: run python tools\build.py
)
