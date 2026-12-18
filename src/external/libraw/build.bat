@echo off
rem ---------------------------------------------------------------------------
rem build.bat - build static libraw-d.lib / libraw-r.lib for the MSVC x64 toolchain
rem
rem   Usage:  src\external\libraw\build.bat               -> lib\libraw-d.lib
rem           src\external\libraw\build.bat --release     -> lib\libraw-r.lib
rem           src\external\libraw\build.bat --clean       wipe the object directory
rem
rem LibRaw is C++ (C API in src\src\libraw_c_api.cpp). The whole upstream
rem library set is compiled: identify/metadata parsers, decoders, demosaic,
rem postprocessing, x3f, and the TIFF/file writers. RawSpeed and DNG-SDK glue
rem units compile to empty objects (their bodies are guarded by
rem LIBRAW_USE_RAW_SPEED / LIBRAW_USE_DNGSDK, which are not defined).
rem
rem Layout produced (per the project structure):
rem   src\external\libraw\include\   libraw.h, libraw_types.h, ...
rem   src\external\libraw\lib\       libraw-d.lib, libraw-r.lib (static, x64)
rem   build\external\libraw-d\       object files + libraw.pdb (debug variant)
rem   build\external\libraw-r\       object files + libraw.pdb (release variant)
rem
rem PhaseOne units (preprocessing_ph.cpp, postprocessing_ph.cpp, write_ph.cpp)
rem are not part of the upstream build and are not compiled.
rem OpenMP is not enabled: no /openmp, so LIBRAW_USE_OPENMP stays undefined.
rem LIBRAW_NO_WINSOCK2: winsock2.h is not included; the htonl/ntohl/htons/ntohs
rem byte-order helpers come from internal/defines.h as inline functions, so no
rem ws2_32.lib is referenced.
rem
rem Project patches: src\src\utils\raw_header_probe.cpp adds the C-callable
rem is_raw_image_header(head, head_len), which runs identify() over the head
rem bytes and reports whether LibRaw recognised a raw format it can decode.
rem
rem Linking libraw-d.lib / libraw-r.lib needs: kernel32.lib (plus the C++ CRT).
rem ---------------------------------------------------------------------------

setlocal enabledelayedexpansion

rem Project root = three levels up from src\external\libraw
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

set SRC=%ROOT%\src\external\libraw\src
set LIBHDR=%SRC%\libraw
set INTERNAL=%SRC%\internal
set DEC=%SRC%\src\decoders
set DECM=%SRC%\src\decompressors
set DEMO=%SRC%\src\demosaic
set INTEG=%SRC%\src\integration
set META=%SRC%\src\metadata
set POST=%SRC%\src\postprocessing
set PRE=%SRC%\src\preprocessing
set TABLES=%SRC%\src\tables
set UTILS=%SRC%\src\utils
set WRITE=%SRC%\src\write
set X3F=%SRC%\src\x3f
set INC=%ROOT%\src\external\libraw\include
set LBDIR=%ROOT%\src\external\libraw\lib
set OBJ=%ROOT%\build\external\libraw-%VAR%
set OUTLIB=%LBDIR%\libraw-%VAR%.lib

if not exist "%INC%" mkdir "%INC%"
if not exist "%LBDIR%" mkdir "%LBDIR%"
if not exist "%OBJ%" mkdir "%OBJ%"

if "%1"=="--clean" (
    echo [clean] removing %OBJ%
    rd /s /q "%OBJ%"
    if not exist "%OBJ%" mkdir "%OBJ%"
)

call "%ROOT%\src\external\flagstamp.bat" "%OBJ%" "%MODEFLAGS% %VARIANTFLAGS%"

rem Public headers for the C/C++ side. They sit flat in include\; their
rem cross-includes are relative ("libraw_types.h", "libraw_const.h", ...).
rem internal\* is library-private and is reached through /I%SRC%.
copy /y "%LIBHDR%\libraw.h"             "%INC%\libraw.h"             >nul
copy /y "%LIBHDR%\libraw_types.h"       "%INC%\libraw_types.h"       >nul
copy /y "%LIBHDR%\libraw_const.h"       "%INC%\libraw_const.h"       >nul
copy /y "%LIBHDR%\libraw_internal.h"    "%INC%\libraw_internal.h"    >nul
copy /y "%LIBHDR%\libraw_alloc.h"       "%INC%\libraw_alloc.h"       >nul
copy /y "%LIBHDR%\libraw_datastream.h"  "%INC%\libraw_datastream.h"  >nul
copy /y "%LIBHDR%\libraw_version.h"     "%INC%\libraw_version.h"     >nul

call "%ROOT%\vcvars.bat"
if errorlevel 1 (
    echo [error] vcvars64.bat failed
    exit /b 1
)

rem ---------------------------------------------------------------------------
rem Sources: the upstream LibRaw translation units.
rem A response file feeds them all to cl in one parallel (/MP) pass.
rem ---------------------------------------------------------------------------
set SRCLIST=%OBJ%\sources.txt
(
    echo "%SRC%\src\libraw_c_api.cpp"
    echo "%SRC%\src\libraw_datastream.cpp"
    echo "%DEC%\canon_600.cpp"
    echo "%DEC%\crx.cpp"
    echo "%DEC%\pana8.cpp"
    echo "%DEC%\decoders_dcraw.cpp"
    echo "%DEC%\sonycc.cpp"
    echo "%DECM%\losslessjpeg.cpp"
    echo "%DEC%\decoders_libraw_dcrdefs.cpp"
    echo "%DEC%\olympus14.cpp"
    echo "%DEC%\decoders_libraw.cpp"
    echo "%DEC%\dng.cpp"
    echo "%DEC%\fp_dng.cpp"
    echo "%DEC%\fuji_compressed.cpp"
    echo "%DEC%\generic.cpp"
    echo "%DEC%\kodak_decoders.cpp"
    echo "%DEC%\load_mfbacks.cpp"
    echo "%DEC%\smal.cpp"
    echo "%DEC%\unpack_thumb.cpp"
    echo "%DEC%\unpack.cpp"
    echo "%DEMO%\aahd_demosaic.cpp"
    echo "%DEMO%\ahd_demosaic.cpp"
    echo "%DEMO%\dcb_demosaic.cpp"
    echo "%DEMO%\dht_demosaic.cpp"
    echo "%DEMO%\misc_demosaic.cpp"
    echo "%DEMO%\xtrans_demosaic.cpp"
    echo "%INTEG%\dngsdk_glue.cpp"
    echo "%INTEG%\rawspeed_glue.cpp"
    echo "%META%\adobepano.cpp"
    echo "%META%\canon.cpp"
    echo "%META%\ciff.cpp"
    echo "%META%\cr3_parser.cpp"
    echo "%META%\epson.cpp"
    echo "%META%\exif_gps.cpp"
    echo "%META%\fuji.cpp"
    echo "%META%\identify_tools.cpp"
    echo "%META%\identify.cpp"
    echo "%META%\kodak.cpp"
    echo "%META%\leica.cpp"
    echo "%META%\makernotes.cpp"
    echo "%META%\mediumformat.cpp"
    echo "%META%\minolta.cpp"
    echo "%META%\misc_parsers.cpp"
    echo "%META%\nikon.cpp"
    echo "%META%\normalize_model.cpp"
    echo "%META%\olympus.cpp"
    echo "%META%\hasselblad_model.cpp"
    echo "%META%\p1.cpp"
    echo "%META%\pentax.cpp"
    echo "%META%\samsung.cpp"
    echo "%META%\sony.cpp"
    echo "%META%\tiff.cpp"
    echo "%POST%\aspect_ratio.cpp"
    echo "%POST%\dcraw_process.cpp"
    echo "%POST%\mem_image.cpp"
    echo "%POST%\postprocessing_aux.cpp"
    echo "%POST%\postprocessing_utils_dcrdefs.cpp"
    echo "%POST%\postprocessing_utils.cpp"
    echo "%PRE%\ext_preprocess.cpp"
    echo "%PRE%\raw2image.cpp"
    echo "%PRE%\subtract_black.cpp"
    echo "%TABLES%\cameralist.cpp"
    echo "%TABLES%\colorconst.cpp"
    echo "%TABLES%\colordata.cpp"
    echo "%TABLES%\wblists.cpp"
    echo "%UTILS%\curves.cpp"
    echo "%UTILS%\decoder_info.cpp"
    echo "%UTILS%\init_close_utils.cpp"
    echo "%UTILS%\open.cpp"
    echo "%UTILS%\phaseone_processing.cpp"
    echo "%UTILS%\read_utils.cpp"
    echo "%UTILS%\thumb_utils.cpp"
    echo "%UTILS%\utils_dcraw.cpp"
    echo "%UTILS%\utils_libraw.cpp"
    echo "%UTILS%\raw_header_probe.cpp"
    echo "%WRITE%\apply_profile.cpp"
    echo "%WRITE%\file_write.cpp"
    echo "%WRITE%\tiff_writer.cpp"
    echo "%X3F%\x3f_parse_process.cpp"
    echo "%X3F%\x3f_utils_patched.cpp"
) > "%SRCLIST%"

rem Keep only the units whose .obj is missing or older than its source or the
rem newest header anywhere in the library.
set STALELIST=%OBJ%\stale_sources.txt
powershell -NoProfile -Command "$obj='%OBJ%'; $hdr=Get-ChildItem -Path @('%LIBHDR%','%INTERNAL%','%DEC','%DECM','%DEMO','%INTEG','%META','%POST','%PRE','%TABLES','%UTILS','%WRITE','%X3F%') -Recurse -Filter '*.h' | Sort-Object LastWriteTime -Descending | Select-Object -First 1; foreach ($line in Get-Content '%SRCLIST%') { $src=$line.Trim([char]34); if (-not $src) { continue }; $o=Join-Path $obj ((Get-Item $src).BaseName + '.obj'); $ot=$null; if (Test-Path -LiteralPath $o) { $ot=(Get-Item -LiteralPath $o).LastWriteTime }; $newest=(Get-Item $src).LastWriteTime; if ($hdr -and $hdr.LastWriteTime -gt $newest) { $newest=$hdr.LastWriteTime }; if (-not $ot -or $newest -gt $ot) { Write-Output $src } }" > "%STALELIST%"
if errorlevel 1 (
    echo [error] staleness scan failed
    exit /b 1
)

set SRCCOUNT=0
for /f "usebackq delims=" %%A in ("%SRCLIST%") do set /a SRCCOUNT+=1
set STALECOUNT=0
for /f "usebackq delims=" %%A in ("%STALELIST%") do set /a STALECOUNT+=1

rem LIBRAW_NODLL: plain static build (no dllexport/dllimport).
rem LIBRAW_NO_WINSOCK2: no winsock2.h; the byte-order helpers are inline
rem functions in internal/defines.h, so ws2_32.lib is never referenced.
rem LIBRAW_WIN32_CALLS is set by libraw.h for MSVC; /I%SRC% makes the
rem library-private "internal/..." include resolve.
set CFLAGS=/nologo /W3 /TP /MP %MODEFLAGS% %VARIANTFLAGS% /Zi /c /EHsc /D_CRT_SECURE_NO_WARNINGS /DWIN32 /DLIBRAW_NODLL /DLIBRAW_NO_WINSOCK2 /I"%SRC%"

if %STALECOUNT% equ 0 (
    echo [skip] all %SRCCOUNT% libraw translation units up to date
) else (
    echo [compile] %STALECOUNT% of %SRCCOUNT% translation units
    cd /d "%OBJ%"
    cl %CFLAGS% /Fd"%OBJ%\libraw.pdb" @stale_sources.txt
    set CLERR=!errorlevel!
    cd /d "%ROOT%"
    if !CLERR! neq 0 (
        echo [error] libraw compile failed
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

if exist "%LBDIR%\libraw.lib" del "%LBDIR%\libraw.lib" >nul
lib /nologo /OUT:"%OUTLIB%" !OBJS!
if errorlevel 1 (
    echo [error] !OUTLIB! bundling failed
    exit /b 1
)
echo [ok] %OUTLIB%

echo [done] static libraw built for MSVC x64
exit /b 0
