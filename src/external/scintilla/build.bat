@echo off
rem ---------------------------------------------------------------------------
rem build.bat - build static scintilla-d.lib / scintilla-r.lib for the MSVC x64 toolchain
rem
rem   Usage:  src\external\scintilla\build.bat              -> lib\scintilla-d.lib
rem           src\external\scintilla\build.bat --release    -> lib\scintilla-r.lib
rem           src\external\scintilla\build.bat --clean      wipe the object directory
rem
rem Scintilla is C++ (cl compiles it with /TP); the public API is plain C
rem (include\Scintilla.h: SCI_* message constants, SciFnDirect,
rem Scintilla_RegisterClasses / Scintilla_ReleaseResources), so the viewer
rem drives it through a GDI window of class "Scintilla".
rem
rem Layout produced (per the project structure):
rem   src\external\scintilla\include\   Scintilla.h, Sci_Position.h (C-usable)
rem   src\external\scintilla\lib\       scintilla-d.lib, scintilla-r.lib (static, x64)
rem   build\external\scintilla-d\       object files + scintilla.pdb (debug variant)
rem   build\external\scintilla-r\       object files + scintilla.pdb (release variant)
rem
rem Rendering technology: the default is GDI (SurfaceGDI). The DirectWrite
rem surfaces are compiled in but only reachable with SCI_SETTECHNOLOGY, and
rem d2d1.dll/dwrite.dll are LoadLibrary'ed lazily - no extra link libs.
rem
rem Linking scintilla-d.lib / scintilla-r.lib needs: kernel32.lib user32.lib gdi32.lib imm32.lib
rem ole32.lib oleaut32.lib advapi32.lib
rem ---------------------------------------------------------------------------

setlocal enabledelayedexpansion

rem Project root = three levels up from src\external\scintilla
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

set SRC=%ROOT%\src\external\scintilla\src
set CORE=%SRC%\src
set WIN32=%SRC%\win32
set INC=%ROOT%\src\external\scintilla\include
set LBDIR=%ROOT%\src\external\scintilla\lib
set OBJ=%ROOT%\build\external\scintilla-%VAR%
set OUTLIB=%LBDIR%\scintilla-%VAR%.lib

if not exist "%INC%" mkdir "%INC%"
if not exist "%LBDIR%" mkdir "%LBDIR%"
if not exist "%OBJ%" mkdir "%OBJ%"

if "%1"=="--clean" (
    echo [clean] removing %OBJ%
    rd /s /q "%OBJ%"
    if not exist "%OBJ%" mkdir "%OBJ%"
)

call "%ROOT%\src\external\flagstamp.bat" "%OBJ%" "%MODEFLAGS% %VARIANTFLAGS%"

rem Public headers for the C side. Scintilla.h is self-contained C (SCI_* ids,
rem Sci_* structures, SciFnDirect, register/release); Sci_Position.h holds its
rem integer types. Everything else in src\include is C++ (namespaces, classes)
rem and is useless - and confusing - for a C program, so it is not copied and
rem any leftover copy from an earlier run is removed.
copy /y "%SRC%\include\Scintilla.h"    "%INC%\Scintilla.h"    >nul
copy /y "%SRC%\include\Sci_Position.h" "%INC%\Sci_Position.h" >nul
for %%F in (ScintillaTypes.h ScintillaMessages.h ScintillaStructures.h ScintillaCall.h ILexer.h ILoader.h ScintillaWidget.h) do (
    if exist "%INC%\%%F" del "%INC%\%%F" >nul
)

call "%ROOT%\vcvars.bat"
if errorlevel 1 (
    echo [error] vcvars64.bat failed
    exit /b 1
)

rem ---------------------------------------------------------------------------
rem Sources: engine (src\src) + Win32/GDI platform layer (win32).
rem A response file feeds them all to cl in one parallel (/MP) pass.
rem ---------------------------------------------------------------------------
set SRCLIST=%OBJ%\sources.txt
(
    echo "%CORE%\AutoComplete.cxx"
    echo "%CORE%\CallTip.cxx"
    echo "%CORE%\CaseConvert.cxx"
    echo "%CORE%\CaseFolder.cxx"
    echo "%CORE%\CellBuffer.cxx"
    echo "%CORE%\ChangeHistory.cxx"
    echo "%CORE%\CharacterCategoryMap.cxx"
    echo "%CORE%\CharacterType.cxx"
    echo "%CORE%\CharClassify.cxx"
    echo "%CORE%\ContractionState.cxx"
    echo "%CORE%\DBCS.cxx"
    echo "%CORE%\Decoration.cxx"
    echo "%CORE%\Document.cxx"
    echo "%CORE%\EditModel.cxx"
    echo "%CORE%\Editor.cxx"
    echo "%CORE%\EditView.cxx"
    echo "%CORE%\Geometry.cxx"
    echo "%CORE%\Indicator.cxx"
    echo "%CORE%\KeyMap.cxx"
    echo "%CORE%\LineMarker.cxx"
    echo "%CORE%\MarginView.cxx"
    echo "%CORE%\PerLine.cxx"
    echo "%CORE%\PositionCache.cxx"
    echo "%CORE%\RESearch.cxx"
    echo "%CORE%\RunStyles.cxx"
    echo "%CORE%\ScintillaBase.cxx"
    echo "%CORE%\Selection.cxx"
    echo "%CORE%\Style.cxx"
    echo "%CORE%\UndoHistory.cxx"
    echo "%CORE%\UniConversion.cxx"
    echo "%CORE%\UniqueString.cxx"
    echo "%CORE%\ViewStyle.cxx"
    echo "%CORE%\XPM.cxx"
    echo "%WIN32%\HanjaDic.cxx"
    echo "%WIN32%\ListBox.cxx"
    echo "%WIN32%\PlatWin.cxx"
    echo "%WIN32%\ScintillaWin.cxx"
    echo "%WIN32%\SurfaceGDI.cxx"
    echo "%WIN32%\SurfaceD2D.cxx"
) > "%SRCLIST%"

rem Keep only the units whose .obj is missing or older than its source or the
rem newest header anywhere in the library.
set STALELIST=%OBJ%\stale_sources.txt
powershell -NoProfile -Command "$obj='%OBJ%'; $hdr=Get-ChildItem -Path @('%SRC%\include','%CORE%','%WIN32%') -Recurse -Filter '*.h' | Sort-Object LastWriteTime -Descending | Select-Object -First 1; foreach ($line in Get-Content '%SRCLIST%') { $src=$line.Trim([char]34); if (-not $src) { continue }; $o=Join-Path $obj ((Get-Item $src).BaseName + '.obj'); $ot=$null; if (Test-Path -LiteralPath $o) { $ot=(Get-Item -LiteralPath $o).LastWriteTime }; $newest=(Get-Item $src).LastWriteTime; if ($hdr -and $hdr.LastWriteTime -gt $newest) { $newest=$hdr.LastWriteTime }; if (-not $ot -or $newest -gt $ot) { Write-Output $src } }" > "%STALELIST%"
if errorlevel 1 (
    echo [error] staleness scan failed
    exit /b 1
)

set SRCCOUNT=0
for /f "usebackq delims=" %%A in ("%SRCLIST%") do set /a SRCCOUNT+=1
set STALECOUNT=0
for /f "usebackq delims=" %%A in ("%STALELIST%") do set /a STALECOUNT+=1

set CXXFLAGS=/nologo /W3 /TP /MP /EHsc /std:c++17 /utf-8 %MODEFLAGS% %VARIANTFLAGS% /Zi /c /D_CRT_SECURE_NO_WARNINGS /I"%SRC%\include" /I"%CORE%" /I"%WIN32%"

if %STALECOUNT% equ 0 (
    echo [skip] all %SRCCOUNT% scintilla translation units up to date
) else (
    echo [compile] %STALECOUNT% of %SRCCOUNT% translation units
    cd /d "%OBJ%"
    cl %CXXFLAGS% /Fd"%OBJ%\scintilla.pdb" @stale_sources.txt
    set CLERR=!errorlevel!
    cd /d "%ROOT%"
    if !CLERR! neq 0 (
        echo [error] scintilla compile failed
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

if exist "%LBDIR%\scintilla.lib" del "%LBDIR%\scintilla.lib" >nul
lib /nologo /OUT:"%OUTLIB%" !OBJS!
if errorlevel 1 (
    echo [error] !OUTLIB! bundling failed
    exit /b 1
)
echo [ok] %OUTLIB%

echo [done] static scintilla built for MSVC x64
exit /b 0
