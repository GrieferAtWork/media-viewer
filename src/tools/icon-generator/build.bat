@echo off
rem ---------------------------------------------------------------------------
rem build.bat - compile every .c in this folder (plain C) with the MSVC x64
rem toolchain: icon-generator.c plus glyphs.c, the glyph geometry.
rem
rem Outputs, per the project layout:
rem   tools\icon-generator\icon-generator.exe   the tool binary
rem   build\tools\icon-generator\*.obj          object files
rem ---------------------------------------------------------------------------

setlocal enabledelayedexpansion

rem Project root = three levels up from src\tools\icon-generator
set ROOT=%~dp0..\..\..
for %%i in ("%ROOT%") do set ROOT=%%~fi
set BIN=%ROOT%\tools\icon-generator
set OBJ=%ROOT%\build\tools\icon-generator

set SRCFILES=
for %%F in ("%~dp0*.c") do set SRCFILES=!SRCFILES! "%%F"

if not exist "%BIN%" mkdir "%BIN%"
if not exist "%OBJ%" mkdir "%OBJ%"

call "%ROOT%\vcvars.bat"
if errorlevel 1 (
    echo [error] vcvars64.bat failed
    exit /b 1
)

cl /nologo /W3 /TC /D_CRT_SECURE_NO_WARNINGS /Zi ^
   !SRCFILES! /Fo%OBJ%\ /Fe%BIN%\icon-generator.exe ^
   /link /DEBUG

if errorlevel 1 (
    echo [error] compilation failed
    exit /b 1
)

echo [ok] built %BIN%\icon-generator.exe
exit /b 0
