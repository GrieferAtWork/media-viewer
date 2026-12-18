@echo off
rem ---------------------------------------------------------------------------
rem build.bat - build static libopenjp2-d.lib / libopenjp2-r.lib for the MSVC x64 toolchain
rem
rem   Usage:  src\external\libopenjpeg\build.bat              -> lib\libopenjp2-d.lib
rem           src\external\libopenjpeg\build.bat --release    -> lib\libopenjp2-r.lib
rem           src\external\libopenjpeg\build.bat --clean      wipe the object directory
rem
rem OpenJPEG is C. The viewer only reads JP2/J2K, so the library holds the
rem codestream reader and decoder: the entry points (openjpeg.c), the box and
rem codestream parsers (jp2.c, j2k.c), the tile/codeblock decoding chain
rem (tcd.c, pi.c, tgt.c, t1.c, t2.c, mqc.c, ht_dec.c), the inverse DWT and
rem colour transforms (dwt.c, mct.c, invert.c), the image and stream objects
rem (image.c, cio.c, bio.c), the event manager, the LUT-driven sparse arrays
rem (sparse_array.c), the allocation helpers (opj_malloc.c), the thread pool
rem (thread.c) and the clock (opj_clock.c).
rem
rem Left out: the JPIP index units (cidx_manager.c, phix_manager.c,
rem ppix_manager.c, thix_manager.c, tpix_manager.c) - they are compiled only
rem with USE_JPIP defined; the openjpip library, the command-line apps and the
rem wx viewer under src\bin; the LUT generators (t1_generate_luts.c,
rem t1_ht_generate_luts.c), since t1_luts.h and t1_ht_luts.h ship in the tree;
rem and bench_dwt.c / test_sparse_array.c, which are unit-test executables.
rem
rem Layout produced (per the project structure):
rem   src\external\libopenjpeg\include\   openjpeg.h, opj_config.h
rem   src\external\libopenjpeg\lib\       libopenjp2-d.lib, libopenjp2-r.lib (static, x64)
rem   build\external\libopenjpeg-d\       object files + libopenjp2.pdb (debug variant)
rem   build\external\libopenjpeg-r\       object files + libopenjp2.pdb (release variant)
rem
rem openjpeg.h includes opj_config.h; opj_includes.h includes
rem opj_config_private.h. Both are CMake templates (*.cmake.in) filled in by
rem the upstream build. The two files written here are the MSVC x64
rem equivalents: little-endian, malloc.h present, _aligned_malloc as the
rem aligned allocator, no fseeko.
rem
rem Linking libopenjp2-d.lib / libopenjp2-r.lib needs: kernel32.lib (thread.c uses critical
rem sections and InterlockedCompareExchange) plus the CRT.
rem ---------------------------------------------------------------------------

setlocal enabledelayedexpansion

rem Project root = three levels up from src\external\libopenjpeg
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

set SRC=%ROOT%\src\external\libopenjpeg\src\src\lib\openjp2
set INC=%ROOT%\src\external\libopenjpeg\include
set LBDIR=%ROOT%\src\external\libopenjpeg\lib
set OBJ=%ROOT%\build\external\libopenjpeg-%VAR%
set OUTLIB=%LBDIR%\libopenjp2-%VAR%.lib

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
rem Generated configuration headers (MSVC x64, little-endian)
rem ---------------------------------------------------------------------------
(
    echo #ifndef OPJ_CONFIG_H_INCLUDED
    echo #define OPJ_CONFIG_H_INCLUDED
    echo.
    echo /* Version of the OpenJPEG sources under src\external\libopenjpeg\src */
    echo #define OPJ_VERSION_MAJOR 2
    echo #define OPJ_VERSION_MINOR 5
    echo #define OPJ_VERSION_BUILD 4
    echo.
    echo #endif
) > "%OBJ%\opj_config.h"

(
    echo /* Build configuration for the OpenJPEG build: MSVC x64, little-endian. */
    echo #define OPJ_PACKAGE_VERSION "2.5.4"
    echo.
    echo #define OPJ_HAVE_MALLOC_H 1
    echo #define OPJ_HAVE__ALIGNED_MALLOC 1
    echo.
    echo /* OPJ_BIG_ENDIAN stays undefined: x64 is little-endian. */
) > "%OBJ%\opj_config_private.h"

rem The public header and the two generated config headers land in include\
rem only when their content changes, so an unchanged run leaves the object
rem files fresh.
powershell -NoProfile -Command "foreach ($src in '%SRC%\openjpeg.h','%OBJ%\opj_config.h','%OBJ%\opj_config_private.h') { $dst = Join-Path '%INC%' (Get-Item $src).Name; if (-not (Test-Path -LiteralPath $dst) -or (Get-Content -Raw $src) -ne (Get-Content -Raw $dst)) { Copy-Item -LiteralPath $src -Destination $dst -Force } }"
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
rem Sources: the JP2/J2K decoder.
rem A response file feeds them all to cl in one parallel (/MP) pass.
rem ---------------------------------------------------------------------------
set SRCLIST=%OBJ%\sources.txt
(
    echo "%SRC%\bio.c"
    echo "%SRC%\cio.c"
    echo "%SRC%\dwt.c"
    echo "%SRC%\event.c"
    echo "%SRC%\function_list.c"
    echo "%SRC%\ht_dec.c"
    echo "%SRC%\image.c"
    echo "%SRC%\invert.c"
    echo "%SRC%\j2k.c"
    echo "%SRC%\jp2.c"
    echo "%SRC%\mct.c"
    echo "%SRC%\mqc.c"
    echo "%SRC%\opj_clock.c"
    echo "%SRC%\opj_malloc.c"
    echo "%SRC%\openjpeg.c"
    echo "%SRC%\pi.c"
    echo "%SRC%\sparse_array.c"
    echo "%SRC%\t1.c"
    echo "%SRC%\t2.c"
    echo "%SRC%\tcd.c"
    echo "%SRC%\tgt.c"
    echo "%SRC%\thread.c"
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

rem OPJ_STATIC keeps openjpeg.h's prototypes plain: libopenjp2.lib is linked
rem statically. MUTEX_win32 selects the critical-section mutex in thread.c;
rem without it the library falls back to the non-thread-safe stub.
set CFLAGS=/nologo /W3 /TC /MP %MODEFLAGS% %VARIANTFLAGS% /Zi /c /D_CRT_SECURE_NO_WARNINGS /DWIN32 /DOPJ_STATIC /DMUTEX_win32 /I"%INC%" /I"%SRC%"

if %STALECOUNT% equ 0 (
    echo [skip] all %SRCCOUNT% libopenjp2 translation units up to date
) else (
    echo [compile] %STALECOUNT% of %SRCCOUNT% translation units
    cd /d "%OBJ%"
    cl %CFLAGS% /Fd"%OBJ%\libopenjp2.pdb" @stale_sources.txt
    set CLERR=!errorlevel!
    cd /d "%ROOT%"
    if !CLERR! neq 0 (
        echo [error] libopenjp2 compile failed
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

if exist "%LBDIR%\libopenjp2.lib" del "%LBDIR%\libopenjp2.lib" >nul
lib /nologo /OUT:"%OUTLIB%" !OBJS!
if errorlevel 1 (
    echo [error] !OUTLIB! bundling failed
    exit /b 1
)
echo [ok] %OUTLIB%

echo [done] static libopenjp2 built for MSVC x64
exit /b 0
