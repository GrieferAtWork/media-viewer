@echo off
rem ---------------------------------------------------------------------------
rem build.bat - build static libjbig-d.lib / libjbig-r.lib for the MSVC x64 toolchain
rem
rem   Usage:  src\external\libjbig\build.bat              -> lib\libjbig-d.lib
rem           src\external\libjbig\build.bat --release    -> lib\libjbig-r.lib
rem           src\external\libjbig\build.bat --clean      wipe the object directory
rem
rem JBIG-KIT is C. The library is the codec itself: jbig.c plus the static
rem tables in jbig_tab.c. The command-line tools (pbmtools\pbmtojbg.c,
rem pbmtools\jbgtopbm.c) and the codec test harness (libjbig\tstcodec.c) are
rem not part of the library; tstcodec.c is compiled only with -DTEST_CODEC,
rem which also exposes the arithmetic-coder internals.
rem
rem Layout produced (per the project structure):
rem   src\external\libjbig\include\   jbig.h
rem   src\external\libjbig\lib\       libjbig-d.lib, libjbig-r.lib (static, x64)
rem   build\external\libjbig-d\       object files + libjbig.pdb (debug variant)
rem   build\external\libjbig-r\       object files + libjbig.pdb (release variant)
rem
rem jbig.h switches its prototypes to __declspec(dllimport) when _MT and _DLL
rem are set (the MSVC default) and _LIB is not defined. _LIB is passed here so
rem the prototypes stay plain: the library is linked statically.
rem
rem Linking libjbig-d.lib / libjbig-r.lib needs: the CRT only.
rem ---------------------------------------------------------------------------

setlocal enabledelayedexpansion

rem Project root = three levels up from src\external\libjbig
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

set SRC=%ROOT%\src\external\libjbig\src\libjbig
set INC=%ROOT%\src\external\libjbig\include
set LBDIR=%ROOT%\src\external\libjbig\lib
set OBJ=%ROOT%\build\external\libjbig-%VAR%
set OUTLIB=%LBDIR%\libjbig-%VAR%.lib

if not exist "%INC%" mkdir "%INC%"
if not exist "%LBDIR%" mkdir "%LBDIR%"
if not exist "%OBJ%" mkdir "%OBJ%"

if "%1"=="--clean" (
    echo [clean] removing %OBJ%
    rd /s /q "%OBJ%"
    if not exist "%OBJ%" mkdir "%OBJ%"
)

call "%ROOT%\src\external\flagstamp.bat" "%OBJ%" "%MODEFLAGS% %VARIANTFLAGS%"

rem The single public header sits flat in include\; internal use of jbig.h by
rem the two units goes through the /I on the source directory.
powershell -NoProfile -Command "$src='%SRC%\jbig.h'; $dst=Join-Path '%INC%' 'jbig.h'; if (-not (Test-Path -LiteralPath $dst) -or (Get-Content -Raw $src) -ne (Get-Content -Raw $dst)) { Copy-Item -LiteralPath $src -Destination $dst -Force }"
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
rem Sources: the codec and its tables.
rem A response file feeds them both to cl in one parallel (/MP) pass.
rem ---------------------------------------------------------------------------
set SRCLIST=%OBJ%\sources.txt
(
    echo "%SRC%\jbig.c"
    echo "%SRC%\jbig_tab.c"
) > "%SRCLIST%"

rem Keep only the units whose .obj is missing or older than its source or the
rem header.
set STALELIST=%OBJ%\stale_sources.txt
powershell -NoProfile -Command "$obj='%OBJ%'; foreach ($line in Get-Content '%SRCLIST%') { $src=$line.Trim([char]34); if (-not $src) { continue }; $o=Join-Path $obj ((Get-Item $src).BaseName + '.obj'); $ot=$null; if (Test-Path -LiteralPath $o) { $ot=(Get-Item -LiteralPath $o).LastWriteTime }; $newest=(Get-Item $src).LastWriteTime; $hdr=(Get-Item '%SRC%\jbig.h').LastWriteTime; if ($hdr -gt $newest) { $newest=$hdr }; if (-not $ot -or $newest -gt $ot) { Write-Output $src } }" > "%STALELIST%"
if errorlevel 1 (
    echo [error] staleness scan failed
    exit /b 1
)

set SRCCOUNT=0
for /f "usebackq delims=" %%A in ("%SRCLIST%") do set /a SRCCOUNT+=1
set STALECOUNT=0
for /f "usebackq delims=" %%A in ("%STALELIST%") do set /a STALECOUNT+=1

set CFLAGS=/nologo /W3 /TC /MP %MODEFLAGS% %VARIANTFLAGS% /Zi /c /D_CRT_SECURE_NO_WARNINGS /DWIN32 /D_LIB /I"%SRC%"

if %STALECOUNT% equ 0 (
    echo [skip] all %SRCCOUNT% libjbig translation units up to date
) else (
    echo [compile] %STALECOUNT% of %SRCCOUNT% translation units
    cd /d "%OBJ%"
    cl %CFLAGS% /Fd"%OBJ%\libjbig.pdb" @stale_sources.txt
    set CLERR=!errorlevel!
    cd /d "%ROOT%"
    if !CLERR! neq 0 (
        echo [error] libjbig compile failed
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

if exist "%LBDIR%\libjbig.lib" del "%LBDIR%\libjbig.lib" >nul
lib /nologo /OUT:"%OUTLIB%" !OBJS!
if errorlevel 1 (
    echo [error] !OUTLIB! bundling failed
    exit /b 1
)
echo [ok] %OUTLIB%

echo [done] static libjbig built for MSVC x64
exit /b 0
