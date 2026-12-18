@echo off
rem ---------------------------------------------------------------------------
rem build.bat - build a static zlib.lib for the MSVC x64 toolchain
rem
rem   Usage:  src\external\zlib\build.bat               -> lib\zlib-d.lib
rem           src\external\zlib\build.bat --release     -> lib\zlib-r.lib
rem           src\external\zlib\build.bat --clean       wipe the object directory
rem
rem zlib is C. The library is the codec itself: the fifteen units at the root of
rem the source tree. The upstream build files, the contrib utilities (minizip,
rem puff, blast, ...) and the test harness (test\, examples\) are not compiled.
rem
rem Layout produced (per the project structure):
rem   src\external\zlib\include\   zlib.h, zconf.h
rem   src\external\zlib\lib\       zlib-d.lib, zlib-r.lib (static, x64)
rem   build\external\zlib-d\       object files + zlib.pdb (debug variant)
rem   build\external\zlib-r\       object files + zlib.pdb (release variant)
rem
rem Linking zlib-d.lib / zlib-r.lib needs: the CRT only.
rem ---------------------------------------------------------------------------

setlocal enabledelayedexpansion

rem Project root = three levels up from src\external\zlib
set ROOT=%~dp0..\..\..
for %%i in ("%ROOT%") do set ROOT=%%~fi

rem Variant: the default is the debug one (matches out\media-viewer-d.exe),
rem --release builds the one the optimized app links against.
set VAR=d
set MODEFLAGS=/Od /MTd
set VARIANTFLAGS=/DZLIB_DEBUG
for %%A in (%*) do (
    if "%%A"=="--release" (
        set VAR=r
        set MODEFLAGS=/O2 /Oi /Ob2 /Ot /Oy /GL /MT
        set VARIANTFLAGS=/DNDEBUG
    )
)

set SRC=%ROOT%\src\external\zlib\src
set INC=%ROOT%\src\external\zlib\include
set LBDIR=%ROOT%\src\external\zlib\lib
set OBJ=%ROOT%\build\external\zlib-%VAR%
set OUTLIB=%LBDIR%\zlib-%VAR%.lib

if not exist "%INC%" mkdir "%INC%"
if not exist "%LBDIR%" mkdir "%LBDIR%"
if not exist "%OBJ%" mkdir "%OBJ%"

if "%1"=="--clean" (
    echo [clean] removing %OBJ%
    rd /s /q "%OBJ%"
    if not exist "%OBJ%" mkdir "%OBJ%"
)

call "%ROOT%\src\external\flagstamp.bat" "%OBJ%" "%MODEFLAGS% %VARIANTFLAGS%"

rem The public API is zlib.h; it pulls in zconf.h. Both sit flat in include\;
rem the units reach their private headers (deflate.h, inflate.h, gzguts.h, ...)
rem through the /I on the source directory.
for %%F in (zlib.h zconf.h) do (
    powershell -NoProfile -Command "$src=Join-Path '%SRC%' '%%F'; $dst=Join-Path '%INC%' '%%F'; if (-not (Test-Path -LiteralPath $dst) -or (Get-Content -Raw $src) -ne (Get-Content -Raw $dst)) { Copy-Item -LiteralPath $src -Destination $dst -Force }"
    if errorlevel 1 (
        echo [error] header copy failed
        exit /b 1
    )
)

call "%ROOT%\vcvars.bat"
if errorlevel 1 (
    echo [error] vcvars64.bat failed
    exit /b 1
)

rem ---------------------------------------------------------------------------
rem Sources: the codec units.
rem A response file feeds them all to cl in one parallel (/MP) pass.
rem ---------------------------------------------------------------------------
set SRCLIST=%OBJ%\sources.txt
(
    echo "%SRC%\adler32.c"
    echo "%SRC%\compress.c"
    echo "%SRC%\crc32.c"
    echo "%SRC%\deflate.c"
    echo "%SRC%\gzclose.c"
    echo "%SRC%\gzlib.c"
    echo "%SRC%\gzread.c"
    echo "%SRC%\gzwrite.c"
    echo "%SRC%\infback.c"
    echo "%SRC%\inffast.c"
    echo "%SRC%\inflate.c"
    echo "%SRC%\inftrees.c"
    echo "%SRC%\trees.c"
    echo "%SRC%\uncompr.c"
    echo "%SRC%\zutil.c"
) > "%SRCLIST%"

rem Keep only the units whose .obj is missing or older than its source or the
rem newest header anywhere in the library.
set STALELIST=%OBJ%\stale_sources.txt
powershell -NoProfile -Command "$obj='%OBJ%'; $hdr=Get-ChildItem -Path '%SRC%' -Recurse -Filter '*.h' | Sort-Object LastWriteTime -Descending | Select-Object -First 1; foreach ($line in Get-Content '%SRCLIST%') { $src=$line.Trim([char]34); if (-not $src) { continue }; $o=Join-Path $obj ((Get-Item $src).BaseName + '.obj'); $ot=$null; if (Test-Path -LiteralPath $o) { $ot=(Get-Item -LiteralPath $o).LastWriteTime }; $newest=(Get-Item $src).LastWriteTime; if ($hdr -and $hdr.LastWriteTime -gt $newest) { $newest=$hdr.LastWriteTime }; if (-not $ot -or $newest -gt $ot) { Write-Output $src } }" > "%STALELIST%"
if errorlevel 1 (
    echo [error] staleness scan failed
    exit /b 1
)

set SRCCOUNT=0
for /f "usebackq delims=" %%A in ("%SRCLIST%") do set /a SRCCOUNT+=1
set STALECOUNT=0
for /f "usebackq delims=" %%A in ("%STALELIST%") do set /a STALECOUNT+=1

set CFLAGS=/nologo /W3 /TC /MP %MODEFLAGS% %VARIANTFLAGS% /Zi /c /D_CRT_SECURE_NO_WARNINGS /DWIN32 /I"%SRC%"

if %STALECOUNT% equ 0 (
    echo [skip] all %SRCCOUNT% zlib translation units up to date
) else (
    echo [compile] %STALECOUNT% of %SRCCOUNT% translation units
    cd /d "%OBJ%"
    cl %CFLAGS% /Fd"%OBJ%\zlib.pdb" @stale_sources.txt
    set CLERR=!errorlevel!
    cd /d "%ROOT%"
    if !CLERR! neq 0 (
        echo [error] zlib compile failed
        exit /b 1
    )
)

rem ---------------------------------------------------------------------------
rem bundle
rem ---------------------------------------------------------------------------
set OBJS=
for /r "%OBJ%" %%F in (*.obj) do set OBJS=!OBJS! "%%F"
if "!OBJS!"=="" (
    echo [error] no object files in %OBJ%
    exit /b 1
)

if exist "%LBDIR%\zlib.lib" del "%LBDIR%\zlib.lib" >nul

lib /nologo /OUT:"%OUTLIB%" !OBJS!
if errorlevel 1 (
    echo [error] !OUTLIB! bundling failed
    exit /b 1
)
echo [ok] %OUTLIB%

echo [done] static zlib built for MSVC x64
exit /b 0
