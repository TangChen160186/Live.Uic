@echo off
setlocal
REM Live.UI build helper (Windows + MSVC only).
REM Usage:
REM     build.bat            -> Debug
REM     build.bat Release    -> Release

cd /d "%~dp0"

set "CONFIG=%~1"
if "%CONFIG%"=="" set "CONFIG=Debug"

where premake5 >nul 2>nul
if errorlevel 1 (
    echo [build] premake5 was not found in PATH.
    echo [build] Download it from https://premake.github.io/ and put it in PATH.
    exit /b 1
)

echo [build] Generating Visual Studio solution...
premake5 vs2026
if errorlevel 1 exit /b 1

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
    echo [build] vswhere.exe not found. Install Visual Studio 2022/2026 with the C++ workload.
    exit /b 1
)

set "MSBUILD="
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.Component.MSBuild -find MSBuild\**\Bin\MSBuild.exe`) do set "MSBUILD=%%i"
if not defined MSBUILD (
    echo [build] MSBuild not found. Open build\LiveUI.slnx in Visual Studio instead.
    exit /b 1
)

set "SLN=%CD%\build\LiveUI.sln"
if not exist "%SLN%" set "SLN=%CD%\build\LiveUI.slnx"

echo [build] Building %CONFIG% ^| x64...
"%MSBUILD%" "%SLN%" /m /p:Configuration=%CONFIG% /p:Platform=x64
if errorlevel 1 exit /b 1

echo [build] Done: build\bin\%CONFIG%\liveui_tests.exe
echo [build]       build\bin\%CONFIG%\null_backend.exe
endlocal
