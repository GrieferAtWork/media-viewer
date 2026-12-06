@echo off
rem ---------------------------------------------------------------------------
rem build.bat - compile cmd-icons.c (plain C) with the MSVC x64 toolchain
rem
rem   build.bat                     -> builds cmd-icons.c (default source)
rem   build.bat cmd-icons.c
rem
rem Outputs, per the project layout:
rem   tools\cmd-icons\cmd-icons.exe     the tool binary
rem   build\tools\cmd-icons\*.obj       object files
rem ---------------------------------------------------------------------------

rem Project root = three levels up from src\tools\cmd-icons
set ROOT=%~dp0..\..\..
for %%i in ("%ROOT%") do set ROOT=%%~fi
set BIN=%ROOT%\tools\cmd-icons
set OBJ=%ROOT%\build\tools\cmd-icons
set STB=%ROOT%\src\external\stb

set SRC=%1
if "%SRC%"=="" set SRC=%~dp0cmd-icons.c

if not exist "%BIN%" mkdir "%BIN%"
if not exist "%OBJ%" mkdir "%OBJ%"

call D:\vs2022\ide\VC\Auxiliary\Build\vcvars64.bat >nul
if errorlevel 1 (
    echo [error] vcvars64.bat failed
    exit /b 1
)

cl /nologo /W3 /TC /D_CRT_SECURE_NO_WARNINGS /Zi /I"%STB%" ^
   "%SRC%" /Fo"%OBJ%\cmd-icons.obj" /Fe"%BIN%\cmd-icons.exe" ^
   /link /DEBUG

if errorlevel 1 (
    echo [error] compilation failed
    exit /b 1
)

echo [ok] built %BIN%\cmd-icons.exe
exit /b 0
