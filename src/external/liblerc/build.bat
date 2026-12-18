@echo off
rem ---------------------------------------------------------------------------
rem build.bat - build static liblerc-d.lib / liblerc-r.lib for the MSVC x64 toolchain
rem
rem   Usage:  src\external\liblerc\build.bat              -> lib\liblerc-d.lib
rem           src\external\liblerc\build.bat --release    -> lib\liblerc-r.lib
rem           src\external\liblerc\build.bat --clean      wipe the object directory
rem
rem Lerc is C++. The viewer needs it only through libtiff's LERC unit
rem (tif_lerc.c): reading a page calls lerc_getBlobInfo() (version, data type,
rem depth, columns, rows, bands, valid pixel count, blob size, mask count) and
rem lerc_decode() (the pixels plus the validity masks); the self-test fixtures write
rem their LERC pages through lerc_encodeForVersion(). The codec behind them is the Lerc2 decoder: Lerc.cpp
rem dispatches to Lerc2.cpp, which needs the bit writer, the valid-pixel mask,
rem the Huffman and RLE entropy coders and the float/double helpers of the
rem fpl_* units.
rem
rem The Lerc 1.0 header reader (Lerc1Decode\CntZImage.cpp, BitStuffer.cpp) is
rem part of the link too: Defines.h defines HAVE_LERC1_DECODE unconditionally,
rem so Lerc.cpp refers to CntZImage in the header probe that runs when a blob
rem is not a Lerc2 one.
rem
rem Left out: the test harness (src\LercTest\main.cpp), the DLL version resource
rem (build\windows\MS_VS2026\Lerc\Lerc.rc, meaningful only for a shared
rem library), and the C#, Python and JavaScript bindings under OtherLanguages.
rem
rem Layout produced (per the project structure):
rem   src\external\liblerc\include\   Lerc_c_api.h, Lerc_types.h
rem   src\external\liblerc\lib\       liblerc-d.lib, liblerc-r.lib (static, x64)
rem   build\external\liblerc-d\       object files + liblerc.pdb (debug variant)
rem   build\external\liblerc-r\       object files + liblerc.pdb (release variant)
rem
rem Lerc_c_api.h decorates its prototypes with __declspec(dllimport) unless
rem LERC_STATIC is defined. LERC_STATIC is passed here and in the libtiff build,
rem so the declarations stay plain for the static link.
rem
rem Linking liblerc-d.lib / liblerc-r.lib needs: the CRT only.
rem ---------------------------------------------------------------------------

setlocal enabledelayedexpansion

rem Project root = three levels up from src\external\liblerc
set ROOT=%~dp0..\..\..
for %%i in ("%ROOT%") do set ROOT=%%~fi

rem Variant: the default is the debug one (matches out\media-viewer-d.exe),
rem --release builds the one the optimized app links against.
set VAR=d
set MODEFLAGS=/Od /MTd
set VARIANTFLAGS=
for %%A in (%*) do (
    if "%%A"=="--release" (
        set VAR=r
        set MODEFLAGS=/O2 /Oi /Ob2 /Ot /Oy /GL /MT
        set VARIANTFLAGS=/DNDEBUG
    )
)

set SRC=%ROOT%\src\external\liblerc\src\src\LercLib
set INC=%ROOT%\src\external\liblerc\include
set LBDIR=%ROOT%\src\external\liblerc\lib
set OBJ=%ROOT%\build\external\liblerc-%VAR%
set OUTLIB=%LBDIR%\liblerc-%VAR%.lib

if not exist "%INC%" mkdir "%INC%"
if not exist "%LBDIR%" mkdir "%LBDIR%"
if not exist "%OBJ%" mkdir "%OBJ%"

if "%1"=="--clean" (
    echo [clean] removing %OBJ%
    rd /s /q "%OBJ%"
    if not exist "%OBJ%" mkdir "%OBJ%"
)

call "%ROOT%\src\external\flagstamp.bat" "%OBJ%" "%MODEFLAGS% %VARIANTFLAGS%"

rem ---------------------------------------------------------------------------
rem Public headers: the C API the libtiff unit includes. The internal headers
rem (Lerc.h, Lerc2.h, ...) stay in the source tree and are reached through the
rem /I on that directory.
rem ---------------------------------------------------------------------------
powershell -NoProfile -Command "foreach ($src in '%SRC%\include\Lerc_c_api.h','%SRC%\include\Lerc_types.h') { $dst = Join-Path '%INC%' (Get-Item $src).Name; if (-not (Test-Path -LiteralPath $dst) -or (Get-Content -Raw $src) -ne (Get-Content -Raw $dst)) { Copy-Item -LiteralPath $src -Destination $dst -Force } }"
if errorlevel 1 (
    echo [error] header copy failed
    exit /b 1
)

call "%ROOT%\vcvars.bat"
if errorlevel 1 (
    echo [error] vcvars64.bat failed
    exit /b 1
)

rem ---------------------------------------------------------------------------
rem Sources: the Lerc2 decoder and the C API on top of it.
rem A response file feeds them all to cl in one parallel (/MP) pass.
rem ---------------------------------------------------------------------------
set SRCLIST=%OBJ%\sources.txt
(
    echo "%SRC%\BitMask.cpp"
    echo "%SRC%\BitStuffer2.cpp"
    echo "%SRC%\fpl_Compression.cpp"
    echo "%SRC%\fpl_EsriHuffman.cpp"
    echo "%SRC%\fpl_Lerc2Ext.cpp"
    echo "%SRC%\fpl_Predictor.cpp"
    echo "%SRC%\fpl_UnitTypes.cpp"
    echo "%SRC%\Huffman.cpp"
    echo "%SRC%\Lerc.cpp"
    echo "%SRC%\Lerc2.cpp"
    echo "%SRC%\Lerc_c_api_impl.cpp"
    echo "%SRC%\RLE.cpp"
    echo "%SRC%\Lerc1Decode\BitStuffer.cpp"
    echo "%SRC%\Lerc1Decode\CntZImage.cpp"
) > "%SRCLIST%"

rem Keep only the units whose .obj is missing or older than its source or the
rem newest header anywhere in the library.
set STALELIST=%OBJ%\stale_sources.txt
powershell -NoProfile -Command "$obj='%OBJ%'; $hdr=Get-ChildItem -Path '%SRC%','%INC%' -Recurse -Include '*.h','*.hpp' | Sort-Object LastWriteTime -Descending | Select-Object -First 1; foreach ($line in Get-Content '%SRCLIST%') { $src=$line.Trim([char]34); if (-not $src) { continue }; $o=Join-Path $obj ((Get-Item $src).BaseName + '.obj'); $ot=$null; if (Test-Path -LiteralPath $o) { $ot=(Get-Item -LiteralPath $o).LastWriteTime }; $newest=(Get-Item $src).LastWriteTime; if ($hdr -and $hdr.LastWriteTime -gt $newest) { $newest=$hdr.LastWriteTime }; if (-not $ot -or $newest -gt $ot) { Write-Output $src } }" > "%STALELIST%"
if errorlevel 1 (
    echo [error] staleness scan failed
    exit /b 1
)

set SRCCOUNT=0
for /f "usebackq delims=" %%A in ("%SRCLIST%") do set /a SRCCOUNT+=1
set STALECOUNT=0
for /f "usebackq delims=" %%A in ("%STALELIST%") do set /a STALECOUNT+=1

rem LERC_STATIC keeps Lerc_c_api.h's prototypes plain: liblerc.lib is linked
rem statically.
set CFLAGS=/nologo /W3 /TP /std:c++17 /MP %MODEFLAGS% %VARIANTFLAGS% /Zi /c /EHsc /D_CRT_SECURE_NO_WARNINGS /DWIN32 /DLERC_STATIC /I"%INC%" /I"%SRC%"

if %STALECOUNT% equ 0 (
    echo [skip] all %SRCCOUNT% liblerc translation units up to date
) else (
    echo [compile] %STALECOUNT% of %SRCCOUNT% translation units
    cd /d "%OBJ%"
    cl %CFLAGS% /Fd"%OBJ%\liblerc.pdb" @stale_sources.txt
    set CLERR=!errorlevel!
    cd /d "%ROOT%"
    if !CLERR! neq 0 (
        echo [error] liblerc compile failed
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

if exist "%LBDIR%\liblerc.lib" del "%LBDIR%\liblerc.lib" >nul
lib /nologo /OUT:"%OUTLIB%" !OBJS!
if errorlevel 1 (
    echo [error] !OUTLIB! bundling failed
    exit /b 1
)
echo [ok] %OUTLIB%

echo [done] static liblerc built for MSVC x64
exit /b 0
