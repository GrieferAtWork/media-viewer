@echo off
rem ---------------------------------------------------------------------------
rem build.bat - build a static sqlite.lib for the MSVC x64 toolchain
rem
rem   Usage:  src\external\sqlite\build.bat
rem           src\external\sqlite\build.bat --clean
rem
rem sqlite is shipped as the amalgamation: one translation unit (src\sqlite3.c)
rem and the two public headers already present in include\. The headers are
rem self-contained C, so the viewer links the lib directly; no dll is involved.
rem
rem Layout produced (per the project structure):
rem   src\external\sqlite\include\   sqlite3.h, sqlite3ext.h
rem   src\external\sqlite\lib\       sqlite.lib    (static, x64)
rem   build\external\sqlite\         sqlite3.obj + sqlite.pdb
rem
rem Linking sqlite.lib needs: kernel32.lib user32.lib advapi32.lib
rem ---------------------------------------------------------------------------

setlocal enabledelayedexpansion

rem Project root = three levels up from src\external\sqlite
set ROOT=%~dp0..\..\..
for %%i in ("%ROOT%") do set ROOT=%%~fi

set SRC=%ROOT%\src\external\sqlite\src
set INC=%ROOT%\src\external\sqlite\include
set LBDIR=%ROOT%\src\external\sqlite\lib
set OBJ=%ROOT%\build\external\sqlite

if not exist "%INC%" mkdir "%INC%"
if not exist "%LBDIR%" mkdir "%LBDIR%"
if not exist "%OBJ%" mkdir "%OBJ%"

if "%1"=="--clean" (
    echo [clean] removing %OBJ%
    rd /s /q "%OBJ%"
    if not exist "%OBJ%" mkdir "%OBJ%"
)

rem include\sqlite3.h and include\sqlite3ext.h are the headers matching this
rem amalgamation; they are not generated, only checked.
if not exist "%INC%\sqlite3.h" (
    echo [error] %INC%\sqlite3.h missing
    exit /b 1
)

call "%ROOT%\vcvars.bat"
if errorlevel 1 (
    echo [error] vcvars64.bat failed
    exit /b 1
)

rem ---------------------------------------------------------------------------
rem compile: rebuild sqlite3.obj only if it is missing or older than the source
rem ---------------------------------------------------------------------------
set STALELIST=%OBJ%\staleness.txt
powershell -NoProfile -Command "$s=(Get-Item -LiteralPath '%SRC%\sqlite3.c').LastWriteTime; $o='%OBJ%\sqlite3.obj'; if ((Test-Path -LiteralPath $o) -and ((Get-Item -LiteralPath $o).LastWriteTime -ge $s)) { 'fresh' } else { 'stale' }" > "%STALELIST%"
if errorlevel 1 (
    echo [error] staleness check failed
    exit /b 1
)
set STALE=stale
for /f "usebackq delims=" %%i in ("%STALELIST%") do set STALE=%%i

set CFLAGS=/nologo /W3 /TC /O2 /c /Zi /D_CRT_SECURE_NO_WARNINGS /I"%INC%"

if "%STALE%"=="fresh" (
    echo [skip] sqlite3.obj up to date
) else (
    echo [compile] sqlite3.c
    cd /d "%OBJ%"
    cl %CFLAGS% /Fd"%OBJ%\sqlite.pdb" "%SRC%\sqlite3.c"
    set CLERR=!errorlevel!
    cd /d "%ROOT%"
    if !CLERR! neq 0 (
        echo [error] sqlite compile failed
        exit /b 1
    )
)

rem ---------------------------------------------------------------------------
rem bundle
rem ---------------------------------------------------------------------------
if not exist "%OBJ%\sqlite3.obj" (
    echo [error] no sqlite3.obj in %OBJ%
    exit /b 1
)

lib /nologo /OUT:"%LBDIR%\sqlite.lib" "%OBJ%\sqlite3.obj"
if errorlevel 1 (
    echo [error] sqlite.lib bundling failed
    exit /b 1
)
echo [ok] %LBDIR%\sqlite.lib

echo [done] static sqlite built for MSVC x64
exit /b 0
