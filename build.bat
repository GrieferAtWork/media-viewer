@echo off
rem ===========================================================================
rem build.bat - build the media viewer (MSVC x64, incremental)
rem   build.bat              debug (default): out\media-viewer-d.exe, /MTd + _DEBUG
rem   build.bat --clean      rebuild everything from scratch
rem   build.bat --release    optimized: out\media-viewer-r.exe
rem   build.bat --dist       release without the self-test suite: out\dist\media-viewer.exe
rem                          (+ its .pdb and the FFmpeg dlls it needs). Built by
rem                          hand only - test.bat rejects --dist.
rem ===========================================================================

setlocal enabledelayedexpansion

set ROOT=%~dp0
if "%ROOT:~-1%"=="\" set ROOT=%ROOT:~0,-1%

set MODE=debug
for %%A in (%*) do (
    if "%%A"=="--debug"   set MODE=debug
    if "%%A"=="--release" set MODE=release
    if "%%A"=="--dist"    set MODE=dist
)

set DBG=1
set NOTESTS=0
if not "%MODE%"=="debug" set DBG=0
if "%MODE%"=="dist" set NOTESTS=1

set APPSRC=%ROOT%\src\app
if "%MODE%"=="debug" (
    set OBJROOT=%ROOT%\build\app_d
    set OUTDIR=%ROOT%\out
    set EXE=%ROOT%\out\media-viewer-d.exe
) else if "%MODE%"=="release" (
    set OBJROOT=%ROOT%\build\app_r
    set OUTDIR=%ROOT%\out
    set EXE=%ROOT%\out\media-viewer-r.exe
) else (
    rem --dist is a standalone drop-in folder: exe, pdb and the dlls it needs.
    set OBJROOT=%ROOT%\build\app_dist
    set OUTDIR=%ROOT%\out\dist
    set EXE=%ROOT%\out\dist\media-viewer.exe
)
set PNGLIB=%ROOT%\src\external\libpng\lib
set JPEGLIB=%ROOT%\src\external\libjpeg-turbo\lib
set FF=%ROOT%\src\external\FFmpeg
set SCILIB=%ROOT%\src\external\scintilla\lib\scintilla.lib
set SQLLIB=%ROOT%\src\external\sqlite\lib\sqlite.lib

rem The text pane needs Scintilla: build the static library if it is not there.
if not exist "%SCILIB%" call "%ROOT%\src\external\scintilla\build.bat"

rem Remembered playback and reading positions live in a sqlite database.
if not exist "%SQLLIB%" call "%ROOT%\src\external\sqlite\build.bat"

if not exist "%OBJROOT%" mkdir "%OBJROOT%"
if not exist "%OUTDIR%" mkdir "%OUTDIR%"

echo [build] !EXE! (mode: %MODE%)

if "%1"=="--clean" (
    echo [clean] removing %OBJROOT%
    rd /s /q "%OBJROOT%"
    if not exist "%OBJROOT%" mkdir "%OBJROOT%"
)

call "%ROOT%\vcvars.bat"
if errorlevel 1 (
    echo [error] vcvars64.bat failed
    exit /b 1
)

rem The newest header in src\app makes every older .obj stale, so a header change
rem rebuilds the affected units. PowerShell compares LastWriteTime: `dir /b /o-d`
rem does not sort across separate file arguments.
set STALE_LIST=%OBJROOT%\stale_sources.txt

powershell -NoProfile -Command "$app='%APPSRC%'; $objroot='%OBJROOT%'; $notests=%NOTESTS%; $hdr=Get-ChildItem -Path $app -Recurse -Filter '*.h' | Sort-Object LastWriteTime -Descending | Select-Object -First 1; foreach ($f in Get-ChildItem -Path $app -Recurse -Filter '*.c') { $rel=$f.FullName.Substring($app.Length+1); if ($notests -and $rel.StartsWith('tests\')) { continue }; $obj=Join-Path $objroot ($rel -replace '\.c$','.obj'); $ot=$null; if (Test-Path -LiteralPath $obj) { $ot=(Get-Item -LiteralPath $obj).LastWriteTime } $newest=$f.LastWriteTime; if ($hdr -and $hdr.LastWriteTime -gt $newest) { $newest=$hdr.LastWriteTime }; if (-not $ot -or $newest -gt $ot) { Write-Output $f.FullName } }" > "%STALE_LIST%"
if errorlevel 1 (
    echo [error] staleness scan failed
    exit /b 1
)

rem FFmpeg is never linked: only its headers are read. include-dyn is NOT on the
rem path - its headers share the real ones' names and are included by path.
set FFINCLUDE=/I"%FF%\include"

if %DBG% equ 1 (
    set CLFLAGS=/nologo /W3 /TC /c /Zi /utf-8 /D_CRT_SECURE_NO_WARNINGS /MTd /D_DEBUG !FFINCLUDE!
    set LINKOPT=
) else (
    rem Full optimization: /O2 plus every individual switch it covers, and /GL
    rem (whole-program optimization), which the link step completes with /LTCG.
    set CLFLAGS=/nologo /W3 /TC /c /O2 /Oi /Ob2 /Ot /Oy /GL /Zi /utf-8 /D_CRT_SECURE_NO_WARNINGS !FFINCLUDE!
    set LINKOPT=/LTCG /OPT:REF /OPT:ICF
)
rem --dist has no self-test suite: it compiles away and its sources are skipped below.
if %NOTESTS% equ 1 set CLFLAGS=!CLFLAGS! /DWITHOUT_TESTS
set SRCCOUNT=0
set OBJLIST=
set COMPILED=0
set COMPILE_ERRORS=0

rem First pass: create the obj directories and collect the obj list.
for /r "%APPSRC%" %%F in (*.c) do (
    set SRC=%%F
    set REL=!SRC:%APPSRC%=!
    if "!REL:~0,1!"=="\" set REL=!REL:~1!
    set SKIP=0
    if %NOTESTS% equ 1 if "!REL:~0,6!"=="tests\" set SKIP=1
    if !SKIP! equ 0 (
        set OBJ=!OBJROOT!\!REL!
        for %%O in ("!OBJ!") do (
            set OBJNAME=%%~nO
            set OBJDIR=%%~dpO
            set OBJ=!OBJDIR!!OBJNAME!.obj
        )
        if not exist "!OBJDIR!" mkdir "!OBJDIR!"
        set OBJLIST=!OBJLIST! "!OBJ!"
        set /a SRCCOUNT+=1
    )
)

rem Second pass: compile only the stale translation units.
for /f "usebackq delims=" %%F in ("%STALE_LIST%") do (
    set SRC=%%F
    set REL=!SRC:%APPSRC%=!
    if "!REL:~0,1!"=="\" set REL=!REL:~1!
    set OBJ=!OBJROOT!\!REL!
    for %%O in ("!OBJ!") do (
        set OBJNAME=%%~nO
        set OBJDIR=%%~dpO
        set OBJ=!OBJDIR!!OBJNAME!.obj
    )
    if not exist "!OBJDIR!" mkdir "!OBJDIR!"

    rem echo [compile] !REL!
    for %%N in ("!OBJ!") do set PDB=%%~dpN%%~nN.pdb
    cl %CLFLAGS% /Fd"!PDB!" "!SRC!" /Fo"!OBJ!"
    if errorlevel 1 (
        echo [error] compiling !REL!
        set /a COMPILE_ERRORS+=1
    ) else (
        set /a COMPILED+=1
    )
)
rem Exit code is recorded outside the loop: `exit /b` from inside a FOR body
rem does not reliably propagate to the caller.
if !COMPILE_ERRORS! neq 0 (
    echo [error] build aborted: !COMPILE_ERRORS! translation unit^(s^) failed to compile
    exit /b 1
)

if !SRCCOUNT! equ 0 (
    echo [error] no sources found under %APPSRC%
    exit /b 1
)
if !COMPILED! equ 0 echo [skip] all !SRCCOUNT! translation unit^(s^) up to date


rem ---------------------------------------------------------------------------
rem Icons: rebuild the generator when its source is newer, regenerate the .ico files
rem when they lag, then compile src\app\res.rc into the mode's object directory as
rem res.res for the link step.
rem ---------------------------------------------------------------------------
set TOOLSRC=%ROOT%\src\tools\icon-generator
set TOOLBIN=%ROOT%\tools\icon-generator\icon-generator.exe
set ICONDIR=%ROOT%\tools\icon-generator\icons
set RESFILE=%OBJROOT%\res.res
set ICONFLAGS=%OBJROOT%\icon_flags.txt

if not exist "%ICONDIR%" mkdir "%ICONDIR%"

rem Prints which of "tool", "icons", "res" is stale.
powershell -NoProfile -Command "$src='%TOOLSRC%'; $exe='%TOOLBIN%'; $ico='%ICONDIR%'; $rc='%APPSRC%\res.rc'; $res='%RESFILE%'; $c=Get-ChildItem $src -Filter '*.c' | Sort-Object LastWriteTime -Descending | Select-Object -First 1; if (-not (Test-Path $exe) -or (Get-Item $exe).LastWriteTime -lt $c.LastWriteTime) { 'tool' }; $icons=Get-ChildItem $ico -Filter '*.ico' -ErrorAction SilentlyContinue; if (-not $icons) { 'icons' } elseif ((Test-Path $exe) -and (Get-Item $exe).LastWriteTime -gt ($icons | Sort-Object LastWriteTime | Select-Object -First 1).LastWriteTime) { 'icons' }; if (-not (Test-Path $res)) { 'res' } else { $newest=(Get-Item $rc).LastWriteTime; foreach ($i in $icons) { if ($i.LastWriteTime -gt $newest) { $newest=$i.LastWriteTime } }; if ((Get-Item $res).LastWriteTime -lt $newest) { 'res' } }" > "%ICONFLAGS%"
if errorlevel 1 (
    echo [error] icon staleness scan failed
    exit /b 1
)

set NEED_TOOL=0
set NEED_ICONS=0
set NEED_RES=0
for /f "usebackq delims=" %%A in ("%ICONFLAGS%") do (
    if "%%A"=="tool" set NEED_TOOL=1
    if "%%A"=="icons" set NEED_ICONS=1
    if "%%A"=="res" set NEED_RES=1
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
if %NEED_RES% equ 1 (
    echo [resources] src\app\res.rc -^> res.res
    rem res.rc names its icons relative to the root, so rc runs from the root
    pushd "%ROOT%"
    rc /nologo /Fo"!RESFILE!" "src\app\res.rc"
    set RCERR=!errorlevel!
    popd
    if !RCERR! equ 1 (
        echo [error] resource compilation failed
        exit /b 1
    )
)

rem ---------------------------------------------------------------------------
rem link (always: it is fast and keeps the .pdb current). The exe is
rem GUI-subsystem, so it opens no console window of its own.
rem ---------------------------------------------------------------------------
echo [link] !EXE! ^(from !SRCCOUNT! translation unit^(s^)^)
rem The pre-built libpng/zlib/libjpeg-turbo .libs name the static release CRT,
rem scintilla.lib the dynamic one; the debug binary uses the static debug CRT, so
rem those defaultlibs are ignored to keep a single CRT (silences LNK4098).
set LINKNODEFAULT=
if %DBG% equ 1 set LINKNODEFAULT=/NODEFAULTLIB:LIBCMT /NODEFAULTLIB:MSVCRT
set LINKCRT=
if %DBG% equ 1 set LINKCRT=/MTd
cl /nologo /W3 /Zi !LINKCRT! /Fe"!EXE!" !OBJLIST! "!RESFILE!" ^
   /link /DEBUG /INCREMENTAL:NO /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup !LINKOPT! !LINKNODEFAULT! ^
   user32.lib gdi32.lib kernel32.lib shell32.lib ole32.lib comdlg32.lib comctl32.lib uxtheme.lib hid.lib ^
   imm32.lib oleaut32.lib advapi32.lib uuid.lib ^
   "%PNGLIB%\libpng.lib" "%PNGLIB%\zlib.lib" ^
   "%JPEGLIB%\jpeg-static.lib" ^
   "%SCILIB%" ^
   "%SQLLIB%"
if errorlevel 1 (
    echo [error] link failed
    exit /b 1
)

rem ---------------------------------------------------------------------------
rem runtime DLLs: the app LoadLibrary()s them lazily, from the executable's own
rem directory. A dist build ships only the five modules ffmpeg_require() loads
rem (src\app\ffmpeg.c); the others - avfilter, avdevice - are needed by
rem ffmpeg.exe, which only the self-test suite runs, so it is not part of a
rem dist build.
rem ---------------------------------------------------------------------------
if %NOTESTS% equ 1 (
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
