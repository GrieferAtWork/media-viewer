@echo off
rem ---------------------------------------------------------------------------
rem build.bat - compile icon-generator.c (plain C) with the MSVC x64 toolchain
rem
rem   build.bat                     -> builds icon-generator.c (default source)
rem   build.bat icon-generator.c
rem
rem Outputs, per the project layout:
rem   tools\icon-generator\icon-generator.exe   the tool binary
rem   build\tools\icon-generator\*.obj          object files
rem ---------------------------------------------------------------------------

rem Project root = three levels up from src\tools\icon-generator
set ROOT=%~dp0..\..\..
for %%i in ("%ROOT%") do set ROOT=%%~fi
set BIN=%ROOT%\tools\icon-generator
set OBJ=%ROOT%\build\tools\icon-generator

set SRC=%1
if "%SRC%"=="" set SRC=%~dp0icon-generator.c

if not exist "%BIN%" mkdir "%BIN%"
if not exist "%OBJ%" mkdir "%OBJ%"

call D:\vs2022\ide\VC\Auxiliary\Build\vcvars64.bat >nul
if errorlevel 1 (
    echo [error] vcvars64.bat failed
    exit /b 1
)

cl /nologo /W3 /TC /D_CRT_SECURE_NO_WARNINGS /Zi ^
   "%SRC%" /Fo"%OBJ%\icon-generator.obj" /Fe"%BIN%\icon-generator.exe" ^
   /link /DEBUG

if errorlevel 1 (
    echo [error] compilation failed
    exit /b 1
)

echo [ok] built %BIN%\icon-generator.exe
exit /b 0
