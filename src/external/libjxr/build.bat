@echo off
rem ---------------------------------------------------------------------------
rem build.bat - build static libjxr-d.lib / libjxr-r.lib (JPEG XR "Porting Kit") for the
rem MSVC x64 toolchain
rem
rem   Usage:  src\external\libjxr\build.bat               -> lib\libjxr-d.lib
rem           src\external\libjxr\build.bat --release     -> lib\libjxr-r.lib
rem           src\external\libjxr\build.bat --clean       wipe the object directory
rem
rem jxrlib is C. The viewer only reads JPEG XR, so the library holds the
rem decoder (src\image\decode) and the shared bit/transform/prediction code
rem (src\image\sys), plus the glue layer that opens streams and dispatches by
rem file extension (src\jxrgluelib). The encoder units (src\image\encode) are
rem compiled as well: PKCodecFactory_CreateCodec() in the glue references
rem PKImageEncode_Create_WMP(), so the symbol has to exist.
rem
rem Layout produced (per the project structure):
rem   src\external\libjxr\include\   JXRGlue.h, JXRMeta.h, windowsmediaphoto.h, ...
rem   src\external\libjxr\lib\       libjxr-d.lib, libjxr-r.lib (static, x64)
rem   build\external\libjxr-d\       object files + libjxr.pdb (debug variant)
rem   build\external\libjxr-r\       object files + libjxr.pdb (release variant)
rem
rem The upstream Makefile builds with -D__ANSI__ -DDISABLE_PERF_MEASUREMENT.
rem __ANSI__ selects the plain-stdio stream layer and the generic (non-SSE2)
rem platform layer; DISABLE_PERF_MEASUREMENT drops perfTimerANSI.c's body.
rem WIN32 is set so strcodec.h takes the x86 path; _WIN64 is set by the
rem compiler, which keeps the SSE2-only optimizations out of the build.
rem
rem Linking libjxr-d.lib / libjxr-r.lib needs: kernel32.lib (plus the CRT).
rem ---------------------------------------------------------------------------

setlocal enabledelayedexpansion

rem Project root = three levels up from src\external\libjxr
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

set SRC=%ROOT%\src\external\libjxr\src
set SYS=%SRC%\image\sys
set DEC=%SRC%\image\decode
set ENC=%SRC%\image\encode
set GLUE=%SRC%\jxrgluelib
set COMMON=%SRC%\common\include
set INC=%ROOT%\src\external\libjxr\include
set LBDIR=%ROOT%\src\external\libjxr\lib
set OBJ=%ROOT%\build\external\libjxr-%VAR%
set OUTLIB=%LBDIR%\libjxr-%VAR%.lib

if not exist "%INC%" mkdir "%INC%"
if not exist "%LBDIR%" mkdir "%LBDIR%"
if not exist "%OBJ%" mkdir "%OBJ%"

if "%1"=="--clean" (
    echo [clean] removing %OBJ%
    rd /s /q "%OBJ%"
    if not exist "%OBJ%" mkdir "%OBJ%"
)

call "%ROOT%\src\external\flagstamp.bat" "%OBJ%" "%MODEFLAGS% %VARIANTFLAGS%"

rem Public headers for the C side: the glue API (PKCodecFactory / PKImageDecode)
rem and everything it pulls in. They sit flat in include\; the copies include
rem each other as <name.h>, which is rewritten below into relative form.
copy /y "%GLUE%\JXRGlue.h"             "%INC%\JXRGlue.h"             >nul
copy /y "%GLUE%\JXRMeta.h"            "%INC%\JXRMeta.h"            >nul
copy /y "%SYS%\windowsmediaphoto.h"   "%INC%\windowsmediaphoto.h"   >nul
copy /y "%COMMON%\guiddef.h"          "%INC%\guiddef.h"            >nul
copy /y "%COMMON%\wmsal.h"            "%INC%\wmsal.h"              >nul
copy /y "%COMMON%\wmspecstring.h"     "%INC%\wmspecstring.h"        >nul
copy /y "%COMMON%\wmspecstrings_adt.h"   "%INC%\wmspecstrings_adt.h"   >nul
copy /y "%COMMON%\wmspecstrings_strict.h" "%INC%\wmspecstrings_strict.h" >nul
copy /y "%COMMON%\wmspecstrings_undef.h"  "%INC%\wmspecstrings_undef.h"  >nul

rem ---------------------------------------------------------------------------
rem The copied headers include each other as <JXRMeta.h>, <wmspecstring.h>, ...,
rem which only resolves when include\ is on the compiler's search path. The
rem relativizer turns those into paths relative to the header that contains them,
rem so the headers can be included without any -I.
rem ---------------------------------------------------------------------------
call "%ROOT%\src\tools\include-relativizer\build.bat"
if errorlevel 1 (
    echo [error] include-relativizer build failed
    exit /b 1
)

set RELFILES=
for %%F in ("%INC%\*.h") do set RELFILES=!RELFILES! "%%F"
"%ROOT%\tools\include-relativizer\include-relativizer.exe" -I"%INC%" %RELFILES%
if errorlevel 1 (
    echo [error] include relativization failed
    exit /b 1
)

call "%ROOT%\vcvars.bat"
if errorlevel 1 (
    echo [error] vcvars64.bat failed
    exit /b 1
)

rem ---------------------------------------------------------------------------
rem Sources: sys + decode + encode + glue.
rem A response file feeds them all to cl in one parallel (/MP) pass.
rem ---------------------------------------------------------------------------
set SRCLIST=%OBJ%\sources.txt
(
    echo "%SYS%\adapthuff.c"
    echo "%SYS%\image.c"
    echo "%SYS%\strcodec.c"
    echo "%SYS%\strPredQuant.c"
    echo "%SYS%\strTransform.c"
    echo "%SYS%\perfTimerANSI.c"
    echo "%DEC%\decode.c"
    echo "%DEC%\postprocess.c"
    echo "%DEC%\segdec.c"
    echo "%DEC%\strdec.c"
    echo "%DEC%\strdec_x86.c"
    echo "%DEC%\strInvTransform.c"
    echo "%DEC%\strPredQuantDec.c"
    echo "%DEC%\JXRTranscode.c"
    echo "%ENC%\encode.c"
    echo "%ENC%\segenc.c"
    echo "%ENC%\strenc.c"
    echo "%ENC%\strFwdTransform.c"
    echo "%ENC%\strPredQuantEnc.c"
    echo "%GLUE%\JXRGlue.c"
    echo "%GLUE%\JXRGluePFC.c"
    echo "%GLUE%\JXRGlueJxr.c"
    echo "%GLUE%\JXRMeta.c"
) > "%SRCLIST%"

rem Keep only the units whose .obj is missing or older than its source or the
rem newest header anywhere in the library.
set STALELIST=%OBJ%\stale_sources.txt
powershell -NoProfile -Command "$obj='%OBJ%'; $hdr=Get-ChildItem -Path @('%SYS%','%DEC','%ENC','%GLUE','%COMMON','%SRC%\image\x86') -Recurse -Filter '*.h' | Sort-Object LastWriteTime -Descending | Select-Object -First 1; foreach ($line in Get-Content '%SRCLIST%') { $src=$line.Trim([char]34); if (-not $src) { continue }; $o=Join-Path $obj ((Get-Item $src).BaseName + '.obj'); $ot=$null; if (Test-Path -LiteralPath $o) { $ot=(Get-Item -LiteralPath $o).LastWriteTime }; $newest=(Get-Item $src).LastWriteTime; if ($hdr -and $hdr.LastWriteTime -gt $newest) { $newest=$hdr.LastWriteTime }; if (-not $ot -or $newest -gt $ot) { Write-Output $src } }" > "%STALELIST%"
if errorlevel 1 (
    echo [error] staleness scan failed
    exit /b 1
)

set SRCCOUNT=0
for /f "usebackq delims=" %%A in ("%SRCLIST%") do set /a SRCCOUNT+=1
set STALECOUNT=0
for /f "usebackq delims=" %%A in ("%STALELIST%") do set /a STALECOUNT+=1

rem /MTd predefines _DEBUG, which turns on the library's Report() tracing: every
rem failed Call() inside jxrlib prints "FAILED: <code>=<expression>" plus a source
rem line to stderr. The app reports decode errors itself, so _DEBUG is removed.
set CFLAGS=/nologo /W3 /TC /MP %MODEFLAGS% %VARIANTFLAGS% /Zi /c /D_CRT_SECURE_NO_WARNINGS /DWIN32 /DDISABLE_PERF_MEASUREMENT /U_DEBUG /I"%SRC%" /I"%SYS%" /I"%DEC%" /I"%GLUE%" /I"%COMMON%"

if %STALECOUNT% equ 0 (
    echo [skip] all %SRCCOUNT% libjxr translation units up to date
) else (
    echo [compile] %STALECOUNT% of %SRCCOUNT% translation units
    cd /d "%OBJ%"
    cl %CFLAGS% /Fd"%OBJ%\libjxr.pdb" @stale_sources.txt
    set CLERR=!errorlevel!
    cd /d "%ROOT%"
    if !CLERR! neq 0 (
        echo [error] libjxr compile failed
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

if exist "%LBDIR%\libjxr.lib" del "%LBDIR%\libjxr.lib" >nul
lib /nologo /OUT:"%OUTLIB%" !OBJS!
if errorlevel 1 (
    echo [error] !OUTLIB! bundling failed
    exit /b 1
)
echo [ok] %OUTLIB%

echo [done] static libjxr built for MSVC x64
exit /b 0
