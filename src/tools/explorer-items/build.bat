@echo off
rem ---------------------------------------------------------------------------
rem build.bat - compile explorer-items.c (plain C) with the MSVC x64 toolchain
rem
rem   build.bat                     -> builds explorer-items.c (default source)
rem   build.bat explorer-items.c
rem
rem Outputs, per the project layout:
rem   tools\explorer-items\explorer-items.exe  the tool binary
rem   build\tools\explorer-items\*.obj         object files
rem ---------------------------------------------------------------------------

rem Project root = three levels up from src\tools\explorer-items
set ROOT=%~dp0..\..\..
for %%i in ("%ROOT%") do set ROOT=%%~fi
set BIN=%ROOT%\tools\explorer-items
set OBJ=%ROOT%\build\tools\explorer-items

set SRC=%1
if "%SRC%"=="" set SRC=%~dp0explorer-items.c

if not exist "%BIN%" mkdir "%BIN%"
if not exist "%OBJ%" mkdir "%OBJ%"

call D:\vs2022\ide\VC\Auxiliary\Build\vcvars64.bat
if errorlevel 1 (
    echo [error] vcvars64.bat failed
    exit /b 1
)

cl /W3 /TC /DUNICODE /D_UNICODE "%SRC%" /Fo"%OBJ%\explorer-items.obj" /Fe"%BIN%\explorer-items.exe" /link ole32.lib user32.lib shell32.lib
if errorlevel 1 (
    echo [error] compilation failed
    exit /b 1
)

echo [ok] built %BIN%\explorer-items.exe
exit /b 0
