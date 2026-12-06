@echo off
rem ===========================================================================
rem build.bat - build out\image-viewer.exe (MSVC x64, incremental)
rem
rem   build.bat              rebuild only sources whose .obj is missing/stale
rem   build.bat --clean      throw away build\app and rebuild everything
rem   build.bat --debug      build the debug-CRT variant (out\image-viewer-d.exe),
rem                          which validates the CRT heap on every allocation
rem
rem Layout produced (per AGENTS.md):
rem   build\app\<sub>\<name>.obj    object files
rem   build\app\res.res             command icons, compiled from src\app\res.rc
rem   tools\icon-generator\icons\*.ico   those icons, produced by icon-generator.exe
rem   out\image-viewer.exe          the viewer (also the self-test binary)
rem   out\image-viewer.pdb          debug info
rem   out\*.dll                   FFmpeg DLLs, copied for lazy LoadLibrary
rem ===========================================================================

setlocal enabledelayedexpansion

set ROOT=%~dp0
if "%ROOT:~-1%"=="\" set ROOT=%ROOT:~0,-1%

rem ---------------------------------------------------------------------------
rem flags: --clean, --debug
rem ---------------------------------------------------------------------------
set DBG=0
for %%A in (%*) do (
    if "%%A"=="--debug" set DBG=1
)

set APPSRC=%ROOT%\src\app
if %DBG% equ 1 (
    set OBJROOT=%ROOT%\build\app_d
    set EXE=%ROOT%\out\image-viewer-d.exe
) else (
    set OBJROOT=%ROOT%\build\app
    set EXE=%ROOT%\out\image-viewer.exe
)
set OUTDIR=%ROOT%\out
set PNGLIB=%ROOT%\src\external\libpng\lib
set JPEGLIB=%ROOT%\src\external\libjpeg-turbo\lib
set FF=%ROOT%\src\external\FFmpeg
set SCILIB=%ROOT%\src\external\scintilla\lib\scintilla.lib

rem The text pane needs Scintilla: build the static library if it is not there.
if not exist "%SCILIB%" call "%ROOT%\src\external\scintilla\build.bat"

if not exist "%OBJROOT%" mkdir "%OBJROOT%"
if not exist "%OUTDIR%" mkdir "%OUTDIR%"

if "%1"=="--clean" (
    echo [clean] removing %OBJROOT%
    rd /s /q "%OBJROOT%"
    if not exist "%OBJROOT%" mkdir "%OBJROOT%"
)

call D:\vs2022\ide\VC\Auxiliary\Build\vcvars64.bat >nul
if errorlevel 1 (
    echo [error] vcvars64.bat failed
    exit /b 1
)

rem ---------------------------------------------------------------------------
rem Newest header anywhere in src\app. Any .obj older than it is treated as
rem stale, so a header change forces the affected translation units to rebuild.
rem
rem NOTE: `dir /b /o-d a b c` does NOT sort across separate file arguments - it
rem lists each argument as its own group, in the order given. So the stale set
rem is computed by PowerShell, which compares real LastWriteTime values.
rem ---------------------------------------------------------------------------
set STALE_LIST=%OBJROOT%\stale_sources.txt

powershell -NoProfile -Command "$app='%APPSRC%'; $objroot='%OBJROOT%'; $hdr=Get-ChildItem -Path $app -Recurse -Filter '*.h' | Sort-Object LastWriteTime -Descending | Select-Object -First 1; foreach ($f in Get-ChildItem -Path $app -Recurse -Filter '*.c') { $rel=$f.FullName.Substring($app.Length+1); $obj=Join-Path $objroot ($rel -replace '\.c$','.obj'); $ot=$null; if (Test-Path -LiteralPath $obj) { $ot=(Get-Item -LiteralPath $obj).LastWriteTime } $newest=$f.LastWriteTime; if ($hdr -and $hdr.LastWriteTime -gt $newest) { $newest=$hdr.LastWriteTime }; if (-not $ot -or $newest -gt $ot) { Write-Output $f.FullName } }" > "%STALE_LIST%"
if errorlevel 1 (
    echo [error] staleness scan failed
    exit /b 1
)

set CLFLAGS=/nologo /W3 /TC /c /O2 /Zi /utf-8 /D_CRT_SECURE_NO_WARNINGS
if %DBG% equ 1 set CLFLAGS=/nologo /W3 /TC /c /Zi /utf-8 /D_CRT_SECURE_NO_WARNINGS /MTd /D_DEBUG
set SRCCOUNT=0
set OBJLIST=
set COMPILED=0
set COMPILE_ERRORS=0

rem First pass: make sure every obj directory exists and collect the obj list.
for /r "%APPSRC%" %%F in (*.c) do (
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
    set OBJLIST=!OBJLIST! "!OBJ!"
    set /a SRCCOUNT+=1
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
rem Icons: build the generator when its source is newer than the binary,
rem regenerate the .ico files when they lag behind it, and compile
rem src\app\res.rc into build\app\res.res (or build\app_d\res.res), which the
rem link step below embeds as ICON resources.
rem ---------------------------------------------------------------------------
set TOOLSRC=%ROOT%\src\tools\icon-generator
set TOOLBIN=%ROOT%\tools\icon-generator\icon-generator.exe
set ICONDIR=%ROOT%\tools\icon-generator\icons
set RESFILE=%OBJROOT%\res.res
set ICONFLAGS=%OBJROOT%\icon_flags.txt

if not exist "%ICONDIR%" mkdir "%ICONDIR%"

rem One PowerShell pass decides what is stale: "tool" (generator), "icons",
rem "res" (the compiled resource file vs. res.rc / the newest .ico).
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
rem link (always; it is fast and keeps .pdb up to date)
rem
rem The image viewer is a GUI-subsystem process: double-clicking it opens no
rem console window. The entry point is still the CRT's mainCRTStartup, which
rem calls main(argc, argv). In self-test mode main attaches the console of the
rem command prompt that started it (see util_attach_console in src/app/util.c),
rem so the harness output lands in that prompt and nothing else is created.
rem ---------------------------------------------------------------------------
echo [link] !EXE! ^(from !SRCCOUNT! translation unit^(s^)^)
rem The pre-built libpng/zlib/libjpeg-turbo .libs were built against the static
rem release CRT (they carry "/DEFAULTLIB:LIBCMT"), and scintilla.lib against the
rem dynamic one ("/DEFAULTLIB:MSVCRT"). The debug binary uses the static debug CRT
rem (/MTd -> LIBCMTD), so ignoring those defaultlibs keeps one CRT and silences
rem LNK4098.
set LINKNODEFAULT=
if %DBG% equ 1 set LINKNODEFAULT=/NODEFAULTLIB:LIBCMT /NODEFAULTLIB:MSVCRT
set LINKCRT=
if %DBG% equ 1 set LINKCRT=/MTd
cl /nologo /W3 /Zi !LINKCRT! /Fe"!EXE!" !OBJLIST! "!RESFILE!" ^
   /link /DEBUG /INCREMENTAL:NO /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup !LINKNODEFAULT! ^
   user32.lib gdi32.lib kernel32.lib shell32.lib ole32.lib comdlg32.lib uxtheme.lib hid.lib ^
   imm32.lib oleaut32.lib advapi32.lib ^
   "%PNGLIB%\libpng.lib" "%PNGLIB%\zlib.lib" ^
   "%JPEGLIB%\jpeg-static.lib" ^
   "%SCILIB%"
if errorlevel 1 (
    echo [error] link failed
    exit /b 1
)

rem ---------------------------------------------------------------------------
rem runtime DLLs the app LoadLibrary()s lazily
rem ---------------------------------------------------------------------------
for %%D in (avcodec avformat avutil swresample swscale) do (
    for /f "delims=" %%F in ('dir /b "%FF%\bin\%%D-*.dll" 2^>nul') do (
        copy /y "%FF%\bin\%%F" "%OUTDIR%\%%F" >nul
    )
)

echo [ok] built !EXE!
exit /b 0
