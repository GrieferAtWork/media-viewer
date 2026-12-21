@echo off
rem ---------------------------------------------------------------------------
rem build.bat - build static libopenpsd-d.lib / libopenpsd-r.lib for the MSVC x64 toolchain
rem
rem   Usage:  src\external\libopenpsd\build.bat              -> lib\libopenpsd-d.lib
rem           src\external\libopenpsd\build.bat --release    -> lib\libopenpsd-r.lib
rem           src\external\libopenpsd\build.bat --clean      wipe the object directory
rem
rem OpenPSD is C. The parser core is the thirteen units at the root of src\src:
rem the header/layer/resource stream reader (psd_parse, psd_stream, psd_endian,
rem psd_context), the channel decoders (psd_rle, psd_layer_decode), the descriptor
rem and text-layer units (psd_descriptor, psd_unicode, psd_text_layer,
rem psd_text_layer_parse), the composite renderer (psd_render) and the allocator
rem (psd_alloc). The upstream test suite and the GTK demo are not compiled.
rem
rem ZIP-compressed channels (compression 1) are decoded through zlib, so
rem PSD_ENABLE_ZIP is defined and the units compile against
rem src\external\zlib\include. That library is built by src\external\zlib\build.bat
rem when src\external\zlib\lib\zlib-<d|r>.lib is missing.
rem
rem Layout produced (per the project structure):
rem   src\external\libopenpsd\include\openpsd\   psd.h, psd_types.h, psd_error.h,
rem                                              psd_stream.h, psd_export.h
rem   src\external\libopenpsd\lib\               libopenpsd-d.lib, libopenpsd-r.lib (static, x64)
rem   build\external\libopenpsd-d\               object files + libopenpsd.pdb (debug variant)
rem   build\external\libopenpsd-r\               object files + libopenpsd.pdb (release variant)
rem
rem Linking libopenpsd-d.lib / libopenpsd-r.lib needs: the matching zlib lib (plus the CRT).
rem ---------------------------------------------------------------------------

setlocal enabledelayedexpansion

rem Project root = three levels up from src\external\libopenpsd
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

set SRC=%ROOT%\src\external\libopenpsd\src
set INC=%ROOT%\src\external\libopenpsd\include
set LBDIR=%ROOT%\src\external\libopenpsd\lib
set OBJ=%ROOT%\build\external\libopenpsd-%VAR%
set OUTLIB=%LBDIR%\libopenpsd-%VAR%.lib
set ZLIBINC=%ROOT%\src\external\zlib\include
set ZLIBLIB=%ROOT%\src\external\zlib\lib\zlib-%VAR%.lib

if not exist "%INC%" mkdir "%INC%"
if not exist "%LBDIR%" mkdir "%LBDIR%"
if not exist "%OBJ%" mkdir "%OBJ%"

if "%1"=="--clean" (
    echo [clean] removing %OBJ%
    rd /s /q "%OBJ%"
    if not exist "%OBJ%" mkdir "%OBJ%"
)

call "%ROOT%\src\external\flagstamp.bat" "%OBJ%" "%MODEFLAGS% %VARIANTFLAGS%"

rem zlib is built by its own script when it is not there: psd_zip.c needs its
rem public header to compile and its library to link.
if not exist "%ZLIBLIB%" (
    call "%ROOT%\src\external\zlib\build.bat" %MODEARG%
    if errorlevel 1 (
        echo [error] zlib build failed
        exit /b 1
    )
)
if not exist "%ZLIBINC%\zlib.h" (
    echo [error] %ZLIBINC%\zlib.h is missing: run src\external\zlib\build.bat
    exit /b 1
)

rem Public headers for the C side. They sit in include\openpsd\; the internal
rem units reach them through the relative path "../include/openpsd/..." and
rem psd_render.c through <openpsd/psd.h>.
if not exist "%INC%\openpsd" mkdir "%INC%\openpsd"
copy /y "%SRC%\include\openpsd\psd.h"        "%INC%\openpsd\psd.h"        >nul
copy /y "%SRC%\include\openpsd\psd_types.h"  "%INC%\openpsd\psd_types.h"  >nul
copy /y "%SRC%\include\openpsd\psd_error.h"  "%INC%\openpsd\psd_error.h"  >nul
copy /y "%SRC%\include\openpsd\psd_stream.h" "%INC%\openpsd\psd_stream.h" >nul
copy /y "%SRC%\include\openpsd\psd_export.h" "%INC%\openpsd\psd_export.h" >nul

call "%ROOT%\vcvars.bat"
if errorlevel 1 (
    echo [error] vcvars64.bat failed
    exit /b 1
)

rem ---------------------------------------------------------------------------
rem Sources: the parser, the decoders, the renderer.
rem A response file feeds them all to cl in one parallel (/MP) pass.
rem ---------------------------------------------------------------------------
set SRCLIST=%OBJ%\sources.txt
(
    echo "%SRC%\src\psd_parse.c"
    echo "%SRC%\src\psd_stream.c"
    echo "%SRC%\src\psd_endian.c"
    echo "%SRC%\src\psd_context.c"
    echo "%SRC%\src\psd_alloc.c"
    echo "%SRC%\src\psd_rle.c"
    echo "%SRC%\src\psd_layer_decode.c"
    echo "%SRC%\src\psd_descriptor.c"
    echo "%SRC%\src\psd_unicode.c"
    echo "%SRC%\src\psd_zip.c"
    echo "%SRC%\src\psd_render.c"
    echo "%SRC%\src\psd_text_layer.c"
    echo "%SRC%\src\psd_text_layer_parse.c"
) > "%SRCLIST%"

rem Keep only the units whose .obj is missing or older than its source or the
rem newest header anywhere in the library.
set STALELIST=%OBJ%\stale_sources.txt
powershell -NoProfile -Command "$obj='%OBJ%'; $hdr=Get-ChildItem -Path @('%SRC%\src','%SRC%\include','%INC%','%ZLIBINC%') -Recurse -Filter '*.h' | Sort-Object LastWriteTime -Descending | Select-Object -First 1; foreach ($line in Get-Content '%SRCLIST%') { $src=$line.Trim().Trim([char]34); if (-not $src) { continue }; $o=Join-Path $obj ((Get-Item $src).BaseName + '.obj'); $ot=$null; if (Test-Path -LiteralPath $o) { $ot=(Get-Item -LiteralPath $o).LastWriteTime }; $newest=(Get-Item $src).LastWriteTime; if ($hdr -and $hdr.LastWriteTime -gt $newest) { $newest=$hdr.LastWriteTime }; if (-not $ot -or $newest -gt $ot) { Write-Output $src } }" > "%STALELIST%"
if errorlevel 1 (
    echo [error] staleness scan failed
    exit /b 1
)

set SRCCOUNT=0
for /f "usebackq delims=" %%A in ("%SRCLIST%") do set /a SRCCOUNT+=1
set STALECOUNT=0
for /f "usebackq delims=" %%A in ("%STALELIST%") do set /a STALECOUNT+=1

set CFLAGS=/nologo /W3 /TC /MP %MODEFLAGS% %VARIANTFLAGS% /Zi /c /D_CRT_SECURE_NO_WARNINGS /DWIN32 /DPSD_ENABLE_ZIP /I"%SRC%\src" /I"%SRC%\include" /I"%INC%" /I"%ZLIBINC%"

if %STALECOUNT% equ 0 (
    echo [skip] all %SRCCOUNT% libopenpsd translation units up to date
) else (
    echo [compile] %STALECOUNT% of %SRCCOUNT% translation units
    cd /d "%OBJ%"
    cl %CFLAGS% /Fd"%OBJ%\libopenpsd.pdb" @stale_sources.txt
    set CLERR=!errorlevel!
    cd /d "%ROOT%"
    if !CLERR! neq 0 (
        echo [error] libopenpsd compile failed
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

if exist "%OUTLIB%" del "%OUTLIB%" >nul
lib /nologo /OUT:"%OUTLIB%" !OBJS!
if errorlevel 1 (
    echo [error] !OUTLIB! bundling failed
    exit /b 1
)
echo [ok] %OUTLIB%

echo [done] static libopenpsd built for MSVC x64
exit /b 0
