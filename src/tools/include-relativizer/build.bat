@echo off
rem ---------------------------------------------------------------------------
rem build.bat - compile the include relativizer.
rem
rem Plain C (stdio/string/stdlib only), so it runs with any toolchain and needs
rem no Windows headers.
rem
rem Outputs, per the project layout:
rem   tools\include-relativizer\include-relativizer.exe   the tool binary
rem   build\tools\include-relativizer\*.obj               object files
rem
rem Run:
rem   include-relativizer.exe [-I<include-dir>]... [-f<file>]... [--dry-run] [--verbose]
rem ---------------------------------------------------------------------------

setlocal enabledelayedexpansion

rem Project root = three levels up from src\tools\include-relativizer
set ROOT=%~dp0..\..\..
for %%i in ("%ROOT%") do set ROOT=%%~fi
set SRC=%~dp0main.c
set BIN=%ROOT%\tools\include-relativizer
set OBJ=%ROOT%\build\tools\include-relativizer
set EXE=%BIN%\include-relativizer.exe

if not exist "%BIN%" mkdir "%BIN%"
if not exist "%OBJ%" mkdir "%OBJ%"

rem Recompile when the binary is missing or older than the source.
set STALE=1
if exist "%EXE%" (
    powershell -NoProfile -Command "if ((Get-Item '%SRC%').LastWriteTime -le (Get-Item '%EXE%').LastWriteTime) { exit 1 }"
    if errorlevel 1 set STALE=0
)

if %STALE% equ 0 (
    echo [skip] tools\include-relativizer\include-relativizer.exe up to date
    exit /b 0
)

call "%ROOT%\vcvars.bat"
if errorlevel 1 (
    echo [error] vcvars64.bat failed
    exit /b 1
)

cl /nologo /W3 /TC /Zi /D_CRT_SECURE_NO_WARNINGS ^
   "%SRC%" /Fo%OBJ%\ /Fe%BIN%\include-relativizer.exe ^
   /link /DEBUG

if errorlevel 1 (
    echo [error] include-relativizer compilation failed
    exit /b 1
)

echo [ok] built %EXE%
exit /b 0
