@echo off
rem ---------------------------------------------------------------------------
rem build.bat - build a static scintilla.lib for the MSVC x64 toolchain
rem
rem   Usage:  src\external\scintilla\build.bat
rem           src\external\scintilla\build.bat --clean
rem
rem Scintilla is C++ (cl compiles it with /TP); the public API is plain C
rem (include\Scintilla.h: SCI_* message constants, SciFnDirect,
rem Scintilla_RegisterClasses / Scintilla_ReleaseResources), so the viewer
rem drives it through a GDI window of class "Scintilla".
rem
rem Layout produced (per the project structure):
rem   src\external\scintilla\include\   Scintilla.h, ScintillaTypes.h, ...
rem   src\external\scintilla\lib\       scintilla.lib   (static, x64)
rem   build\external\scintilla\         object files + scintilla.pdb
rem
rem Rendering technology: the default is GDI (SurfaceGDI). The DirectWrite
rem surfaces are compiled in but only reachable with SCI_SETTECHNOLOGY, and
rem d2d1.dll/dwrite.dll are LoadLibrary'ed lazily - no extra link libs.
rem
rem Linking scintilla.lib needs: kernel32.lib user32.lib gdi32.lib imm32.lib
rem ole32.lib oleaut32.lib advapi32.lib
rem ---------------------------------------------------------------------------

setlocal enabledelayedexpansion

rem Project root = three levels up from src\external\scintilla
set ROOT=%~dp0..\..\..
for %%i in ("%ROOT%") do set ROOT=%%~fi

set SRC=%ROOT%\src\external\scintilla\src
set CORE=%SRC%\src
set WIN32=%SRC%\win32
set INC=%ROOT%\src\external\scintilla\include
set LBDIR=%ROOT%\src\external\scintilla\lib
set OBJ=%ROOT%\build\external\scintilla

if not exist "%INC%" mkdir "%INC%"
if not exist "%LBDIR%" mkdir "%LBDIR%"
if not exist "%OBJ%" mkdir "%OBJ%"

if "%1"=="--clean" (
    echo [clean] removing %OBJ%
    rd /s /q "%OBJ%"
    if not exist "%OBJ%" mkdir "%OBJ%"
)

rem Public headers the viewer includes.
copy /y "%SRC%\include\Scintilla.h"           "%INC%\Scintilla.h"           >nul
copy /y "%SRC%\include\Sci_Position.h"        "%INC%\Sci_Position.h"        >nul
copy /y "%SRC%\include\ScintillaTypes.h"      "%INC%\ScintillaTypes.h"      >nul
copy /y "%SRC%\include\ScintillaMessages.h"   "%INC%\ScintillaMessages.h"   >nul
copy /y "%SRC%\include\ScintillaStructures.h" "%INC%\ScintillaStructures.h" >nul
copy /y "%SRC%\include\ScintillaCall.h"       "%INC%\ScintillaCall.h"       >nul
copy /y "%SRC%\include\ILexer.h"              "%INC%\ILexer.h"              >nul
copy /y "%SRC%\include\ILoader.h"             "%INC%\ILoader.h"             >nul
copy /y "%SRC%\include\ScintillaWidget.h"     "%INC%\ScintillaWidget.h"     >nul

call D:\vs2022\ide\VC\Auxiliary\Build\vcvars64.bat >nul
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

set CXXFLAGS=/nologo /W3 /TP /MP /EHsc /std:c++17 /utf-8 /O2 /Zi /c /D_CRT_SECURE_NO_WARNINGS /I"%INC%" /I"%CORE%" /I"%WIN32%"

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

lib /nologo /OUT:"%LBDIR%\scintilla.lib" !OBJS!
if errorlevel 1 (
    echo [error] scintilla.lib bundling failed
    exit /b 1
)
echo [ok] %LBDIR%\scintilla.lib

echo [done] static scintilla built for MSVC x64
exit /b 0
