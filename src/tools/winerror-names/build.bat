@echo off
rem ---------------------------------------------------------------------------
rem build.bat - generate src\app\tests\winerror_names.c.
rem
rem Runs the Python script that scans the SDK's winerror.h and writes the
rem error-code -> macro-name table used by the self-test suite. The script asks
rem cl (/nologo /showIncludes over a stub that includes windows.h) which
rem winerror.h the toolchain resolves to; this script only provides the MSVC
rem environment that makes cl available, and its scratch files land in
rem build\temp.
rem
rem The script regenerates the output only when the header or the script is
rem newer than it; --force overrides that.
rem
rem Run:
rem   build.bat [--header <winerror.h>] [--out <file.c>] [--force] [--verbose]
rem ---------------------------------------------------------------------------

setlocal enabledelayedexpansion

set ROOT=%~dp0..\..\..
for %%i in ("%ROOT%") do set ROOT=%%~fi
set SCRIPT=%~dp0winerror_names.py
set OUT=%ROOT%\src\app\tests\winerror_names.c
set TEMPDIR=%ROOT%\build\temp

set PYTHON=D:\Python39\python.exe
if not exist "%PYTHON%" set PYTHON=python

call "%ROOT%\vcvars.bat"
if errorlevel 1 (
    echo [error] vcvars.bat failed
    exit /b 1
)

if not exist "%TEMPDIR%" mkdir "%TEMPDIR%"

"%PYTHON%" "%SCRIPT%" --out "%OUT%" --temp "%TEMPDIR%" %*
if errorlevel 1 (
    echo [error] winerror_names.py failed
    exit /b 1
)

echo [ok] generated %OUT%
exit /b 0
