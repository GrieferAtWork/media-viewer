@echo off
rem ---------------------------------------------------------------------------
rem vcvars.bat - activate the MSVC x64 environment, path resolved at run time.
rem
rem   call "%ROOT%\vcvars.bat"
rem
rem Sets VCVARS64 and calls it; errorlevel comes from vcvars64.bat.
rem Resolution order:
rem   1. VCVARS64        already resolved by the caller/the environment
rem   2. VCINSTALLDIR    set by any vcvars*.bat already run in this shell
rem   3. vswhere.exe     ships with VS 2017+ (also with Build Tools), knows
rem                      every installed edition and its location
rem ---------------------------------------------------------------------------

if defined VCVARS64 goto have

if defined VCINSTALLDIR (
    set VCVARS64=%VCINSTALLDIR%\Auxiliary\Build\vcvars64.bat
    if exist "%VCVARS64%" goto have
    set VCVARS64=
)

set VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe
if exist "%VSWHERE%" (
    for /f "delims=" %%i in ('"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find VC\Auxiliary\Build\vcvars64.bat') do (
        if not defined VCVARS64 set VCVARS64=%%i
    )
)

if not defined VCVARS64 (
    echo [error] no MSVC toolchain found: set VCVARS64 to the full path of vcvars64.bat
    exit /b 1
)

:have
call "%VCVARS64%" >nul
