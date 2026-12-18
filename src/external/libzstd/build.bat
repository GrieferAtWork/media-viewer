@echo off
rem ---------------------------------------------------------------------------
rem build.bat - build static libzstd-d.lib / libzstd-r.lib (Zstandard) for the MSVC x64 toolchain
rem
rem   Usage:  src\external\libzstd\build.bat              -> lib\libzstd-d.lib
rem           src\external\libzstd\build.bat --release    -> lib\libzstd-r.lib
rem           src\external\libzstd\build.bat --clean      wipe the object directory
rem
rem libzstd is C. The viewer needs it only through libtiff's Zstd unit
rem (tif_zstd.c), which encodes and decodes a TIFF page as one Zstd frame
rem through the stream API: ZSTD_createDStream, ZSTD_initDStream,
rem ZSTD_decompressStream, ZSTD_createCStream, ZSTD_initCStream,
rem ZSTD_compressStream, ZSTD_endStream, ZSTD_free*Stream, ZSTD_isError,
rem ZSTD_getErrorName and ZSTD_maxCLevel. So the library is the frame reader
rem and writer (header, blocks, checksum) built on the FSE/Huffman entropy
rem coders and the LZ match finders (fast, double-fast, lazy, LDM, opt),
rem including the dictionary/CDict/DDict hooks those contexts use internally.
rem
rem Left out: the dictionary builder (zdict.c, cover.c, fastcover.c,
rem divsufsort.c) - no frame here is built from a dictionary; the deprecated zbuff
rem API; the multi-threaded compressor and its thread pool (zstdmt_compress.c,
rem pool.c, threading.c), since ZSTD_MULTITHREAD is not defined and libtiff
rem feeds one block at a time; debug.c, which only compiles with DEBUGLEVEL
rem greater than 0; and huf_decompress_amd64.S, the GCC/Clang assembly loop -
rem MSVC uses the C path (ZSTD_ASM_SUPPORTED is 0 there).
rem
rem Layout produced (per the project structure):
rem   src\external\libzstd\include\   zstd.h, zstd_errors.h
rem   src\external\libzstd\lib\       libzstd-d.lib, libzstd-r.lib (static, x64)
rem   build\external\libzstd-d\       object files + libzstd.pdb (debug variant)
rem   build\external\libzstd-r\       object files + libzstd.pdb (release variant)
rem
rem Internal headers (zstd_internal.h, fse.h, huf.h, ...) stay in the source
rem tree and are reached through the /I on that directory.
rem
rem Linking libzstd-d.lib / libzstd-r.lib needs: the CRT only. ZSTD_DLL_IMPORT is not defined,
rem so zstd.h declares the API as plain functions - no dllimport.
rem ---------------------------------------------------------------------------

setlocal enabledelayedexpansion

rem Project root = three levels up from src\external\libzstd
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

set SRC=%ROOT%\src\external\libzstd\src\lib
set INC=%ROOT%\src\external\libzstd\include
set LBDIR=%ROOT%\src\external\libzstd\lib
set OBJ=%ROOT%\build\external\libzstd-%VAR%
set OUTLIB=%LBDIR%\libzstd-%VAR%.lib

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
rem Public headers: zstd.h and the zstd_errors.h it includes, copied flat so
rem that #include <zstd.h> works with a single /I on include\.
rem ---------------------------------------------------------------------------
powershell -NoProfile -Command "foreach ($src in '%SRC%\zstd.h','%SRC%\zstd_errors.h') { $dst = Join-Path '%INC%' (Get-Item $src).Name; if (-not (Test-Path -LiteralPath $dst) -or (Get-Content -Raw $src) -ne (Get-Content -Raw $dst)) { Copy-Item -LiteralPath $src -Destination $dst -Force } }"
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
rem Sources: frame compress + decompress, entropy coders, match finders, and
rem the pre-1.0 frame decoders.
rem A response file feeds them all to cl in one parallel (/MP) pass.
rem ---------------------------------------------------------------------------
set SRCLIST=%OBJ%\sources.txt
(
    echo "%SRC%\common\entropy_common.c"
    echo "%SRC%\common\error_private.c"
    echo "%SRC%\common\fse_decompress.c"
    echo "%SRC%\common\xxhash.c"
    echo "%SRC%\common\zstd_common.c"
    echo "%SRC%\compress\fse_compress.c"
    echo "%SRC%\compress\hist.c"
    echo "%SRC%\compress\huf_compress.c"
    echo "%SRC%\compress\zstd_compress.c"
    echo "%SRC%\compress\zstd_compress_literals.c"
    echo "%SRC%\compress\zstd_compress_sequences.c"
    echo "%SRC%\compress\zstd_compress_superblock.c"
    echo "%SRC%\compress\zstd_double_fast.c"
    echo "%SRC%\compress\zstd_fast.c"
    echo "%SRC%\compress\zstd_lazy.c"
    echo "%SRC%\compress\zstd_ldm.c"
    echo "%SRC%\compress\zstd_opt.c"
    echo "%SRC%\compress\zstd_preSplit.c"
    echo "%SRC%\decompress\huf_decompress.c"
    echo "%SRC%\decompress\zstd_ddict.c"
    echo "%SRC%\decompress\zstd_decompress.c"
    echo "%SRC%\decompress\zstd_decompress_block.c"
    echo "%SRC%\legacy\zstd_v01.c"
    echo "%SRC%\legacy\zstd_v02.c"
    echo "%SRC%\legacy\zstd_v03.c"
    echo "%SRC%\legacy\zstd_v04.c"
    echo "%SRC%\legacy\zstd_v05.c"
    echo "%SRC%\legacy\zstd_v06.c"
    echo "%SRC%\legacy\zstd_v07.c"
) > "%SRCLIST%"

rem Keep only the units whose .obj is missing or older than its source, the
rem newest header anywhere in the library, or this build.bat (its flags change).
set STALELIST=%OBJ%\stale_sources.txt
powershell -NoProfile -Command "$obj='%OBJ%'; $hdr=@(Get-ChildItem -Path '%SRC%' -Recurse -Filter '*.h'; Get-Item '%~dp0build.bat') | Sort-Object LastWriteTime -Descending | Select-Object -First 1; foreach ($line in Get-Content '%SRCLIST%') { $src=$line.Trim([char]34); if (-not $src) { continue }; $o=Join-Path $obj ((Get-Item $src).BaseName + '.obj'); $ot=$null; if (Test-Path -LiteralPath $o) { $ot=(Get-Item -LiteralPath $o).LastWriteTime }; $newest=(Get-Item $src).LastWriteTime; if ($hdr -and $hdr.LastWriteTime -gt $newest) { $newest=$hdr.LastWriteTime }; if (-not $ot -or $newest -gt $ot) { Write-Output $src } }" > "%STALELIST%"
if errorlevel 1 (
    echo [error] staleness scan failed
    exit /b 1
)

set SRCCOUNT=0
for /f "usebackq delims=" %%A in ("%SRCLIST%") do set /a SRCCOUNT+=1
set STALECOUNT=0
for /f "usebackq delims=" %%A in ("%STALELIST%") do set /a STALECOUNT+=1

rem XXH_NAMESPACE prefixes the hash functions with ZSTD_, as upstream does, so
rem they cannot collide with another xxhash in the executable. ZSTD_LEGACY_SUPPORT=1
rem means "support legacy frames from v0.1 upwards", so libtiff's Zstd unit can
rem decode pre-1.0 frames.
set CFLAGS=/nologo /W3 /TC /MP %MODEFLAGS% %VARIANTFLAGS% /Zi /c /D_CRT_SECURE_NO_WARNINGS /DWIN32 /DXXH_NAMESPACE=ZSTD_ /DZSTD_LEGACY_SUPPORT=1 /I"%SRC%"

if %STALECOUNT% equ 0 (
    echo [skip] all %SRCCOUNT% libzstd translation units up to date
) else (
    echo [compile] %STALECOUNT% of %SRCCOUNT% translation units
    cd /d "%OBJ%"
    cl %CFLAGS% /Fd"%OBJ%\libzstd.pdb" @stale_sources.txt
    set CLERR=!errorlevel!
    cd /d "%ROOT%"
    if !CLERR! neq 0 (
        echo [error] libzstd compile failed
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

if exist "%LBDIR%\libzstd.lib" del "%LBDIR%\libzstd.lib" >nul
lib /nologo /OUT:"%OUTLIB%" !OBJS!
if errorlevel 1 (
    echo [error] !OUTLIB! bundling failed
    exit /b 1
)
echo [ok] %OUTLIB%

echo [done] static libzstd built for MSVC x64
exit /b 0
