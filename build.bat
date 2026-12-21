@echo off
setlocal enabledelayedexpansion
rem ===========================================================================
rem build.bat - build the media viewer (MSVC x64, incremental)
rem   build.bat              debug (default): out\media-viewer-d.exe, /MTd + _DEBUG
rem   build.bat --clean      rebuild everything from scratch, including every
rem                          external static library (each external build.bat is
rem                          called with --clean)
rem   build.bat --release    optimized: out\media-viewer-r.exe
rem   build.bat --dist       release without the self-test suite: out\dist\media-viewer.exe
rem                          (+ its .pdb and the FFmpeg dlls it needs). Built by
rem                          hand only - test.bat rejects --dist.
rem
rem The compilation itself is done by msbuild on .vs\media-viewer.sln
rem (.vs\media-viewer.vcxproj): Debug / Release / Dist configurations.
rem This script prepares the inputs (the Scintilla, SQLite, libwebp, zlib, libpng,
rem libjpeg-turbo, libraw, libtiff, libjbig, liblzma, libzstd, liblerc, libopenjpeg,
rem libjxr, libavif/libdav1d and libjxl
rem static libs - each of them built as a -d and an -r variant, the one matching
rem the configuration being compiled) and
rem copies the runtime dlls afterwards.
rem ===========================================================================

set ROOT=%~dp0
if "%ROOT:~-1%"=="\" set ROOT=%ROOT:~0,-1%

set MODE=debug
for %%A in (%*) do (
    if "%%A"=="--debug"   set MODE=debug
    if "%%A"=="--release" set MODE=release
    if "%%A"=="--dist"    set MODE=dist
)

rem The external static libraries exist in two variants: -d (debug CRT, no
rem optimization) and -r (release CRT, the same optimization as the app). The
rem one matching the configuration being compiled is built and linked.
set VAR=d
set MODEARG=
if "%MODE%"=="debug" (
    set VAR=d
) else (
    set VAR=r
    set MODEARG=--release
)

set APPSRC=%ROOT%\src\app
if "%MODE%"=="debug" (
    set CONF=Debug
    set OBJROOT=%ROOT%\build\app_d
    set OUTDIR=%ROOT%\out
    set EXE=%ROOT%\out\media-viewer-d.exe
) else if "%MODE%"=="release" (
    set CONF=Release
    set OBJROOT=%ROOT%\build\app_r
    set OUTDIR=%ROOT%\out
    set EXE=%ROOT%\out\media-viewer-r.exe
) else (
    rem --dist is a standalone drop-in folder: exe, pdb and the dlls it needs.
    set CONF=Dist
    set OBJROOT=%ROOT%\build\app_dist
    set OUTDIR=%ROOT%\out\dist
    set EXE=%ROOT%\out\dist\media-viewer.exe
)
set FF=%ROOT%\src\external\FFmpeg
set SCILIB=%ROOT%\src\external\scintilla\lib\scintilla-%VAR%.lib
set SQLLIB=%ROOT%\src\external\sqlite\lib\sqlite-%VAR%.lib
set WEBPLIB=%ROOT%\src\external\libwebp\lib\libwebp-%VAR%.lib
set PNGLIB=%ROOT%\src\external\libpng\lib\libpng-%VAR%.lib
set JPEGLIB=%ROOT%\src\external\libjpeg-turbo\lib\libjpeg-%VAR%.lib
set ZLIBLIB=%ROOT%\src\external\zlib\lib\zlib-%VAR%.lib
set RAWLIB=%ROOT%\src\external\libraw\lib\libraw-%VAR%.lib
set TIFFLIB=%ROOT%\src\external\libtiff\lib\libtiff-%VAR%.lib
set JBIGLIB=%ROOT%\src\external\libjbig\lib\libjbig-%VAR%.lib
set LZMALIB=%ROOT%\src\external\liblzma\lib\liblzma-%VAR%.lib
set ZSTDLIB=%ROOT%\src\external\libzstd\lib\libzstd-%VAR%.lib
set LERCLIB=%ROOT%\src\external\liblerc\lib\liblerc-%VAR%.lib
set OPENJPLIB=%ROOT%\src\external\libopenjpeg\lib\libopenjp2-%VAR%.lib
set JXLLIB=%ROOT%\src\external\libjxl\lib\libjxl-%VAR%.lib
set JXLENCLIB=%ROOT%\src\external\libjxl\lib\libjxlenc-%VAR%.lib
set JXRLIB=%ROOT%\src\external\libjxr\lib\libjxr-%VAR%.lib
set AVIFLIB=%ROOT%\src\external\libavif\lib\libavif-%VAR%.lib
set DAV1DLIB=%ROOT%\src\external\libdav1d\lib\libdav1d-%VAR%.lib
set PSDLIB=%ROOT%\src\external\libopenpsd\lib\libopenpsd-%VAR%.lib

if "%1"=="--clean" (
    rem --clean rebuilds every external static library from scratch: each build.bat
    rem is called with --clean, which wipes its object directory and relinks the
    rem .lib of the variant being built. libjpeg-turbo and zlib come before libtiff, whose JPEG, Zip and
    rem PixarLog units compile against their headers; liblzma, libzstd and liblerc
    rem likewise precede libtiff.
    call "%ROOT%\src\external\scintilla\build.bat" --clean %MODEARG%
    if errorlevel 1 (echo [error] scintilla build failed & exit /b 1)
    call "%ROOT%\src\external\sqlite\build.bat" --clean %MODEARG%
    if errorlevel 1 (echo [error] sqlite build failed & exit /b 1)
    call "%ROOT%\src\external\libwebp\build.bat" --clean %MODEARG%
    if errorlevel 1 (echo [error] libwebp build failed & exit /b 1)
    call "%ROOT%\src\external\zlib\build.bat" --clean %MODEARG%
    if errorlevel 1 (echo [error] zlib build failed & exit /b 1)
    call "%ROOT%\src\external\libpng\build.bat" --clean %MODEARG%
    if errorlevel 1 (echo [error] libpng build failed & exit /b 1)
    call "%ROOT%\src\external\libraw\build.bat" --clean %MODEARG%
    if errorlevel 1 (echo [error] libraw build failed & exit /b 1)
    call "%ROOT%\src\external\liblzma\build.bat" --clean %MODEARG%
    if errorlevel 1 (echo [error] liblzma build failed & exit /b 1)
    call "%ROOT%\src\external\libzstd\build.bat" --clean %MODEARG%
    if errorlevel 1 (echo [error] libzstd build failed & exit /b 1)
    call "%ROOT%\src\external\liblerc\build.bat" --clean %MODEARG%
    if errorlevel 1 (echo [error] liblerc build failed & exit /b 1)
    call "%ROOT%\src\external\libjbig\build.bat" --clean %MODEARG%
    if errorlevel 1 (echo [error] libjbig build failed & exit /b 1)
    call "%ROOT%\src\external\libjpeg-turbo\build.bat" --clean %MODEARG%
    if errorlevel 1 (echo [error] libjpeg-turbo build failed & exit /b 1)
    call "%ROOT%\src\external\libopenjpeg\build.bat" --clean %MODEARG%
    if errorlevel 1 (echo [error] libopenjpeg build failed & exit /b 1)
    call "%ROOT%\src\external\libjxl\build.bat" --clean %MODEARG%
    if errorlevel 1 (echo [error] libjxl build failed & exit /b 1)
    call "%ROOT%\src\external\libjxr\build.bat" --clean %MODEARG%
    if errorlevel 1 (echo [error] libjxr build failed & exit /b 1)
    call "%ROOT%\src\external\libdav1d\build.bat" --clean %MODEARG%
    if errorlevel 1 (echo [error] libdav1d build failed & exit /b 1)
    call "%ROOT%\src\external\libavif\build.bat" --clean %MODEARG%
    if errorlevel 1 (echo [error] libavif build failed & exit /b 1)
    call "%ROOT%\src\external\libtiff\build.bat" --clean %MODEARG%
    if errorlevel 1 (echo [error] libtiff build failed & exit /b 1)
    call "%ROOT%\src\external\libopenpsd\build.bat" --clean %MODEARG%
    if errorlevel 1 (echo [error] libopenpsd build failed & exit /b 1)
    echo [clean] removing %OBJROOT%
    rd /s /q "%OBJROOT%"
    if not exist "%OBJROOT%" mkdir "%OBJROOT%"
)

rem The text pane needs Scintilla: build the static library if it is not there.
if not exist "%SCILIB%" call "%ROOT%\src\external\scintilla\build.bat" %MODEARG%

rem Remembered playback and reading positions live in a sqlite database.
if not exist "%SQLLIB%" call "%ROOT%\src\external\sqlite\build.bat" %MODEARG%

rem WebP pictures are read by libwebp: build the static library if it is not there.
if not exist "%WEBPLIB%" call "%ROOT%\src\external\libwebp\build.bat" %MODEARG%

rem The zlib codec is linked by libpng and libtiff: build the static library if
rem it is not there.
if not exist "%ZLIBLIB%" call "%ROOT%\src\external\zlib\build.bat" %MODEARG%

rem PNG pictures are read by libpng (plus its zlib): build both static
rem libraries if they are not there.
if not exist "%PNGLIB%" call "%ROOT%\src\external\libpng\build.bat" %MODEARG%

rem JPEG pictures are read by libjpeg-turbo: build the static library if it is
rem not there.
if not exist "%JPEGLIB%" call "%ROOT%\src\external\libjpeg-turbo\build.bat" %MODEARG%

rem Camera raw headers are sniffed by LibRaw: build the static library if it is
rem not there.
if not exist "%RAWLIB%" call "%ROOT%\src\external\libraw\build.bat" %MODEARG%

rem LZMA-compressed TIFF pages are decoded by liblzma: build the static
rem library before libtiff, which compiles its LZMA unit against its headers.
if not exist "%LZMALIB%" call "%ROOT%\src\external\liblzma\build.bat" %MODEARG%

rem Zstd-compressed TIFF pages are decoded by libzstd: build the static
rem library before libtiff, which compiles its Zstd unit against its headers.
if not exist "%ZSTDLIB%" call "%ROOT%\src\external\libzstd\build.bat" %MODEARG%

rem LERC-compressed TIFF pages are decoded through liblerc: build the static
rem library before libtiff, which compiles its LERC unit against its headers.
if not exist "%LERCLIB%" call "%ROOT%\src\external\liblerc\build.bat" %MODEARG%

rem JBIG pictures are read by libjbig: build the static library if it is not
rem there.
if not exist "%JBIGLIB%" call "%ROOT%\src\external\libjbig\build.bat" %MODEARG%

rem JPEG 2000 pictures are read by libopenjpeg: build the static library if it
rem is not there.
if not exist "%OPENJPLIB%" call "%ROOT%\src\external\libopenjpeg\build.bat" %MODEARG%

rem JPEG XL pictures are read by libjxl: build the static libraries if they are
rem not there. The encoder lib is only linked by the self-test fixtures.
if not exist "%JXLLIB%" call "%ROOT%\src\external\libjxl\build.bat" %MODEARG%
if not exist "%JXLENCLIB%" call "%ROOT%\src\external\libjxl\build.bat" %MODEARG%

rem JPEG XR pictures are read by libjxr: build the static library if it is not there.
if not exist "%JXRLIB%" call "%ROOT%\src\external\libjxr\build.bat" %MODEARG%

rem AVIF pictures are read by libavif, which decodes AV1 through libdav1d: its
rem script builds libdav1d first when that library is missing.
if not exist "%AVIFLIB%" call "%ROOT%\src\external\libavif\build.bat" %MODEARG%

rem TIFF pictures are read by libtiff: build the static library if it is not there.
if not exist "%TIFFLIB%" call "%ROOT%\src\external\libtiff\build.bat" %MODEARG%

rem Photoshop documents are read by libopenpsd: build the static library if it is not there.
if not exist "%PSDLIB%" call "%ROOT%\src\external\libopenpsd\build.bat" %MODEARG%

if not exist "%OBJROOT%" mkdir "%OBJROOT%"
if not exist "%OUTDIR%" mkdir "%OUTDIR%"

echo [build] !EXE! (mode: %MODE%)

call "%ROOT%\vcvars.bat"
if errorlevel 1 (
    echo [error] vcvars64.bat failed
    exit /b 1
)

rem ---------------------------------------------------------------------------
rem Icons: rebuild the generator when its source is newer, regenerate the .ico
rem files when they lag. src\app\res.rc is compiled by the project itself.
rem ---------------------------------------------------------------------------
set TOOLSRC=%ROOT%\src\tools\icon-generator
set TOOLBIN=%ROOT%\tools\icon-generator\icon-generator.exe
set ICONDIR=%ROOT%\tools\icon-generator\icons
set ICONFLAGS=%OBJROOT%\icon_flags.txt

if not exist "%ICONDIR%" mkdir "%ICONDIR%"

rem Prints which of "tool", "icons" is stale.
powershell -NoProfile -Command "$src='%TOOLSRC%'; $exe='%TOOLBIN%'; $ico='%ICONDIR%'; $c=Get-ChildItem $src -Filter '*.c' | Sort-Object LastWriteTime -Descending | Select-Object -First 1; if (-not (Test-Path $exe) -or (Get-Item $exe).LastWriteTime -lt $c.LastWriteTime) { 'tool' }; $icons=Get-ChildItem $ico -Filter '*.ico' -ErrorAction SilentlyContinue; if (-not $icons) { 'icons' } elseif ((Test-Path $exe) -and (Get-Item $exe).LastWriteTime -gt ($icons | Sort-Object LastWriteTime | Select-Object -First 1).LastWriteTime) { 'icons' }" > "%ICONFLAGS%"
if errorlevel 1 (
    echo [error] icon staleness scan failed
    exit /b 1
)

set NEED_TOOL=0
set NEED_ICONS=0
for /f "usebackq delims=" %%A in ("%ICONFLAGS%") do (
    if "%%A"=="tool" set NEED_TOOL=1
    if "%%A"=="icons" set NEED_ICONS=1
)

if %NEED_TOOL% equ 1 (
    echo [build] tools\icon-generator\icon-generator.exe
    call "%TOOLSRC%\build.bat"
    if errorlevel 1 (
        echo [error] icon-generator build failed
        exit /b 1
    )
    rem A new generator writes new glyphs, so the .ico files are stale too.
    set NEED_ICONS=1
)
if %NEED_ICONS% equ 1 (
    echo [icons] %ICONDIR%
    "%TOOLBIN%" "%ICONDIR%"
    if errorlevel 1 (
        echo [error] icon generation failed
        exit /b 1
    )
)

rem ---------------------------------------------------------------------------
rem compile and link: msbuild tracks source and header timestamps, so only
rem stale translation units are recompiled.
rem ---------------------------------------------------------------------------
msbuild "%ROOT%\.vs\media-viewer.sln" /nologo /verbosity:minimal ^
        /p:Configuration=%CONF% /p:Platform=x64
if errorlevel 1 (
    echo [error] build failed
    exit /b 1
)

if not exist "%EXE%" (
    echo [error] msbuild did not produce %EXE%
    exit /b 1
)

rem ---------------------------------------------------------------------------
rem runtime DLLs: the app LoadLibrary()s them lazily, from the executable's own
rem directory. A dist build ships only the five modules ffmpeg_require() loads
rem (src\app\dynlib\ffmpeg.c); the others - avfilter, avdevice - are needed by
rem ffmpeg.exe, which only the self-test suite runs, so it is not part of a
rem dist build.
rem ---------------------------------------------------------------------------
if "%MODE%"=="dist" (
    for %%F in (avutil-61.dll swresample-7.dll swscale-10.dll avcodec-63.dll avformat-63.dll) do (
        copy /y "%FF%\bin\%%F" "%OUTDIR%\%%F" >nul
    )
) else (
    for /f "delims=" %%F in ('dir /b "%FF%\bin\*.dll" 2^>nul') do (
        copy /y "%FF%\bin\%%F" "%OUTDIR%\%%F" >nul
    )
    if exist "%FF%\bin\ffmpeg.exe" copy /y "%FF%\bin\ffmpeg.exe" "%OUTDIR%\ffmpeg.exe" >nul
)

echo [ok] built !EXE!
exit /b 0
