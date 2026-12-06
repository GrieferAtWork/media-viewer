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
set STB=%ROOT%\src\external\stb
set PNGINC=%ROOT%\src\external\libpng\include
set PNGLIB=%ROOT%\src\external\libpng\lib
set JPEGINC=%ROOT%\src\external\libjpeg-turbo\include
set JPEGLIB=%ROOT%\src\external\libjpeg-turbo\lib
set SVG=%ROOT%\src\external\nanosvg\src
set FF=%ROOT%\src\external\FFmpeg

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

set CLFLAGS=/nologo /W3 /TC /c /O2 /Zi /D_CRT_SECURE_NO_WARNINGS /I"%STB%" /I"%PNGINC%" /I"%JPEGINC%" /I"%SVG%"
if %DBG% equ 1 set CLFLAGS=/nologo /W3 /TC /c /Zi /D_CRT_SECURE_NO_WARNINGS /I"%STB%" /I"%PNGINC%" /I"%JPEGINC%" /I"%SVG%" /MTd /D_DEBUG
set SRCCOUNT=0
set OBJLIST=
set COMPILED=0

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

    echo [compile] !REL!
    for %%N in ("!OBJ!") do set PDB=%%~dpN%%~nN.pdb
    cl %CLFLAGS% /Fd"!PDB!" "!SRC!" /Fo"!OBJ!"
    if errorlevel 1 (
        echo [error] compiling !REL!
        exit /b 1
    )
    set /a COMPILED+=1
)
if errorlevel 1 (
    exit /b 1
)

if !SRCCOUNT! equ 0 (
    echo [error] no sources found under %APPSRC%
    exit /b 1
)
if !COMPILED! equ 0 echo [skip] all !SRCCOUNT! translation unit^(s^) up to date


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
rem release CRT (they carry "/DEFAULTLIB:LIBCMT"). The debug binary uses the
rem static debug CRT (/MTd -> LIBCMTD), so ignoring the release defaultlib keeps
rem one CRT and silences LNK4098.
set LINKNODEFAULT=
if %DBG% equ 1 set LINKNODEFAULT=/NODEFAULTLIB:LIBCMT
set LINKCRT=
if %DBG% equ 1 set LINKCRT=/MTd
cl /nologo /W3 /Zi !LINKCRT! /Fe"!EXE!" !OBJLIST! ^
   /link /DEBUG /INCREMENTAL:NO /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup !LINKNODEFAULT! ^
   user32.lib gdi32.lib kernel32.lib shell32.lib ole32.lib comdlg32.lib ^
   "%PNGLIB%\libpng.lib" "%PNGLIB%\zlib.lib" ^
   "%JPEGLIB%\jpeg-static.lib"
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
