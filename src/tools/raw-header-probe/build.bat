@echo off
rem ---------------------------------------------------------------------------
rem build.bat - compile the raw header probe (plain C) against the static
rem libraw.lib built by src\external\libraw\build.bat.
rem
rem Outputs, per the project layout:
rem   tools\raw-header-probe\raw-header-probe.exe   the tool binary
rem   build\tools\raw-header-probe\*.obj            object files
rem
rem gen_synth_raw.py (same folder) writes the header fixtures the tool is run
rem on: build\temp\synth.{raf,dng,nef,tif} and {random,zeros}.bin, each also
rem truncated to 64/128/256/512/1024/2048 bytes.
rem ---------------------------------------------------------------------------

setlocal enabledelayedexpansion

rem Project root = three levels up from src\tools\raw-header-probe
set ROOT=%~dp0..\..\..
for %%i in ("%ROOT%") do set ROOT=%%~fi
set BIN=%ROOT%\tools\raw-header-probe
set OBJ=%ROOT%\build\tools\raw-header-probe
set RAWLIB=%ROOT%\src\external\libraw\lib\libraw.lib

if not exist "%RAWLIB%" call "%ROOT%\src\external\libraw\build.bat"

if not exist "%BIN%" mkdir "%BIN%"
if not exist "%OBJ%" mkdir "%OBJ%"

call "%ROOT%\vcvars.bat"
if errorlevel 1 (
    echo [error] vcvars64.bat failed
    exit /b 1
)

cl /nologo /W3 /TC /D_CRT_SECURE_NO_WARNINGS /Zi ^
   "%~dp0main.c" /Fo%OBJ%\ /Fe%BIN%\raw-header-probe.exe ^
   /link /DEBUG "%RAWLIB%"

if errorlevel 1 (
    echo [error] compilation failed
    exit /b 1
)

echo [ok] built %BIN%\raw-header-probe.exe
exit /b 0
