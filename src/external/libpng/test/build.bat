@echo off
rem ---------------------------------------------------------------------------
rem build.bat - compile the libpng smoke test against the static libs
rem
rem   Usage:  src\external\libpng\test\build.bat [png-file]
rem           src\external\libpng\test\build.bat --release
rem
rem Outputs:
rem   src\external\libpng\bin\smoke.exe
rem   build\external\libpng\test-d\smoke.obj (debug), test-r\smoke.obj (release)
rem
rem libpng-<d|r>.lib and zlib-<d|r>.lib are built by their own scripts when
rem missing.
rem ---------------------------------------------------------------------------

rem Project root = four levels up from src\external\libpng\test
set ROOT=%~dp0..\..\..\..
for %%i in ("%ROOT%") do set ROOT=%%~fi

rem Variant: the default is the debug one; --release links the release libs.
set VAR=d
set MODEFLAGS=/Od /MTd
set MODEARG=
set LTCG=
for %%A in (%*) do (
    if "%%A"=="--release" (
        set VAR=r
        set MODEFLAGS=/O2 /Oi /Ob2 /Ot /Oy /GL /MT /DNDEBUG
        set MODEARG=--release
        set LTCG=/LTCG
    )
)

set INC=%ROOT%\src\external\libpng\include
set LBDIR=%ROOT%\src\external\libpng\lib
set ZLIBLIB=%ROOT%\src\external\zlib\lib\zlib-%VAR%.lib
set ZLIBINC=%ROOT%\src\external\zlib\include
set BIN=%ROOT%\src\external\libpng\bin
set OBJ=%ROOT%\build\external\libpng\test-%VAR%

if not exist "%BIN%" mkdir "%BIN%"
if not exist "%OBJ%" mkdir "%OBJ%"

if not exist "%LBDIR%\libpng-%VAR%.lib" call "%ROOT%\src\external\libpng\build.bat" %MODEARG%
if not exist "%ZLIBLIB%" call "%ROOT%\src\external\zlib\build.bat" %MODEARG%

call "%ROOT%\vcvars.bat"
if errorlevel 1 (
    echo [error] vcvars64.bat failed
    exit /b 1
)

cl /nologo /W3 /TC %MODEFLAGS% /D_CRT_SECURE_NO_WARNINGS /c /I"%INC%" /I"%ZLIBINC%" "%~dp0smoke.c" /Fo"%OBJ%\smoke.obj"
if errorlevel 1 (
    echo [error] smoke.c compile failed
    exit /b 1
)

rem /LTCG: the release lib carries whole-program-optimization objects.
link /nologo /OUT:"%BIN%\smoke.exe" %LTCG% "%OBJ%\smoke.obj" "%LBDIR%\libpng-%VAR%.lib" "%ZLIBLIB%"
if errorlevel 1 (
    echo [error] smoke.exe link failed
    exit /b 1
)

echo [ok] built %BIN%\smoke.exe
exit /b 0
