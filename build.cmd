@echo off
setlocal
cd /d "%~dp0"

rem --- locate MSVC via vswhere and load x64 environment ---
set "VSDIR="
for /f "usebackq delims=" %%i in (`powershell -NoProfile -ExecutionPolicy Bypass -File tools\findvs.ps1`) do set "VSDIR=%%i"
if not defined VSDIR goto :novs
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1 || exit /b 1

rem --- version = timestamp YYYYMMDD_HHMMSS ---
powershell -NoProfile -ExecutionPolicy Bypass -File tools\genver.ps1 || exit /b 1

if not exist obj mkdir obj
rc /nologo /fo obj\AutoArchive.res AutoArchive.rc || exit /b 1
cl /nologo /std:c++17 /EHsc /MT /O2 /W3 /utf-8 /DUNICODE /D_UNICODE /Fo:obj\ /Fe:AutoArchive_x64.exe AutoArchive.cpp obj\AutoArchive.res /link /MACHINE:X64 /SUBSYSTEM:WINDOWS || exit /b 1

rem --- code signing (reset PSModulePath so Windows PowerShell finds the Cert: drive) ---
set "PSModulePath="
powershell -NoProfile -ExecutionPolicy Bypass -File tools\sign.ps1 -File "%~dp0AutoArchive_x64.exe"
if errorlevel 1 echo [WARN] not signed. Run first: powershell -File tools\make-cert.ps1

echo.
echo Build OK: %~dp0AutoArchive_x64.exe
endlocal
exit /b 0

:novs
echo [ERROR] MSVC x64 tools not found.
echo Install: winget install Microsoft.VisualStudio.2022.BuildTools
echo Then add the workload "Desktop development with C++" (x64).
exit /b 1
