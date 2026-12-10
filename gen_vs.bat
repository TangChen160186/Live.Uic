@echo off
setlocal EnableExtensions
REM Live.UI Visual Studio solution generator (Windows + MSVC only).
REM
REM Usage:
REM     gen_vs.bat             -> build\LiveUI.slnx (Visual Studio 2026, toolset v145)
REM     gen_vs.bat vs2022      -> build\LiveUI.sln  (change toolset to v143 in premake5.lua first)
REM
REM premake5 lookup order:
REM     1. tools\premake5\premake5.exe
REM     2. premake5.exe in PATH
REM     3. Premake 5.0.0 Windows release downloaded to tools\premake5 (first run only)

cd /d "%~dp0"

set "ACTION=%~1"
if "%ACTION%"=="" set "ACTION=vs2026"
if /I "%ACTION%"=="VS2026" set "ACTION=vs2026"
if /I "%ACTION%"=="VS2022" set "ACTION=vs2022"

if /I "%ACTION%"=="/?" goto usage
if /I "%ACTION%"=="-h" goto usage
if /I "%ACTION%"=="--help" goto usage

if /I "%ACTION%"=="vs2026" goto action_ok
if /I "%ACTION%"=="vs2022" goto action_ok
echo [gen_vs] Unsupported action "%ACTION%". Use vs2026 or vs2022.
exit /b 1

:action_ok
set "PREM_VERSION=5.0.0"
set "PREM_DIR=%~dp0tools\premake5"
set "PREM=%PREM_DIR%\premake5.exe"
set "PREM_URL=https://github.com/premake/premake-core/releases/download/v%PREM_VERSION%/premake-%PREM_VERSION%-windows.zip"

if exist "%PREM%" goto have_premake

where premake5 >nul 2>nul
if not errorlevel 1 (
    set "PREM=premake5"
    goto have_premake
)

echo [gen_vs] premake5 not found; downloading Premake %PREM_VERSION% ...
if not exist "%PREM_DIR%" mkdir "%PREM_DIR%" >nul 2>nul
set "PREM_ZIP=%TEMP%\liveui-premake-%PREM_VERSION%.zip"
powershell -NoProfile -ExecutionPolicy Bypass -Command "$ErrorActionPreference='Stop'; $ProgressPreference='SilentlyContinue'; [Net.ServicePointManager]::SecurityProtocol=[Net.SecurityProtocolType]::Tls12; Invoke-WebRequest -Uri '%PREM_URL%' -OutFile '%PREM_ZIP%' -UseBasicParsing; Expand-Archive -LiteralPath '%PREM_ZIP%' -DestinationPath '%PREM_DIR%' -Force; Unblock-File -LiteralPath '%PREM%' -ErrorAction SilentlyContinue; Remove-Item -LiteralPath '%PREM_ZIP%' -Force"
if errorlevel 1 goto download_failed
if not exist "%PREM%" goto download_failed
echo [gen_vs] Installed "%PREM%".

:have_premake
echo [gen_vs] Running premake5 %ACTION% ...
"%PREM%" %ACTION%
if errorlevel 1 goto premake_failed

set "SLN=build\LiveUI.slnx"
if /I not "%ACTION%"=="vs2026" set "SLN=build\LiveUI.sln"
if exist "%SLN%" goto solution_ready
set "SLN=build\LiveUI.slnx"
if exist "%SLN%" goto solution_ready
set "SLN=build\LiveUI.sln"
if exist "%SLN%" goto solution_ready
echo [gen_vs] ERROR: premake5 succeeded but no solution was found under build\.
exit /b 1

:solution_ready
echo.
echo [gen_vs] Solution: "%CD%\%SLN%"
if /I "%ACTION%"=="vs2022" echo [gen_vs] Note: set toolset "v143" in premake5.lua before building with VS2022.
echo [gen_vs] Open it with Visual Studio, or run build.bat to compile from the command line.
exit /b 0

:usage
echo Usage: gen_vs.bat [vs2026^|vs2022]
echo   vs2026   (default) generate build\LiveUI.slnx for Visual Studio 2026.
echo   vs2022   generate build\LiveUI.sln for Visual Studio 2022 (set toolset v143 in premake5.lua first).
echo.
echo premake5 is taken from tools\premake5, then PATH, then downloaded to tools\premake5.
exit /b 0

:download_failed
echo [gen_vs] ERROR: could not download premake5.
echo   Download manually: %PREM_URL%
echo   Extract premake5.exe to "%PREM_DIR%".
exit /b 1

:premake_failed
echo [gen_vs] ERROR: premake5 failed.
echo   The vs2026 action requires Premake 5.0.0 or newer.
exit /b 1
