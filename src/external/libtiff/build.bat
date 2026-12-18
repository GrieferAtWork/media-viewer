@echo off
rem ---------------------------------------------------------------------------
rem build.bat - build static libtiff-d.lib / libtiff-r.lib for the MSVC x64 toolchain
rem
rem   Usage:  src\external\libtiff\build.bat              -> lib\libtiff-d.lib
rem           src\external\libtiff\build.bat --release    -> lib\libtiff-r.lib
rem           src\external\libtiff\build.bat --clean      wipe the object directory
rem
rem libtiff is C. The viewer only reads TIFF, so the library holds the reader
rem (tif_read/tif_dir/tif_tile/tif_strip/tif_getimage) plus the compression
rem units whose libraries the viewer already ships: CCITT Group 3/4 (tif_fax3),
rem LZW, PackBits, ThunderScan, NeXT 2-bit RLE, LogLuv, JPEG + old JPEG
rem (libjpeg-turbo), Zip, PixarLog (zlib), WebP (libwebp, decoder only), JBIG
rem (tif_jbig.c through libjbig, the same library src\app\decoder\dec_jbig.c
rem uses), LZMA (tif_lzma.c through liblzma, the .xz codec built by
rem src\external\liblzma\build.bat) and Zstd (tif_zstd.c through libzstd, built
rem by src\external\libzstd\build.bat).
rem LERC (tif_lerc.c) runs on the Lerc codec built by
rem src\external\liblerc\build.bat. Not built at all: the C++ stream API
rem (tif_stream.cxx) and the Unix file IO (tif_unix.c); Windows uses
rem tif_win32.c.
rem
rem tif_webp.c also calls the libwebp encoder. libwebp-<d|r>.lib is decode-only, so
rem tif_webp_stub.c defines the encoder entry points as failing stubs: writing
rem a WebP-compressed TIFF reports an error instead of linking against the
rem encoder.
rem
rem tif_jpeg_12.c re-includes tif_jpeg.c for the 12-bit sample path; libjpeg-
rem turbo 3.0+ handles both depths in one library, so no second libjpeg is
rem needed.
rem
rem Layout produced (per the project structure):
rem   src\external\libtiff\include\   tiff.h, tiffio.h, tiffvers.h,
rem                                   tiffconf.h, tif_config.h
rem   src\external\libtiff\lib\       libtiff-d.lib, libtiff-r.lib (static, x64)
rem   build\external\libtiff-d\       object files + libtiff.pdb (debug variant)
rem   build\external\libtiff-r\       object files + libtiff.pdb (release variant)
rem
rem libtiff ships tif_config.h.in/tiffconf.h.in as templates that CMake fills
rem in. The two files written here are the MSVC x64 equivalents: little-endian,
rem 64-bit size_t, Win32 file IO.
rem
rem Linking libtiff-d.lib / libtiff-r.lib needs: kernel32.lib, libjpeg.lib, zlib.lib,
rem libjbig.lib, liblzma.lib, libzstd.lib and liblerc.lib of the same variant (all already
rem linked for the JPEG, PNG, JBIG, LZMA, Zstd and LERC decoders), plus the CRT.
rem ---------------------------------------------------------------------------

setlocal enabledelayedexpansion

rem Project root = three levels up from src\external\libtiff
set ROOT=%~dp0..\..\..
for %%i in ("%ROOT%") do set ROOT=%%~fi

rem Variant: the default is the debug one (matches out\media-viewer-d.exe),
rem --release builds the one the optimized app links against. MODEARG forwards
rem the choice to the dependency scripts.
set VAR=d
set MODEFLAGS=/Od /MTd
set VARIANTFLAGS=
set MODEARG=
for %%A in (%*) do (
    if "%%A"=="--release" (
        set VAR=r
        set MODEFLAGS=/O2 /Oi /Ob2 /Ot /Oy /GL /MT
        set VARIANTFLAGS=/DNDEBUG
        set MODEARG=--release
    )
)

set SRC=%ROOT%\src\external\libtiff\src\libtiff
set INC=%ROOT%\src\external\libtiff\include
set JINC=%ROOT%\src\external\libjpeg-turbo\include
rem Zip/PixarLog compression runs on zlib, whose public headers sit flat in
rem src\external\zlib\include.
set ZLIBLIB=%ROOT%\src\external\zlib\lib\zlib-%VAR%.lib
set ZINC=%ROOT%\src\external\zlib\include
rem libwebp headers are reached as "webp/decode.h": the decoder entry points
rem live under src\external\libwebp\src\src\webp in the libwebp source tree.
set WINC=%ROOT%\src\external\libwebp\src\src
rem tif_jbig.c calls the JBIG-KIT codec, whose public header sits flat in
rem src\external\libjbig\include.
set JBIGINC=%ROOT%\src\external\libjbig\include
rem tif_lzma.c calls the .xz codec; its public headers sit flat in
rem src\external\liblzma\include (lzma.h plus the lzma\ headers it includes).
set LZMAINC=%ROOT%\src\external\liblzma\include
rem tif_zstd.c calls the Zstandard codec; its public header sits flat in
rem src\external\libzstd\include (zstd.h plus the zstd_errors.h it includes).
set ZSTDINC=%ROOT%\src\external\libzstd\include
rem tif_lerc.c calls the Lerc codec; its public header sits flat in
rem src\external\liblerc\include (Lerc_c_api.h).
set LERCINC=%ROOT%\src\external\liblerc\include
set LBDIR=%ROOT%\src\external\libtiff\lib
set OBJ=%ROOT%\build\external\libtiff-%VAR%
set OUTLIB=%LBDIR%\libtiff-%VAR%.lib
set DIR=%ROOT%\src\external\libtiff

if not exist "%INC%" mkdir "%INC%"
if not exist "%LBDIR%" mkdir "%LBDIR%"
if not exist "%OBJ%" mkdir "%OBJ%"

rem zlib is built by its own script when it is not there: the Zip and PixarLog
rem units compile against its headers.
if not exist "%ZLIBLIB%" (
    call "%ROOT%\src\external\zlib\build.bat" %MODEARG%
    if errorlevel 1 (
        echo [error] zlib build failed
        exit /b 1
    )
)
if not exist "%ZINC%\zlib.h" (
    echo [error] %ZINC%\zlib.h is missing: run src\external\zlib\build.bat
    exit /b 1
)

if "%1"=="--clean" (
    echo [clean] removing %OBJ%
    rd /s /q "%OBJ%"
    if not exist "%OBJ%" mkdir "%OBJ%"
)

call "%ROOT%\src\external\flagstamp.bat" "%OBJ%" "%MODEFLAGS% %VARIANTFLAGS%"

rem ---------------------------------------------------------------------------
rem Public headers: tiff.h/tiffio.h/tiffvers.h sit flat in include\; internal
rem headers (tiffiop.h, tif_dir.h, ...) stay in the source tree and are reached
rem through the /I on that directory.
rem ---------------------------------------------------------------------------
rem tiffio.hxx and the *.in templates belong to units that are not built.
for %%F in (tiffio.hxx tiffconf.h.in tiffconf.h.cmake.in tif_config.h.in tif_config.h.cmake.in) do (
    if exist "%INC%\%%F" del "%INC%\%%F" >nul
)

(
    echo /* Configuration for the libtiff build: MSVC x64, little-endian. */
    echo #ifndef _TIFFCONF_
    echo #define _TIFFCONF_
    echo.
    echo #include ^<stddef.h^>
    echo #include ^<stdint.h^>
    echo #include ^<inttypes.h^>
    echo.
    echo #define TIFF_INT8_T    int8_t
    echo #define TIFF_UINT8_T   uint8_t
    echo #define TIFF_INT16_T   int16_t
    echo #define TIFF_UINT16_T  uint16_t
    echo #define TIFF_INT32_T   int32_t
    echo #define TIFF_UINT32_T  uint32_t
    echo #define TIFF_INT64_T   int64_t
    echo #define TIFF_UINT64_T  uint64_t
    echo #define TIFF_SSIZE_T   int64_t
    echo.
    echo #define HAVE_IEEEFP 1
    echo #define HOST_FILLORDER FILLORDER_LSB2MSB
    echo #define HOST_BIGENDIAN 0
    echo.
    echo /* Compression units compiled into the libtiff libs */
    echo #define CCITT_SUPPORT 1
    echo #define JBIG_SUPPORT 1
    echo #define JPEG_SUPPORT 1
    echo #define LERC_SUPPORT 1
    echo #define LOGLUV_SUPPORT 1
    echo #define LZMA_SUPPORT 1
    echo #define LZW_SUPPORT 1
    echo #define NEXT_SUPPORT 1
    echo #define OJPEG_SUPPORT 1
    echo #define PACKBITS_SUPPORT 1
    echo #define PIXARLOG_SUPPORT 1
    echo #define THUNDER_SUPPORT 1
    echo #define WEBP_SUPPORT 1
    echo #define ZIP_SUPPORT 1
    echo #define ZSTD_SUPPORT 1
    echo.
    echo #define STRIPCHOP_DEFAULT TIFF_STRIPCHOP
    echo #define SUBIFD_SUPPORT 1
    echo #define DEFAULT_EXTRASAMPLE_AS_ALPHA 1
    echo #define CHECK_JPEG_YCBCR_SUBSAMPLING 1
    echo.
    echo /* Obsolete macros libtiff expects to be always defined. */
    echo #define COLORIMETRY_SUPPORT
    echo #define YCBCR_SUPPORT
    echo #define CMYK_SUPPORT
    echo #define ICC_SUPPORT
    echo #define PHOTOSHOP_SUPPORT
    echo #define IPTC_SUPPORT
    echo.
    echo #endif /* _TIFFCONF_ */
) > "%OBJ%\tiffconf.h"

(
    echo /* Build configuration for the libtiff build: MSVC x64, Win32 file IO. */
    echo #include "tiffconf.h"
    echo.
    echo #define HAVE_ASSERT_H 1
    echo #define HAVE_FCNTL_H 1
    echo #define HAVE_IO_H 1
    echo #define HAVE_SNPRINTF 1
    echo #define HAVE_SYS_TYPES_H 1
    echo.
    echo #define SIZEOF_SIZE_T 8
    echo #define STRIP_SIZE_DEFAULT 8192
    echo #define TIFF_MAX_DIR_COUNT 1048576
    echo #define TIFF_SIZE_FORMAT "zu"
    echo #define TIFF_SSIZE_FORMAT PRId64
    echo #define WORDS_BIGENDIAN 0
    echo.
    echo /* libjpeg-turbo 3.0 and newer decode 8-bit and 12-bit JPEG in one */
    echo /* library, so the separate 12-bit unit tif_jpeg_12.c is not built. */
    echo #define HAVE_JPEGTURBO_DUAL_MODE_8_12 1
    echo.
    echo /* JBIG-KIT provides jbg_newlen, which re-reads the BIE length. */
    echo #define HAVE_JBG_NEWLEN 1
    echo.
    echo /* tif_win32.c is the file IO layer, so tiffio.h must expose HANDLE as */
    echo /* thandle_t in every translation unit, the library and the viewer. */
    echo #define USE_WIN32_FILEIO 1
) > "%OBJ%\tif_config.h"

rem The public headers and the two generated config headers land in include\
rem only when their content changes, so an unchanged run leaves the object
rem files fresh.
powershell -NoProfile -Command "foreach ($src in '%SRC%\tiff.h','%SRC%\tiffio.h','%SRC%\tiffvers.h','%OBJ%\tiffconf.h','%OBJ%\tif_config.h') { $dst = Join-Path '%INC%' (Get-Item $src).Name; if (-not (Test-Path -LiteralPath $dst) -or (Get-Content -Raw $src) -ne (Get-Content -Raw $dst)) { Copy-Item -LiteralPath $src -Destination $dst -Force } }"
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
rem Sources: reader + directory handling + the codecs whose libraries the viewer
rem already ships (libjpeg-turbo, zlib, libjbig, liblzma, libzstd).
rem A response file feeds them all to cl in one parallel (/MP) pass.
rem ---------------------------------------------------------------------------
set SRCLIST=%OBJ%\sources.txt
(
    echo "%SRC%\tif_aux.c"
    echo "%SRC%\tif_close.c"
    echo "%SRC%\tif_codec.c"
    echo "%SRC%\tif_color.c"
    echo "%SRC%\tif_compress.c"
    echo "%SRC%\tif_dir.c"
    echo "%SRC%\tif_dirinfo.c"
    echo "%SRC%\tif_dirread.c"
    echo "%SRC%\tif_dirwrite.c"
    echo "%SRC%\tif_dumpmode.c"
    echo "%SRC%\tif_error.c"
    echo "%SRC%\tif_extension.c"
    echo "%SRC%\tif_fax3.c"
    echo "%SRC%\tif_fax3sm.c"
    echo "%SRC%\tif_flush.c"
    echo "%SRC%\tif_getimage.c"
    echo "%SRC%\tif_hash_set.c"
    echo "%SRC%\tif_jbig.c"
    echo "%SRC%\tif_jpeg.c"
    echo "%SRC%\tif_jpeg_12.c"
    echo "%SRC%\tif_lerc.c"
    echo "%SRC%\tif_luv.c"
    echo "%SRC%\tif_lzma.c"
    echo "%SRC%\tif_lzw.c"
    echo "%SRC%\tif_next.c"
    echo "%SRC%\tif_ojpeg.c"
    echo "%SRC%\tif_open.c"
    echo "%SRC%\tif_packbits.c"
    echo "%SRC%\tif_pixarlog.c"
    echo "%SRC%\tif_predict.c"
    echo "%SRC%\tif_print.c"
    echo "%SRC%\tif_read.c"
    echo "%SRC%\tif_strip.c"
    echo "%SRC%\tif_swab.c"
    echo "%SRC%\tif_thunder.c"
    echo "%SRC%\tif_tile.c"
    echo "%SRC%\tif_version.c"
    echo "%SRC%\tif_webp.c"
    echo "%SRC%\tif_warning.c"
    echo "%SRC%\tif_win32.c"
    echo "%SRC%\tif_write.c"
    echo "%SRC%\tif_zip.c"
    echo "%SRC%\tif_zstd.c"
    echo "%DIR%\tif_webp_stub.c"
) > "%SRCLIST%"

rem Keep only the units whose .obj is missing or older than its source or the
rem newest header anywhere in the library.
set STALELIST=%OBJ%\stale_sources.txt
powershell -NoProfile -Command "$obj='%OBJ%'; $hdr=Get-ChildItem -Path '%SRC%','%INC%' -Recurse -Filter '*.h' | Sort-Object LastWriteTime -Descending | Select-Object -First 1; foreach ($line in Get-Content '%SRCLIST%') { $src=$line.Trim([char]34); if (-not $src) { continue }; $o=Join-Path $obj ((Get-Item $src).BaseName + '.obj'); $ot=$null; if (Test-Path -LiteralPath $o) { $ot=(Get-Item -LiteralPath $o).LastWriteTime }; $newest=(Get-Item $src).LastWriteTime; if ($hdr -and $hdr.LastWriteTime -gt $newest) { $newest=$hdr.LastWriteTime }; if (-not $ot -or $newest -gt $ot) { Write-Output $src } }" > "%STALELIST%"
if errorlevel 1 (
    echo [error] staleness scan failed
    exit /b 1
)

set SRCCOUNT=0
for /f "usebackq delims=" %%A in ("%SRCLIST%") do set /a SRCCOUNT+=1
set STALECOUNT=0
for /f "usebackq delims=" %%A in ("%STALELIST%") do set /a STALECOUNT+=1

rem _LIB keeps jbig.h's prototypes plain: libjbig.lib is linked statically.
rem LZMA_API_STATIC does the same for lzma.h: liblzma.lib is linked statically.
rem libzstd.lib is linked statically too, so ZSTD_DLL_IMPORT stays undefined and
rem zstd.h declares the API as ordinary functions. LERC_STATIC does the same for
rem Lerc_c_api.h: liblerc.lib is linked statically.
set CFLAGS=/nologo /W3 /TC /MP %MODEFLAGS% %VARIANTFLAGS% /Zi /c /D_CRT_SECURE_NO_WARNINGS /DWIN32 /D_LIB /DLZMA_API_STATIC /DLERC_STATIC /I"%INC%" /I"%SRC%" /I"%JINC%" /I"%ZINC%" /I"%WINC%" /I"%JBIGINC%" /I"%LZMAINC%" /I"%ZSTDINC%" /I"%LERCINC%"

if %STALECOUNT% equ 0 (
    echo [skip] all %SRCCOUNT% libtiff translation units up to date
) else (
    echo [compile] %STALECOUNT% of %SRCCOUNT% translation units
    cd /d "%OBJ%"
    cl %CFLAGS% /Fd"%OBJ%\libtiff.pdb" @stale_sources.txt
    set CLERR=!errorlevel!
    cd /d "%ROOT%"
    if !CLERR! neq 0 (
        echo [error] libtiff compile failed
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

if exist "%LBDIR%\libtiff.lib" del "%LBDIR%\libtiff.lib" >nul
lib /nologo /OUT:"%OUTLIB%" !OBJS!
if errorlevel 1 (
    echo [error] !OUTLIB! bundling failed
    exit /b 1
)
echo [ok] %OUTLIB%

echo [done] static libtiff built for MSVC x64
exit /b 0
