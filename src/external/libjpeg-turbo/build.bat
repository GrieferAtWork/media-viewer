@echo off
rem ---------------------------------------------------------------------------
rem build.bat - build static libjpeg-d.lib / libjpeg-r.lib for the MSVC x64 toolchain
rem
rem   Usage:  src\external\libjpeg-turbo\build.bat              -> lib\libjpeg-d.lib
rem           src\external\libjpeg-turbo\build.bat --release    -> lib\libjpeg-r.lib
rem           src\external\libjpeg-turbo\build.bat --clean      wipe the object directory
rem
rem libjpeg-turbo 3.2.2 (src\external\libjpeg-turbo\src). The viewer talks to the
rem libjpeg API only (src\app\decoder\dec_jpeg.c and the JPEG fixtures in
rem src\app\tests\fixtures.c), so the TurboJPEG API library, the command-line
rem tools (cjpeg, djpeg, jpegtran, rdjpgcom, wrjpgcom) and the regression tests
rem are not compiled.
rem
rem Data precision: the core units (jcinit.c, jdmaster.c, jdtrans.c) call the
rem 12- and 16-bit entry points, so every wrapper unit libjpeg-turbo ships is
rem compiled: src\src\wrapper\*-8.c, *-12.c and *-16.c instantiate the shared
rem implementations in src\src for 8, 12 and 16 bits of sample precision. The
rem units that only the tools use (rd*.c, wr*.c) are left out; nothing in the
rem library references them.
rem
rem SIMD: WITH_SIMD = 1. The 27 x86-64 kernels in src\simd\x86_64 (SSE2 and AVX2)
rem are assembled with tools\nasm\nasm.exe (NASM) into win64 objects that are
rem bundled into libjpeg-<d|r>.lib; src\simd\jsimd.c dispatches to them and
rem src\simd\x86_64\jsimdcpu.asm reports which instruction sets the CPU supports.
rem The portable C implementations are compiled as well, so a CPU without SIMD
rem still works.
rem
rem jconfig.h, jconfigint.h and jversion.h are written outright; the shipped
rem *.h.in templates are not read. Their content is what CMake resolves to for
rem MSVC x64: libjpeg v6b API/ABI emulation, arithmetic coding on, SIMD on,
rem 64-bit size_t, __forceinline and __declspec(thread).
rem
rem Layout produced (per the project structure):
rem   src\external\libjpeg-turbo\include\   jpeglib.h, jconfig.h, jmorecfg.h, jerror.h
rem   src\external\libjpeg-turbo\lib\       libjpeg-d.lib, libjpeg-r.lib (static, x64)
rem   build\external\libjpeg-turbo-d\       object files + jpeg.pdb,
rem                                         jconfig.h, jconfigint.h, jversion.h,
rem                                         jsimdcfg.inc
rem   build\external\libjpeg-turbo-r\       the same, release variant
rem
rem Linking libjpeg-d.lib / libjpeg-r.lib needs: the CRT.
rem ---------------------------------------------------------------------------

setlocal enabledelayedexpansion

rem Project root = three levels up from src\external\libjpeg-turbo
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

set DIR=%ROOT%\src\external\libjpeg-turbo
set SRC=%DIR%\src\src
set SIMD=%DIR%\src\simd
set INC=%DIR%\include
set LBDIR=%DIR%\lib
set OBJ=%ROOT%\build\external\libjpeg-turbo-%VAR%
set OUTLIB=%LBDIR%\libjpeg-%VAR%.lib
set NASM=%ROOT%\tools\nasm\nasm.exe

if not exist "%INC%" mkdir "%INC%"
if not exist "%LBDIR%" mkdir "%LBDIR%"
if not exist "%OBJ%" mkdir "%OBJ%"

if "%1"=="--clean" (
    echo [clean] removing %OBJ%
    rd /s /q "%OBJ%"
    if not exist "%OBJ%" mkdir "%OBJ%"
)

call "%ROOT%\src\external\flagstamp.bat" "%OBJ%" "%MODEFLAGS% %VARIANTFLAGS%"

rem tools\nasm\nasm.exe is unpacked from tools\nasm\nasm.zip on first use.
if not exist "%NASM%" (
    call "%ROOT%\tools\nasm\setup.bat"
    if errorlevel 1 (
        echo [error] nasm setup failed
        exit /b 1
    )
)
if not exist "%NASM%" (
    echo [error] nasm not found: %NASM%
    exit /b 1
)

rem ---------------------------------------------------------------------------
rem Generated configuration headers. Delayed expansion is switched off for this
rem block so that the ^-escaped operators in the header text survive.
rem ---------------------------------------------------------------------------
setlocal disabledelayedexpansion

set HDR=%OBJ%\jconfig.h
echo /* Version ID for the JPEG library. */ > "%HDR%"
echo #define JPEG_LIB_VERSION  62 >> "%HDR%"
echo. >> "%HDR%"
echo /* libjpeg-turbo version */ >> "%HDR%"
echo #define LIBJPEG_TURBO_VERSION  3.2.2 >> "%HDR%"
echo. >> "%HDR%"
echo /* libjpeg-turbo version in integer form */ >> "%HDR%"
echo #define LIBJPEG_TURBO_VERSION_NUMBER  30202 >> "%HDR%"
echo. >> "%HDR%"
echo /* Support arithmetic encoding when using 8-bit samples */ >> "%HDR%"
echo #define C_ARITH_CODING_SUPPORTED 1 >> "%HDR%"
echo. >> "%HDR%"
echo /* Support arithmetic decoding when using 8-bit samples */ >> "%HDR%"
echo #define D_ARITH_CODING_SUPPORTED 1 >> "%HDR%"
echo. >> "%HDR%"
echo /* Support in-memory source/destination managers */ >> "%HDR%"
echo #define MEM_SRCDST_SUPPORTED  1 >> "%HDR%"
echo. >> "%HDR%"
echo /* Use accelerated SIMD routines when using 8-bit samples */ >> "%HDR%"
echo #define WITH_SIMD 1 >> "%HDR%"
echo. >> "%HDR%"
echo /* 12-bit precision is opt-in, so the libjpeg API still behaves as if it >> "%HDR%"
echo  * were built for 8-bit precision and JSAMPLE is still an 8-bit type. >> "%HDR%"
echo */ >> "%HDR%"
echo #ifndef BITS_IN_JSAMPLE >> "%HDR%"
echo #define BITS_IN_JSAMPLE  8 >> "%HDR%"
echo #endif >> "%HDR%"
echo. >> "%HDR%"
echo #ifdef _WIN32 >> "%HDR%"
echo. >> "%HDR%"
echo #undef RIGHT_SHIFT_IS_UNSIGNED >> "%HDR%"
echo. >> "%HDR%"
echo /* Define "boolean" as unsigned char, not int, per Windows custom */ >> "%HDR%"
echo #ifndef __RPCNDR_H__            /* don't conflict if rpcndr.h already read */ >> "%HDR%"
echo typedef unsigned char boolean; >> "%HDR%"
echo #endif >> "%HDR%"
echo #define HAVE_BOOLEAN            /* prevent jmorecfg.h from redefining it */ >> "%HDR%"
echo. >> "%HDR%"
echo /* Define "INT32" as int, not long, per Windows custom */ >> "%HDR%"
echo #ifndef _BASETSD_H_            /* don't conflict if basetsd.h already read */ >> "%HDR%"
echo #ifndef _BASETSD_H >> "%HDR%"
echo typedef short INT16; >> "%HDR%"
echo typedef signed int INT32; >> "%HDR%"
echo #endif >> "%HDR%"
echo #endif >> "%HDR%"
echo #define XMD_H                   /* prevent jmorecfg.h from redefining it */ >> "%HDR%"
echo. >> "%HDR%"
echo #else >> "%HDR%"
echo. >> "%HDR%"
echo /* Define if your (broken) compiler shifts signed values as if they were >> "%HDR%"
echo    unsigned. */ >> "%HDR%"
echo /* #undef RIGHT_SHIFT_IS_UNSIGNED */ >> "%HDR%"
echo. >> "%HDR%"
echo #endif >> "%HDR%"

set HDR=%OBJ%\jconfigint.h
echo /* libjpeg-turbo build number */ > "%HDR%"
echo #define BUILD  "" >> "%HDR%"
echo. >> "%HDR%"
echo /* How to hide global symbols. */ >> "%HDR%"
echo #define HIDDEN >> "%HDR%"
echo. >> "%HDR%"
echo /* Compiler's inline keyword */ >> "%HDR%"
echo #undef inline >> "%HDR%"
echo. >> "%HDR%"
echo /* How to obtain function inlining. */ >> "%HDR%"
echo #define INLINE  __forceinline >> "%HDR%"
echo. >> "%HDR%"
echo /* How to obtain thread-local storage */ >> "%HDR%"
echo #define THREAD_LOCAL  __declspec(thread) >> "%HDR%"
echo. >> "%HDR%"
echo /* Define to the full name of this package. */ >> "%HDR%"
echo #define PACKAGE_NAME  "libjpeg-turbo" >> "%HDR%"
echo. >> "%HDR%"
echo /* Version number of package */ >> "%HDR%"
echo #define VERSION  "3.2.2" >> "%HDR%"
echo. >> "%HDR%"
echo /* The size of `size_t', as computed by sizeof. */ >> "%HDR%"
echo #define SIZEOF_SIZE_T  8 >> "%HDR%"
echo. >> "%HDR%"
echo /* Define to 1 if you have the ^<intrin.h^> header file. */ >> "%HDR%"
echo #define HAVE_INTRIN_H >> "%HDR%"
echo. >> "%HDR%"
echo #if defined(_MSC_VER) ^&^& defined(HAVE_INTRIN_H) >> "%HDR%"
echo #if (SIZEOF_SIZE_T == 8) >> "%HDR%"
echo #define HAVE_BITSCANFORWARD64 >> "%HDR%"
echo #elif (SIZEOF_SIZE_T == 4) >> "%HDR%"
echo #define HAVE_BITSCANFORWARD >> "%HDR%"
echo #endif >> "%HDR%"
echo #endif >> "%HDR%"
echo. >> "%HDR%"
echo #if defined(__has_attribute) >> "%HDR%"
echo #if __has_attribute(fallthrough) >> "%HDR%"
echo #define FALLTHROUGH  __attribute__((fallthrough)); >> "%HDR%"
echo #else >> "%HDR%"
echo #define FALLTHROUGH >> "%HDR%"
echo #endif >> "%HDR%"
echo #else >> "%HDR%"
echo #define FALLTHROUGH >> "%HDR%"
echo #endif >> "%HDR%"
echo. >> "%HDR%"
echo /* 12-bit precision is opt-in, so the libjpeg API keeps an 8-bit JSAMPLE. */ >> "%HDR%"
echo. >> "%HDR%"
echo #ifndef BITS_IN_JSAMPLE >> "%HDR%"
echo #define BITS_IN_JSAMPLE  8      /* use 8 or 12 */ >> "%HDR%"
echo #endif >> "%HDR%"
echo. >> "%HDR%"
echo #undef C_ARITH_CODING_SUPPORTED >> "%HDR%"
echo #undef D_ARITH_CODING_SUPPORTED >> "%HDR%"
echo #undef WITH_SIMD >> "%HDR%"
echo. >> "%HDR%"
echo #if BITS_IN_JSAMPLE == 8 >> "%HDR%"
echo. >> "%HDR%"
echo /* Support arithmetic encoding */ >> "%HDR%"
echo #define C_ARITH_CODING_SUPPORTED 1 >> "%HDR%"
echo. >> "%HDR%"
echo /* Support arithmetic decoding */ >> "%HDR%"
echo #define D_ARITH_CODING_SUPPORTED 1 >> "%HDR%"
echo. >> "%HDR%"
echo /* Use accelerated SIMD routines. */ >> "%HDR%"
echo #define WITH_SIMD 1 >> "%HDR%"
echo. >> "%HDR%"
echo #define SIMD_ARCHITECTURE  X86_64 >> "%HDR%"
echo. >> "%HDR%"
echo /* #define WITH_SIMDE 0 */ >> "%HDR%"
echo. >> "%HDR%"
echo #endif >> "%HDR%"
echo. >> "%HDR%"
echo /* #undef WITH_PROFILE */ >> "%HDR%"

set HDR=%OBJ%\jversion.h
echo /* jversion.h: software version identification. */ > "%HDR%"
echo. >> "%HDR%"
echo #if JPEG_LIB_VERSION ^>^= 80 >> "%HDR%"
echo. >> "%HDR%"
echo #define JVERSION        "8d  15-Jan-2012" >> "%HDR%"
echo. >> "%HDR%"
echo #elif JPEG_LIB_VERSION ^>^= 70 >> "%HDR%"
echo. >> "%HDR%"
echo #define JVERSION        "7  27-Jun-2009" >> "%HDR%"
echo. >> "%HDR%"
echo #else >> "%HDR%"
echo. >> "%HDR%"
echo #define JVERSION        "6b  27-Mar-1998" >> "%HDR%"
echo. >> "%HDR%"
echo #endif >> "%HDR%"
echo. >> "%HDR%"
echo #define JCOPYRIGHT "Copyright (C) 1991-2026 The libjpeg-turbo Project and many others" >> "%HDR%"

endlocal

rem The public headers and the generated jconfig.h land in include\ only when
rem their content changes, so an unchanged run leaves the object files fresh.
powershell -NoProfile -Command "foreach ($src in '%SRC%\jpeglib.h','%SRC%\jmorecfg.h','%SRC%\jerror.h','%OBJ%\jconfig.h') { $dst = Join-Path '%INC%' (Get-Item $src).Name; if (-not (Test-Path -LiteralPath $dst) -or (Get-Content -Raw $src) -ne (Get-Content -Raw $dst)) { Copy-Item -LiteralPath $src -Destination $dst -Force } }"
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
rem SIMD configuration: the assembler takes its constants from the C headers by
rem preprocessing jsimdcfg.inc.h; the NASM define lines that come out of it are
rem written to jsimdcfg.inc.
rem ---------------------------------------------------------------------------
cl /nologo /E /TC /I"%INC%" /I"%SRC%" /I"%OBJ%" "%SIMD%\nasm\jsimdcfg.inc.h" > "%OBJ%\jsimdcfg.pp"
if errorlevel 1 (
    echo [error] jsimdcfg.inc preprocessing failed
    exit /b 1
)
rem The literal % is spelled as [char]37: cmd would otherwise read it as a
rem variable reference.
powershell -NoProfile -Command "$p = [char]37; $t = (Get-Content -LiteralPath '%OBJ%\jsimdcfg.pp') | ForEach-Object { $_.TrimStart() } | Where-Object { $_.StartsWith($p) -or $_.StartsWith(';') } | ForEach-Object { $_ -replace '_cpp_protection_','' -replace ($p + ' define'), ($p + 'define') }; $d = '%OBJ%\jsimdcfg.inc'; if (-not (Test-Path -LiteralPath $d) -or (Compare-Object (Get-Content -LiteralPath $d) $t)) { Set-Content -LiteralPath $d -Value $t -Encoding ascii }"
if errorlevel 1 (
    echo [error] jsimdcfg.inc generation failed
    exit /b 1
)
del "%OBJ%\jsimdcfg.pp"

rem ---------------------------------------------------------------------------
rem Sources: the libjpeg API library. A response file feeds them all to cl in
rem one parallel (/MP) pass.
rem ---------------------------------------------------------------------------
set SRCLIST=%OBJ%\sources.txt
(
    echo "%SRC%\jcapimin.c"
    echo "%SRC%\jchuff.c"
    echo "%SRC%\jcicc.c"
    echo "%SRC%\jcinit.c"
    echo "%SRC%\jclhuff.c"
    echo "%SRC%\jcmarker.c"
    echo "%SRC%\jcmaster.c"
    echo "%SRC%\jcomapi.c"
    echo "%SRC%\jcparam.c"
    echo "%SRC%\jcphuff.c"
    echo "%SRC%\jctrans.c"
    echo "%SRC%\jdapimin.c"
    echo "%SRC%\jdatadst.c"
    echo "%SRC%\jdatasrc.c"
    echo "%SRC%\jdhuff.c"
    echo "%SRC%\jdicc.c"
    echo "%SRC%\jdinput.c"
    echo "%SRC%\jdlhuff.c"
    echo "%SRC%\jdmarker.c"
    echo "%SRC%\jdmaster.c"
    echo "%SRC%\jdphuff.c"
    echo "%SRC%\jdtrans.c"
    echo "%SRC%\jerror.c"
    echo "%SRC%\jfdctflt.c"
    echo "%SRC%\jmemmgr.c"
    echo "%SRC%\jmemnobs.c"
    echo "%SRC%\jpeg_nbits.c"
    echo "%SRC%\jaricom.c"
    echo "%SRC%\jcarith.c"
    echo "%SRC%\jdarith.c"

    echo "%SIMD%\jsimd.c"

    echo "%SRC%\wrapper\jcapistd-8.c"
    echo "%SRC%\wrapper\jcapistd-12.c"
    echo "%SRC%\wrapper\jcapistd-16.c"
    echo "%SRC%\wrapper\jccoefct-8.c"
    echo "%SRC%\wrapper\jccoefct-12.c"
    echo "%SRC%\wrapper\jccolor-8.c"
    echo "%SRC%\wrapper\jccolor-12.c"
    echo "%SRC%\wrapper\jccolor-16.c"
    echo "%SRC%\wrapper\jcdctmgr-8.c"
    echo "%SRC%\wrapper\jcdctmgr-12.c"
    echo "%SRC%\wrapper\jcdiffct-8.c"
    echo "%SRC%\wrapper\jcdiffct-12.c"
    echo "%SRC%\wrapper\jcdiffct-16.c"
    echo "%SRC%\wrapper\jclossls-8.c"
    echo "%SRC%\wrapper\jclossls-12.c"
    echo "%SRC%\wrapper\jclossls-16.c"
    echo "%SRC%\wrapper\jcmainct-8.c"
    echo "%SRC%\wrapper\jcmainct-12.c"
    echo "%SRC%\wrapper\jcmainct-16.c"
    echo "%SRC%\wrapper\jcprepct-8.c"
    echo "%SRC%\wrapper\jcprepct-12.c"
    echo "%SRC%\wrapper\jcprepct-16.c"
    echo "%SRC%\wrapper\jcsample-8.c"
    echo "%SRC%\wrapper\jcsample-12.c"
    echo "%SRC%\wrapper\jcsample-16.c"
    echo "%SRC%\wrapper\jdapistd-8.c"
    echo "%SRC%\wrapper\jdapistd-12.c"
    echo "%SRC%\wrapper\jdapistd-16.c"
    echo "%SRC%\wrapper\jdcoefct-8.c"
    echo "%SRC%\wrapper\jdcoefct-12.c"
    echo "%SRC%\wrapper\jdcolor-8.c"
    echo "%SRC%\wrapper\jdcolor-12.c"
    echo "%SRC%\wrapper\jdcolor-16.c"
    echo "%SRC%\wrapper\jddctmgr-8.c"
    echo "%SRC%\wrapper\jddctmgr-12.c"
    echo "%SRC%\wrapper\jddiffct-8.c"
    echo "%SRC%\wrapper\jddiffct-12.c"
    echo "%SRC%\wrapper\jddiffct-16.c"
    echo "%SRC%\wrapper\jdlossls-8.c"
    echo "%SRC%\wrapper\jdlossls-12.c"
    echo "%SRC%\wrapper\jdlossls-16.c"
    echo "%SRC%\wrapper\jdmainct-8.c"
    echo "%SRC%\wrapper\jdmainct-12.c"
    echo "%SRC%\wrapper\jdmainct-16.c"
    echo "%SRC%\wrapper\jdmerge-8.c"
    echo "%SRC%\wrapper\jdmerge-12.c"
    echo "%SRC%\wrapper\jdpostct-8.c"
    echo "%SRC%\wrapper\jdpostct-12.c"
    echo "%SRC%\wrapper\jdpostct-16.c"
    echo "%SRC%\wrapper\jdsample-8.c"
    echo "%SRC%\wrapper\jdsample-12.c"
    echo "%SRC%\wrapper\jdsample-16.c"
    echo "%SRC%\wrapper\jfdctfst-8.c"
    echo "%SRC%\wrapper\jfdctfst-12.c"
    echo "%SRC%\wrapper\jfdctint-8.c"
    echo "%SRC%\wrapper\jfdctint-12.c"
    echo "%SRC%\wrapper\jidctflt-8.c"
    echo "%SRC%\wrapper\jidctflt-12.c"
    echo "%SRC%\wrapper\jidctfst-8.c"
    echo "%SRC%\wrapper\jidctfst-12.c"
    echo "%SRC%\wrapper\jidctint-8.c"
    echo "%SRC%\wrapper\jidctint-12.c"
    echo "%SRC%\wrapper\jidctred-8.c"
    echo "%SRC%\wrapper\jidctred-12.c"
    echo "%SRC%\wrapper\jquant1-8.c"
    echo "%SRC%\wrapper\jquant1-12.c"
    echo "%SRC%\wrapper\jquant2-8.c"
    echo "%SRC%\wrapper\jquant2-12.c"
    echo "%SRC%\wrapper\jutils-8.c"
    echo "%SRC%\wrapper\jutils-12.c"
    echo "%SRC%\wrapper\jutils-16.c"
) > "%SRCLIST%"

rem Keep only the units whose .obj is missing or older than its source or the
rem newest header anywhere in the library.
set STALELIST=%OBJ%\stale_sources.txt
powershell -NoProfile -Command "$obj='%OBJ%'; $hdr=Get-ChildItem -Path @('%SRC%','%INC%','%SIMD%') -Recurse -Filter '*.h' | Sort-Object LastWriteTime -Descending | Select-Object -First 1; foreach ($line in Get-Content '%SRCLIST%') { $src=$line.Trim([char]34); if (-not $src) { continue }; $o=Join-Path $obj ((Get-Item $src).BaseName + '.obj'); $ot=$null; if (Test-Path -LiteralPath $o) { $ot=(Get-Item -LiteralPath $o).LastWriteTime }; $newest=(Get-Item $src).LastWriteTime; if ($hdr -and $hdr.LastWriteTime -gt $newest) { $newest=$hdr.LastWriteTime }; if (-not $ot -or $newest -gt $ot) { Write-Output $src } }" > "%STALELIST%"
if errorlevel 1 (
    echo [error] staleness scan failed
    exit /b 1
)

set SRCCOUNT=0
for /f "usebackq delims=" %%A in ("%SRCLIST%") do set /a SRCCOUNT+=1
set STALECOUNT=0
for /f "usebackq delims=" %%A in ("%STALELIST%") do set /a STALECOUNT+=1

rem jconfig.h, jconfigint.h and jversion.h are generated into the object
rem directory; the units reach the rest of the library through the source
rem directory.
set CFLAGS=/nologo /W3 /TC /MP %MODEFLAGS% %VARIANTFLAGS% /Zi /c /D_CRT_SECURE_NO_WARNINGS /DWIN32 /I"%INC%" /I"%SRC%" /I"%SIMD%" /I"%OBJ%"

if %STALECOUNT% equ 0 (
    echo [skip] all %SRCCOUNT% libjpeg-turbo translation units up to date
) else (
    echo [compile] %STALECOUNT% of %SRCCOUNT% translation units
    cd /d "%OBJ%"
    cl %CFLAGS% /Fd"%OBJ%\jpeg.pdb" @stale_sources.txt
    set CLERR=!errorlevel!
    cd /d "%ROOT%"
    if !CLERR! neq 0 (
        echo [error] libjpeg-turbo compile failed
        exit /b 1
    )
)

rem ---------------------------------------------------------------------------
rem SIMD kernels: assembled with nasm into win64 objects.
rem ---------------------------------------------------------------------------
set ASMLIST=%OBJ%\simd_sources.txt
(
    echo "%SIMD%\x86_64\jsimdcpu.asm"
    echo "%SIMD%\x86_64\jfdctflt-sse.asm"
    echo "%SIMD%\x86_64\jccolor-sse2.asm"
    echo "%SIMD%\x86_64\jcgray-sse2.asm"
    echo "%SIMD%\x86_64\jchuff-sse2.asm"
    echo "%SIMD%\x86_64\jcphuff-sse2.asm"
    echo "%SIMD%\x86_64\jcsample-sse2.asm"
    echo "%SIMD%\x86_64\jdcolor-sse2.asm"
    echo "%SIMD%\x86_64\jdmerge-sse2.asm"
    echo "%SIMD%\x86_64\jdsample-sse2.asm"
    echo "%SIMD%\x86_64\jfdctfst-sse2.asm"
    echo "%SIMD%\x86_64\jfdctint-sse2.asm"
    echo "%SIMD%\x86_64\jidctflt-sse2.asm"
    echo "%SIMD%\x86_64\jidctfst-sse2.asm"
    echo "%SIMD%\x86_64\jidctint-sse2.asm"
    echo "%SIMD%\x86_64\jidctred-sse2.asm"
    echo "%SIMD%\x86_64\jquantf-sse2.asm"
    echo "%SIMD%\x86_64\jquanti-sse2.asm"
    echo "%SIMD%\x86_64\jccolor-avx2.asm"
    echo "%SIMD%\x86_64\jcgray-avx2.asm"
    echo "%SIMD%\x86_64\jcsample-avx2.asm"
    echo "%SIMD%\x86_64\jdcolor-avx2.asm"
    echo "%SIMD%\x86_64\jdmerge-avx2.asm"
    echo "%SIMD%\x86_64\jdsample-avx2.asm"
    echo "%SIMD%\x86_64\jfdctint-avx2.asm"
    echo "%SIMD%\x86_64\jidctint-avx2.asm"
    echo "%SIMD%\x86_64\jquanti-avx2.asm"
) > "%ASMLIST%"

set STALEASM=%OBJ%\stale_simd.txt
powershell -NoProfile -Command "$obj='%OBJ%'; $inc=Get-ChildItem -Path @('%SIMD%\nasm','%OBJ%\jsimdcfg.inc') -Recurse -Filter '*.inc' | Sort-Object LastWriteTime -Descending | Select-Object -First 1; foreach ($line in Get-Content '%ASMLIST%') { $src=$line.Trim([char]34); if (-not $src) { continue }; $o=Join-Path $obj ((Get-Item $src).BaseName + '.obj'); $ot=$null; if (Test-Path -LiteralPath $o) { $ot=(Get-Item -LiteralPath $o).LastWriteTime }; $newest=(Get-Item $src).LastWriteTime; if ($inc -and $inc.LastWriteTime -gt $newest) { $newest=$inc.LastWriteTime }; if (-not $ot -or $newest -gt $ot) { Write-Output $src } }" > "%STALEASM%"
if errorlevel 1 (
    echo [error] SIMD staleness scan failed
    exit /b 1
)

set ASMCOUNT=0
for /f "usebackq delims=" %%A in ("%ASMLIST%") do set /a ASMCOUNT+=1
set STALEASMCOUNT=0
for /f "usebackq delims=" %%A in ("%STALEASM%") do set /a STALEASMCOUNT+=1

rem jsimdcfg.inc is regenerated from the C headers, so it is newest whenever the
rem configuration changed; the assembler picks it up from the object directory
rem instead of the checked-in simd\nasm\ copy.
if %STALEASMCOUNT% equ 0 (
    echo [skip] all %ASMCOUNT% SIMD kernels up to date
) else (
    echo [assemble] %STALEASMCOUNT% of %ASMCOUNT% SIMD kernels
    cd /d "%OBJ%"
    for /f "usebackq delims=" %%A in ("%STALEASM%") do (
        "%NASM%" -f win64 -DWIN64 -D__x86_64__ -I"%OBJ%" -I"%SIMD%\nasm" -I"%SIMD%\x86_64" "%%A" -o "%%~nA.obj"
        if errorlevel 1 (
            cd /d "%ROOT%"
            echo [error] nasm failed on %%A
            exit /b 1
        )
    )
    cd /d "%ROOT%"
)

rem ---------------------------------------------------------------------------
rem bundle
rem ---------------------------------------------------------------------------
rem The object paths would exceed the command-line length limit, so the bundle
rem is done with the object directory as the current directory and the object
rem names kept relative.
set OBJS=
cd /d "%OBJ%"
for %%F in (*.obj) do set OBJS=!OBJS! "%%F"
if "!OBJS!"=="" (
    cd /d "%ROOT%"
    echo [error] no object files in %OBJ%
    exit /b 1
)

if exist "%LBDIR%\libjpeg.lib" del "%LBDIR%\libjpeg.lib" >nul
lib /nologo /OUT:"%OUTLIB%" !OBJS!
set LIBERR=!errorlevel!
cd /d "%ROOT%"
if !LIBERR! neq 0 (
    echo [error] !OUTLIB! bundling failed
    exit /b 1
)
echo [ok] %OUTLIB%

echo [done] static libjpeg-turbo built for MSVC x64
exit /b 0
