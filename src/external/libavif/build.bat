@echo off
rem ---------------------------------------------------------------------------
rem build.bat - build static libavif-d.lib / libavif-r.lib for the MSVC x64 toolchain
rem
rem   Usage:  src\external\libavif\build.bat              -> lib\libavif-d.lib
rem           src\external\libavif\build.bat --release    -> lib\libavif-r.lib
rem           src\external\libavif\build.bat --clean      wipe the object directory
rem
rem libavif is C. The viewer only reads AVIF, so the library holds the container
rem parser (read, stream, colr, exif, gainmap, properties, rawdata, obu) and the
rem YUV/RGB reformatting (reformat, scale, alpha), plus the dav1d codec shim
rem (src\src\codec_dav1d.c). dav1d itself is a separate static library: this
rem script runs src\external\libdav1d\build.bat when libdav1d-<d|r>.lib is missing,
rem since codec_dav1d.c compiles against the dav1d headers.
rem
rem Layout produced (per the project structure):
rem   src\external\libavif\include\        avif.h
rem   src\external\libavif\lib\            libavif-d.lib, libavif-r.lib (static, x64)
rem   build\external\libavif-d\            object files + libavif.pdb (debug variant)
rem   build\external\libavif-r\            object files + libavif.pdb (release variant)
rem
rem Units left out:
rem   codec_aom.c, codec_avm.c, codec_libgav1.c, codec_rav1e.c, codec_svt.c - no
rem     other AV1 codec is vendored; dav1d covers decoding.
rem   compliance.cc - C++, test harness only.
rem   apps\*, examples\*, tests\* - not part of the library.
rem AVIF_LIBSHARPYUV_ENABLED and AVIF_LIBYUV_ENABLED are not defined, so
rem reformat_libsharpyuv.c and reformat_libyuv.c compile to their "not
rem implemented" stubs. src\src\scale.c calls libyuv's ScalePlane()/
rem ScalePlane_12() unconditionally, so the vendored portable libyuv units
rem (third_party\libyuv\source) are compiled into the same library; no libyuv
rem binary is required.
rem
rem Linking libavif-d.lib / libavif-r.lib needs: libdav1d.lib, kernel32.lib (plus the CRT).
rem ---------------------------------------------------------------------------

setlocal enabledelayedexpansion

rem Project root = three levels up from src\external\libavif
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

set SRC=%ROOT%\src\external\libavif\src
set LIBSRC=%SRC%\src
set YUV=%SRC%\third_party\libyuv
set DAV1D=%ROOT%\src\external\libdav1d\src
set INC=%ROOT%\src\external\libavif\include
set LBDIR=%ROOT%\src\external\libavif\lib
set OBJ=%ROOT%\build\external\libavif-%VAR%
set OUTLIB=%LBDIR%\libavif-%VAR%.lib
rem libavif\src\scale.c and libyuv\source\scale.c are both named scale.c, so the
rem vendored libyuv units keep their own object directory.
set YUVOBJ=%OBJ%\yuv

call "%ROOT%\src\external\flagstamp.bat" "%OBJ%" "%MODEFLAGS% %VARIANTFLAGS%"

if not exist "%INC%" mkdir "%INC%"
if not exist "%LBDIR%" mkdir "%LBDIR%"
if not exist "%OBJ%" mkdir "%OBJ%"
if not exist "%YUVOBJ%" mkdir "%YUVOBJ%"

if "%1"=="--clean" (
    echo [clean] removing %OBJ%
    rd /s /q "%OBJ%"
    if not exist "%OBJ%" mkdir "%OBJ%"
    if not exist "%YUVOBJ%" mkdir "%YUVOBJ%"
)

rem Public header for the C side. It sits flat in include\; it has no further
rem libavif includes of its own, so no relativization is needed. The private
rem header (internal.h) and the C++ wrapper (avif_cxx.h) are not part of the
rem public API and any leftover copy from an earlier run is removed.
copy /y "%SRC%\include\avif\avif.h" "%INC%\avif.h" >nul
for %%F in (internal.h avif_cxx.h) do (
    if exist "%INC%\%%F" del "%INC%\%%F" >nul
)

rem ---------------------------------------------------------------------------
rem dav1d: codec_dav1d.c compiles against the dav1d headers and libavif.lib is
rem linked against libdav1d.lib, so the dav1d library is built first when it is
rem not there yet.
rem ---------------------------------------------------------------------------
set DAV1DLIB=%ROOT%\src\external\libdav1d\lib\libdav1d-%VAR%.lib
if not exist "%DAV1DLIB%" (
    call "%ROOT%\src\external\libdav1d\build.bat" %MODEARG%
    if errorlevel 1 (
        echo [error] libdav1d build failed
        exit /b 1
    )
)

call "%ROOT%\vcvars.bat"
if errorlevel 1 (
    echo [error] vcvars64.bat failed
    exit /b 1
)

rem ---------------------------------------------------------------------------
rem Sources: container + reformat + dav1d shim, and the vendored libyuv scaling
rem units. Response files feed each group to cl in one parallel (/MP) pass.
rem ---------------------------------------------------------------------------
set SRCLIST=%OBJ%\sources.txt
set YUVLIST=%OBJ%\yuv_sources.txt
(
    echo "%LIBSRC%\alpha.c"
    echo "%LIBSRC%\avif.c"
    echo "%LIBSRC%\colr.c"
    echo "%LIBSRC%\colrconvert.c"
    echo "%LIBSRC%\codec_dav1d.c"
    echo "%LIBSRC%\diag.c"
    echo "%LIBSRC%\exif.c"
    echo "%LIBSRC%\gainmap.c"
    echo "%LIBSRC%\io.c"
    echo "%LIBSRC%\mem.c"
    echo "%LIBSRC%\obu.c"
    echo "%LIBSRC%\properties.c"
    echo "%LIBSRC%\rawdata.c"
    echo "%LIBSRC%\read.c"
    echo "%LIBSRC%\reformat.c"
    echo "%LIBSRC%\reformat_libsharpyuv.c"
    echo "%LIBSRC%\reformat_libyuv.c"
    echo "%LIBSRC%\sampletransform.c"
    echo "%LIBSRC%\scale.c"
    echo "%LIBSRC%\stream.c"
    echo "%LIBSRC%\utils.c"
    echo "%LIBSRC%\write.c"
) > "%SRCLIST%"
(
    echo "%YUV%\source\planar_functions.c"
    echo "%YUV%\source\row_common.c"
    echo "%YUV%\source\scale.c"
    echo "%YUV%\source\scale_any.c"
    echo "%YUV%\source\scale_common.c"
) > "%YUVLIST%"

rem Keep only the units whose .obj is missing or older than its source or the
rem newest header anywhere in the library.
set STALELIST=%OBJ%\stale_sources.txt
set YUVSTALELIST=%OBJ%\stale_yuv_sources.txt
powershell -NoProfile -Command "$hdr=Get-ChildItem -Path @('%LIBSRC%','%SRC%\include','%YUV%\include','%YUV%\source','%DAV1D%\include','%DAV1D%\src') -Recurse -Filter '*.h' | Sort-Object LastWriteTime -Descending | Select-Object -First 1; foreach ($g in @(@('%SRCLIST%','%OBJ%','%STALELIST%'),@('%YUVLIST%','%YUVOBJ%','%YUVSTALELIST%'))) { $out=@(); foreach ($line in Get-Content $g[0]) { $src=$line.Trim([char]34); if (-not $src) { continue }; $o=Join-Path $g[1] ((Get-Item $src).BaseName + '.obj'); $ot=$null; if (Test-Path -LiteralPath $o) { $ot=(Get-Item -LiteralPath $o).LastWriteTime }; $newest=(Get-Item $src).LastWriteTime; if ($hdr -and $hdr.LastWriteTime -gt $newest) { $newest=$hdr.LastWriteTime }; if (-not $ot -or $newest -gt $ot) { $out += $src } } Set-Content -Path $g[2] -Value $out }"
if errorlevel 1 (
    echo [error] staleness scan failed
    exit /b 1
)

set SRCCOUNT=0
for /f "usebackq delims=" %%A in ("%SRCLIST%") do set /a SRCCOUNT+=1
set STALECOUNT=0
for /f "usebackq delims=" %%A in ("%STALELIST%") do set /a STALECOUNT+=1
set YUVCOUNT=0
for /f "usebackq delims=" %%A in ("%YUVLIST%") do set /a YUVCOUNT+=1
set YUVSTALECOUNT=0
for /f "usebackq delims=" %%A in ("%YUVSTALELIST%") do set /a YUVSTALECOUNT+=1

rem dav1d.h pulls in common.h/picture.h/data.h/version.h by bare name, so both
rem the dav1d include root and its dav1d\ subdirectory are on the search path.
set CFLAGS=/nologo /W3 /TC /MP %MODEFLAGS% %VARIANTFLAGS% /Zi /c /D_CRT_SECURE_NO_WARNINGS /DWIN32 /DAVIF_CODEC_DAV1D=1 /I"%SRC%\include" /I"%YUV%\include" /I"%DAV1D%\include" /I"%DAV1D%\include\dav1d"

if %STALECOUNT% equ 0 (
    echo [skip] all %SRCCOUNT% libavif translation units up to date
) else (
    echo [compile] %STALECOUNT% of %SRCCOUNT% libavif translation units
    cd /d "%OBJ%"
    cl %CFLAGS% /Fd"%OBJ%\libavif.pdb" @stale_sources.txt
    set CLERR=!errorlevel!
    cd /d "%ROOT%"
    if !CLERR! neq 0 (
        echo [error] libavif compile failed
        exit /b 1
    )
)

if %YUVSTALECOUNT% equ 0 (
    echo [skip] all %YUVCOUNT% vendored libyuv translation units up to date
) else (
    echo [compile] %YUVSTALECOUNT% of %YUVCOUNT% vendored libyuv translation units
    cd /d "%YUVOBJ%"
    cl %CFLAGS% /Fd"%OBJ%\libavif_yuv.pdb" @"%OBJ%\stale_yuv_sources.txt"
    set CLERR=!errorlevel!
    cd /d "%ROOT%"
    if !CLERR! neq 0 (
        echo [error] vendored libyuv compile failed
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

if exist "%LBDIR%\libavif.lib" del "%LBDIR%\libavif.lib" >nul
lib /nologo /OUT:"%OUTLIB%" !OBJS!
if errorlevel 1 (
    echo [error] !OUTLIB! bundling failed
    exit /b 1
)
echo [ok] %OUTLIB%

echo [done] static libavif built for MSVC x64
exit /b 0
