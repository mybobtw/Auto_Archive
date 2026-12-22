@echo off
setlocal
cd /d "%~dp0"

rem --- locate MSVC via vswhere and load x64 environment ---
set "VSDIR="
set "VSINST=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer"
if not exist "%VSINST%\vswhere.exe" goto :novs
pushd "%VSINST%"
for /f "delims=" %%i in ('.\vswhere.exe -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath') do set "VSDIR=%%i"
popd
if not defined VSDIR goto :novs
set VSCMD_SKIP_SENDTELEMETRY=1
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1 || exit /b 1

rem --- version = timestamp YYYYMMDD_HHMMSS ---
if not exist obj mkdir obj
if not exist build mkdir build
cl /nologo /std:c++17 /MT /W3 /utf-8 /Fo:obj\ /Fe:obj\genver.exe src\genver.cpp || exit /b 1
obj\genver.exe || exit /b 1

rc /nologo /i src /fo obj\AutoArchive.res src\AutoArchive.rc || exit /b 1
cl /nologo /std:c++17 /EHsc /MT /O2 /W3 /utf-8 /DUNICODE /D_UNICODE /Fo:obj\ /Fe:build\AutoArchive_x64.exe src\AutoArchive.cpp obj\AutoArchive.res /link /MACHINE:X64 /SUBSYSTEM:WINDOWS || exit /b 1

rem --- code signing ---
where signtool >nul 2>&1
if errorlevel 1 (
    echo [WARN] not signed. signtool.exe not found, install the Windows SDK.
) else (
    signtool sign /fd SHA256 /s My /n "AutoArchive Self-Signed" /d "AutoArchive" "%~dp0build\AutoArchive_x64.exe"
    if errorlevel 1 echo [WARN] not signed. Run first: tools\make-cert.cmd
)

echo.
echo Build OK: %~dp0build\AutoArchive_x64.exe
endlocal
exit /b 0

:novs
echo [ERROR] MSVC x64 tools not found.
echo Install: winget install Microsoft.VisualStudio.2022.BuildTools
echo Then add the workload "Desktop development with C++" (x64).
exit /b 1
