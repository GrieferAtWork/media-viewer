@echo off
rem ---------------------------------------------------------------------------
rem build.bat - build static libwebp-d.lib / libwebp-r.lib for the MSVC x64 toolchain
rem
rem   Usage:  src\external\libwebp\build.bat              -> lib\libwebp-d.lib
rem           src\external\libwebp\build.bat --release    -> lib\libwebp-r.lib
rem           src\external\libwebp\build.bat --clean      wipe the object directory
rem
rem libwebp is C. The viewer only reads WebP, so the library holds the decoder
rem (src\src\dec, src\src\dsp, src\src\utils) plus the demuxer for animated
rem WebP (src\src\demux). Encoding units (enc, mux) are not compiled.
rem
rem Layout produced (per the project structure):
rem   src\external\libwebp\include\   decode.h, demux.h, types.h, ...
rem   src\external\libwebp\lib\       libwebp-d.lib, libwebp-r.lib (static, x64)
rem   build\external\libwebp-d\       object files + libwebp.pdb (debug variant)
rem   build\external\libwebp-r\       object files + libwebp.pdb (release variant)
rem
rem Only the x86-64 dsp units are compiled (C fallback + SSE2/SSE4.1/AVX2);
rem runtime dispatch through VP8GetCPUInfo() picks the fastest one. NEON/MIPS/MSA
rem units are for other architectures.
rem
rem Linking libwebp-d.lib / libwebp-r.lib needs: kernel32.lib (plus the CRT).
rem ---------------------------------------------------------------------------

setlocal enabledelayedexpansion

rem Project root = three levels up from src\external\libwebp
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

set SRC=%ROOT%\src\external\libwebp\src
set DEC=%SRC%\src\dec
set DEMUX=%SRC%\src\demux
set DSP=%SRC%\src\dsp
set UTILS=%SRC%\src\utils
set INC=%ROOT%\src\external\libwebp\include
set LBDIR=%ROOT%\src\external\libwebp\lib
set OBJ=%ROOT%\build\external\libwebp-%VAR%
set OUTLIB=%LBDIR%\libwebp-%VAR%.lib

if not exist "%INC%" mkdir "%INC%"
if not exist "%LBDIR%" mkdir "%LBDIR%"
if not exist "%OBJ%" mkdir "%OBJ%"

if "%1"=="--clean" (
    echo [clean] removing %OBJ%
    rd /s /q "%OBJ%"
    if not exist "%OBJ%" mkdir "%OBJ%"
)

call "%ROOT%\src\external\flagstamp.bat" "%OBJ%" "%MODEFLAGS% %VARIANTFLAGS%"

rem Public headers for the C side: the decoder entry points and the demuxer.
rem They sit flat in include\; their cross-includes are relative ("./types.h").
rem encode.h/mux.h describe units that are not built, so they are not copied and
rem any leftover copy from an earlier run is removed.
copy /y "%SRC%\src\webp\decode.h"           "%INC%\decode.h"           >nul
copy /y "%SRC%\src\webp\demux.h"           "%INC%\demux.h"           >nul
copy /y "%SRC%\src\webp\mux_types.h"       "%INC%\mux_types.h"       >nul
copy /y "%SRC%\src\webp\types.h"           "%INC%\types.h"           >nul
copy /y "%SRC%\src\webp\format_constants.h" "%INC%\format_constants.h" >nul
for %%F in (encode.h mux.h mux_types.h) do (
    if exist "%INC%\webp\%%F" del "%INC%\webp\%%F" >nul
)
if exist "%INC%\webp" rd /s /q "%INC%\webp"

call "%ROOT%\vcvars.bat"
if errorlevel 1 (
    echo [error] vcvars64.bat failed
    exit /b 1
)

rem ---------------------------------------------------------------------------
rem Sources: decoder + demux + utils + x86-64 dsp.
rem A response file feeds them all to cl in one parallel (/MP) pass.
rem ---------------------------------------------------------------------------
set SRCLIST=%OBJ%\sources.txt
(
    echo "%DEC%\alpha_dec.c"
    echo "%DEC%\buffer_dec.c"
    echo "%DEC%\frame_dec.c"
    echo "%DEC%\idec_dec.c"
    echo "%DEC%\io_dec.c"
    echo "%DEC%\quant_dec.c"
    echo "%DEC%\tree_dec.c"
    echo "%DEC%\vp8_dec.c"
    echo "%DEC%\vp8l_dec.c"
    echo "%DEC%\webp_dec.c"
    echo "%DEMUX%\anim_decode.c"
    echo "%DEMUX%\demux.c"
    echo "%DSP%\alpha_processing.c"
    echo "%DSP%\alpha_processing_sse2.c"
    echo "%DSP%\alpha_processing_sse41.c"
    echo "%DSP%\cpu.c"
    echo "%DSP%\dec.c"
    echo "%DSP%\dec_clip_tables.c"
    echo "%DSP%\dec_sse2.c"
    echo "%DSP%\dec_sse41.c"
    echo "%DSP%\filters.c"
    echo "%DSP%\filters_sse2.c"
    echo "%DSP%\lossless.c"
    echo "%DSP%\lossless_avx2.c"
    echo "%DSP%\lossless_sse2.c"
    echo "%DSP%\lossless_sse41.c"
    echo "%DSP%\rescaler.c"
    echo "%DSP%\rescaler_sse2.c"
    echo "%DSP%\upsampling.c"
    echo "%DSP%\upsampling_sse2.c"
    echo "%DSP%\upsampling_sse41.c"
    echo "%DSP%\yuv.c"
    echo "%DSP%\yuv_sse2.c"
    echo "%DSP%\yuv_sse41.c"
    echo "%UTILS%\bit_reader_utils.c"
    echo "%UTILS%\color_cache_utils.c"
    echo "%UTILS%\filters_utils.c"
    echo "%UTILS%\huffman_utils.c"
    echo "%UTILS%\palette.c"
    echo "%UTILS%\quant_levels_dec_utils.c"
    echo "%UTILS%\random_utils.c"
    echo "%UTILS%\rescaler_utils.c"
    echo "%UTILS%\thread_utils.c"
    echo "%UTILS%\utils.c"
) > "%SRCLIST%"

rem Keep only the units whose .obj is missing or older than its source or the
rem newest header anywhere in the library.
set STALELIST=%OBJ%\stale_sources.txt
powershell -NoProfile -Command "$obj='%OBJ%'; $hdr=Get-ChildItem -Path @('%SRC%\src\webp','%DEC','%DEMUX','%DSP','%UTILS','%SRC%\sharpyuv') -Recurse -Filter '*.h' | Sort-Object LastWriteTime -Descending | Select-Object -First 1; foreach ($line in Get-Content '%SRCLIST%') { $src=$line.Trim([char]34); if (-not $src) { continue }; $o=Join-Path $obj ((Get-Item $src).BaseName + '.obj'); $ot=$null; if (Test-Path -LiteralPath $o) { $ot=(Get-Item -LiteralPath $o).LastWriteTime }; $newest=(Get-Item $src).LastWriteTime; if ($hdr -and $hdr.LastWriteTime -gt $newest) { $newest=$hdr.LastWriteTime }; if (-not $ot -or $newest -gt $ot) { Write-Output $src } }" > "%STALELIST%"
if errorlevel 1 (
    echo [error] staleness scan failed
    exit /b 1
)

set SRCCOUNT=0
for /f "usebackq delims=" %%A in ("%SRCLIST%") do set /a SRCCOUNT+=1
set STALECOUNT=0
for /f "usebackq delims=" %%A in ("%STALELIST%") do set /a STALECOUNT+=1

set CFLAGS=/nologo /W3 /TC /MP %MODEFLAGS% %VARIANTFLAGS% /Zi /c /D_CRT_SECURE_NO_WARNINGS /DWIN32 /DWEBP_USE_THREAD /I"%SRC%"

if %STALECOUNT% equ 0 (
    echo [skip] all %SRCCOUNT% libwebp translation units up to date
) else (
    echo [compile] %STALECOUNT% of %SRCCOUNT% translation units
    cd /d "%OBJ%"
    cl %CFLAGS% /Fd"%OBJ%\libwebp.pdb" @stale_sources.txt
    set CLERR=!errorlevel!
    cd /d "%ROOT%"
    if !CLERR! neq 0 (
        echo [error] libwebp compile failed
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

if exist "%LBDIR%\libwebp.lib" del "%LBDIR%\libwebp.lib" >nul
lib /nologo /OUT:"%OUTLIB%" !OBJS!
if errorlevel 1 (
    echo [error] !OUTLIB! bundling failed
    exit /b 1
)
echo [ok] %OUTLIB%

echo [done] static libwebp built for MSVC x64
exit /b 0
