@echo off
rem ---------------------------------------------------------------------------
rem build.bat - compile the libpng smoke test against the static libs
rem
rem   Usage:  src\external\libpng\test\build.bat [png-file]
rem
rem Outputs:
rem   src\external\libpng\bin\smoke.exe
rem   build\external\libpng\test\smoke.obj
rem
rem libpng.lib and zlib.lib are built by their own scripts when missing.
rem ---------------------------------------------------------------------------

rem Project root = four levels up from src\external\libpng\test
set ROOT=%~dp0..\..\..\..
for %%i in ("%ROOT%") do set ROOT=%%~fi

set INC=%ROOT%\src\external\libpng\include
set LBDIR=%ROOT%\src\external\libpng\lib
set ZLIBLIB=%ROOT%\src\external\zlib\lib\zlib.lib
set ZLIBINC=%ROOT%\src\external\zlib\include
set BIN=%ROOT%\src\external\libpng\bin
set OBJ=%ROOT%\build\external\libpng\test

if not exist "%BIN%" mkdir "%BIN%"
if not exist "%OBJ%" mkdir "%OBJ%"

if not exist "%LBDIR%\libpng.lib" call "%ROOT%\src\external\libpng\build.bat"
if not exist "%ZLIBLIB%" call "%ROOT%\src\external\zlib\build.bat"

call "%ROOT%\vcvars.bat"
if errorlevel 1 (
    echo [error] vcvars64.bat failed
    exit /b 1
)

cl /nologo /W3 /TC /O2 /D_CRT_SECURE_NO_WARNINGS /c /I"%INC%" /I"%ZLIBINC%" "%~dp0smoke.c" /Fo"%OBJ%\smoke.obj"
if errorlevel 1 (
    echo [error] smoke.c compile failed
    exit /b 1
)

link /nologo /OUT:"%BIN%\smoke.exe" "%OBJ%\smoke.obj" "%LBDIR%\libpng.lib" "%ZLIBLIB%"
if errorlevel 1 (
    echo [error] smoke.exe link failed
    exit /b 1
)

echo [ok] built %BIN%\smoke.exe
exit /b 0
