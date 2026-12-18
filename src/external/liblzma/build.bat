@echo off
rem ---------------------------------------------------------------------------
rem build.bat - build static liblzma-d.lib / liblzma-r.lib (XZ Utils) for the MSVC x64 toolchain
rem
rem   Usage:  src\external\liblzma\build.bat              -> lib\liblzma-d.lib
rem           src\external\liblzma\build.bat --release    -> lib\liblzma-r.lib
rem           src\external\liblzma\build.bat --clean      wipe the object directory
rem
rem liblzma is C. The viewer needs it only through libtiff's LZMA2 unit
rem (tif_lzma.c), which decodes and writes .xz streams made of delta + LZMA2
rem filters. So the library is the .xz container (stream flags, blocks, index),
rem the LZMA2 filter - which runs on the LZMA1/LZ range-coder core - the delta
rem filter, the CRC32 and CRC64 checks, and the presets.
rem
rem Left out: the .lzma "alone" format, the auto/format-detecting decoder, the
rem multithreaded encoder and decoder, the BCJ (x86, arm, arm64, ...) filters,
rem the lzip and microlzma decoders, the raw "easy"/"block" convenience API,
rem the index-based file seeking helper, the hardware info queries, the
rem tuklib helpers used by the xz tools, and the tools themselves (xz, xzdec,
rem lzmainfo). LZMA1 as a filter is not compiled either; the LZMA1 encoder and
rem decoder are needed to encode/decode an LZMA2 block.
rem
rem Layout produced (per the project structure):
rem   src\external\liblzma\include\   lzma.h, lzma\*.h
rem   src\external\liblzma\lib\       liblzma-d.lib, liblzma-r.lib (static, x64)
rem   build\external\liblzma-d\       object files + liblzma.pdb (debug variant)
rem   build\external\liblzma-r\       object files + liblzma.pdb (release variant)
rem
rem Linking liblzma-d.lib / liblzma-r.lib needs: the CRT only. Consumers that link it statically
rem must define LZMA_API_STATIC, otherwise lzma.h declares the API with
rem __declspec(dllimport).
rem ---------------------------------------------------------------------------

setlocal enabledelayedexpansion

rem Project root = three levels up from src\external\liblzma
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

set SRC=%ROOT%\src\external\liblzma\src\src\liblzma
set API=%SRC%\api
set CMN=%ROOT%\src\external\liblzma\src\src\common
set INC=%ROOT%\src\external\liblzma\include
set LBDIR=%ROOT%\src\external\liblzma\lib
set OBJ=%ROOT%\build\external\liblzma-%VAR%
set OUTLIB=%LBDIR%\liblzma-%VAR%.lib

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
rem Public headers: lzma.h plus the api\lzma\ headers it includes, copied so
rem that #include <lzma.h> works with a single /I on include\.
rem ---------------------------------------------------------------------------
powershell -NoProfile -Command "$api='%API%'; $dst='%INC%'; foreach ($src in (Get-ChildItem -Path $api -Recurse -Filter '*.h')) { $rel=$src.FullName.Substring($api.Length); $out=Join-Path $dst $rel; if (-not (Test-Path -LiteralPath $out) -or (Get-Content -Raw $src.FullName) -ne (Get-Content -Raw $out)) { New-Item -ItemType Directory -Force -Path (Split-Path $out) | Out-Null; Copy-Item -LiteralPath $src.FullName -Destination $out -Force } }"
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
rem Sources: the .xz container, LZMA2 (on the LZMA1/LZ core), delta, checks.
rem A response file feeds them all to cl in one parallel (/MP) pass.
rem ---------------------------------------------------------------------------
set SRCLIST=%OBJ%\sources.txt
(
    echo "%SRC%\common\common.c"
    echo "%SRC%\common\block_buffer_decoder.c"
    echo "%SRC%\common\block_buffer_encoder.c"
    echo "%SRC%\common\block_decoder.c"
    echo "%SRC%\common\block_encoder.c"
    echo "%SRC%\common\block_header_decoder.c"
    echo "%SRC%\common\block_header_encoder.c"
    echo "%SRC%\common\block_util.c"
    echo "%SRC%\common\easy_preset.c"
    echo "%SRC%\common\filter_buffer_decoder.c"
    echo "%SRC%\common\filter_buffer_encoder.c"
    echo "%SRC%\common\filter_common.c"
    echo "%SRC%\common\filter_decoder.c"
    echo "%SRC%\common\filter_encoder.c"
    echo "%SRC%\common\filter_flags_decoder.c"
    echo "%SRC%\common\filter_flags_encoder.c"
    echo "%SRC%\common\index.c"
    echo "%SRC%\common\index_decoder.c"
    echo "%SRC%\common\index_encoder.c"
    echo "%SRC%\common\index_hash.c"
    echo "%SRC%\common\stream_buffer_decoder.c"
    echo "%SRC%\common\stream_buffer_encoder.c"
    echo "%SRC%\common\stream_decoder.c"
    echo "%SRC%\common\stream_encoder.c"
    echo "%SRC%\common\stream_flags_common.c"
    echo "%SRC%\common\stream_flags_decoder.c"
    echo "%SRC%\common\stream_flags_encoder.c"
    echo "%SRC%\common\vli_decoder.c"
    echo "%SRC%\common\vli_encoder.c"
    echo "%SRC%\common\vli_size.c"
    echo "%SRC%\delta\delta_common.c"
    echo "%SRC%\delta\delta_decoder.c"
    echo "%SRC%\delta\delta_encoder.c"
    echo "%SRC%\check\check.c"
    echo "%SRC%\check\crc32_fast.c"
    echo "%SRC%\check\crc64_fast.c"
    echo "%SRC%\lz\lz_decoder.c"
    echo "%SRC%\lz\lz_encoder.c"
    echo "%SRC%\lz\lz_encoder_mf.c"
    echo "%SRC%\lzma\fastpos_table.c"
    echo "%SRC%\lzma\lzma2_decoder.c"
    echo "%SRC%\lzma\lzma2_encoder.c"
    echo "%SRC%\lzma\lzma_decoder.c"
    echo "%SRC%\lzma\lzma_encoder.c"
    echo "%SRC%\lzma\lzma_encoder_optimum_fast.c"
    echo "%SRC%\lzma\lzma_encoder_optimum_normal.c"
    echo "%SRC%\lzma\lzma_encoder_presets.c"
    echo "%SRC%\rangecoder\price_table.c"
) > "%SRCLIST%"

rem Keep only the units whose .obj is missing or older than its source or the
rem newest header anywhere in the library.
set STALELIST=%OBJ%\stale_sources.txt
powershell -NoProfile -Command "$obj='%OBJ%'; $hdr=Get-ChildItem -Path '%SRC%','%CMN%' -Recurse -Filter '*.h' | Sort-Object LastWriteTime -Descending | Select-Object -First 1; foreach ($line in Get-Content '%SRCLIST%') { $src=$line.Trim([char]34); if (-not $src) { continue }; $o=Join-Path $obj ((Get-Item $src).BaseName + '.obj'); $ot=$null; if (Test-Path -LiteralPath $o) { $ot=(Get-Item -LiteralPath $o).LastWriteTime }; $newest=(Get-Item $src).LastWriteTime; if ($hdr -and $hdr.LastWriteTime -gt $newest) { $newest=$hdr.LastWriteTime }; if (-not $ot -or $newest -gt $ot) { Write-Output $src } }" > "%STALELIST%"
if errorlevel 1 (
    echo [error] staleness scan failed
    exit /b 1
)

set SRCCOUNT=0
for /f "usebackq delims=" %%A in ("%SRCLIST%") do set /a SRCCOUNT+=1
set STALECOUNT=0
for /f "usebackq delims=" %%A in ("%STALELIST%") do set /a STALECOUNT+=1

rem The HAVE_* switches pick the parts of the library that are compiled in;
rem they mirror what the autotools/CMake build defines for the same selection.
set CFLAGS=/nologo /W3 /TC /MP %MODEFLAGS% %VARIANTFLAGS% /Zi /c /D_CRT_SECURE_NO_WARNINGS /DWIN32 /D_LIB /DHAVE_INTTYPES_H /DHAVE_STDINT_H /DHAVE_STDBOOL_H /DHAVE_IMMINTRIN_H /DHAVE_ENCODERS /DHAVE_DECODERS /DHAVE_ENCODER_LZMA2 /DHAVE_DECODER_LZMA2 /DHAVE_ENCODER_DELTA /DHAVE_DECODER_DELTA /DHAVE_CHECK_CRC32 /DHAVE_CHECK_CRC64 /DHAVE_MF_HC3 /DHAVE_MF_HC4 /DHAVE_MF_BT4 /I"%API%" /I"%SRC%" /I"%SRC%\common" /I"%SRC%\check" /I"%SRC%\delta" /I"%SRC%\lz" /I"%SRC%\lzma" /I"%SRC%\simple" /I"%SRC%\rangecoder" /I"%CMN%"

if %STALECOUNT% equ 0 (
    echo [skip] all %SRCCOUNT% liblzma translation units up to date
) else (
    echo [compile] %STALECOUNT% of %SRCCOUNT% translation units
    cd /d "%OBJ%"
    cl %CFLAGS% /Fd"%OBJ%\liblzma.pdb" @stale_sources.txt
    set CLERR=!errorlevel!
    cd /d "%ROOT%"
    if !CLERR! neq 0 (
        echo [error] liblzma compile failed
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

if exist "%LBDIR%\liblzma.lib" del "%LBDIR%\liblzma.lib" >nul
lib /nologo /OUT:"%OUTLIB%" !OBJS!
if errorlevel 1 (
    echo [error] !OUTLIB! bundling failed
    exit /b 1
)
echo [ok] %OUTLIB%

echo [done] static liblzma built for MSVC x64
exit /b 0
