@echo off
rem ---------------------------------------------------------------------------
rem build.bat - compile apng-unpacker.c with the MSVC x64 toolchain,
rem statically linked against the local release libpng + zlib builds.
rem
rem   build.bat                        -> builds apng-unpacker.c
rem   build.bat apng-unpacker.c
rem
rem Outputs, per the project layout:
rem   tools\apng-unpacker\apng-unpacker.exe   the tool binary
rem   build\tools\apng-unpacker\*.obj         object files
rem ---------------------------------------------------------------------------

rem Project root = three levels up from src\tools\apng-unpacker
set ROOT=%~dp0..\..\..
for %%i in ("%ROOT%") do set ROOT=%%~fi
set BIN=%ROOT%\tools\apng-unpacker
set OBJ=%ROOT%\build\tools\apng-unpacker
set LBDIR=%ROOT%\src\external\libpng\lib
set ZLIBLIB=%ROOT%\src\external\zlib\lib\zlib-r.lib

set SRC=%1
if "%SRC%"=="" set SRC=%~dp0apng-unpacker.c

if not exist "%BIN%" mkdir "%BIN%"
if not exist "%OBJ%" mkdir "%OBJ%"

if not exist "%LBDIR%\libpng-r.lib" (
    echo [error] missing %LBDIR%\libpng-r.lib - run src\external\libpng\build.bat --release first
    exit /b 1
)
if not exist "%ZLIBLIB%" (
    echo [error] missing %ZLIBLIB% - run src\external\zlib\build.bat first
    exit /b 1
)

call "%ROOT%\vcvars.bat"
if errorlevel 1 (
    echo [error] vcvars64.bat failed
    exit /b 1
)

cl /nologo /W3 /TC /O2 /Zi /D_CRT_SECURE_NO_WARNINGS ^
   "%SRC%" /Fo"%OBJ%\apng-unpacker.obj" /Fe"%BIN%\apng-unpacker.exe" ^
   /link /DEBUG /LTCG "%LBDIR%\libpng-r.lib" "%ZLIBLIB%"
if errorlevel 1 (
    echo [error] compilation failed
    exit /b 1
)

echo [ok] built %BIN%\apng-unpacker.exe
exit /b 0
