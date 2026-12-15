@echo off
rem ---------------------------------------------------------------------------
rem build.bat - build a static libjxl.lib (JPEG XL decoder) for the MSVC x64
rem toolchain
rem
rem   Usage:  src\external\libjxl\build.bat
rem           src\external\libjxl\build.bat --clean
rem
rem libjxl is C++17. The viewer only reads JPEG XL, so the library holds the
rem decoder (src\lib\jxl, its cms / modular / render_pipeline units) plus the
rem thread parallel runner. Encoding units (enc_*, encode.cc, butteraugli, the
rem modular/jpeg encoders, extras/) are not compiled.
rem
rem Boxes ("brob"/Exif/XMP/JUMBF) and JPEG reconstruction are compiled in;
rem they pull in the brotli decoder units from third_party\brotli\c.
rem
rem Layout produced (per the project structure):
rem   src\external\libjxl\include\jxl\   decode.h, decode_cxx.h, types.h, ...
rem                                        plus the generated version.h,
rem                                        jxl_export.h, jxl_cms_export.h,
rem                                        jxl_threads_export.h
rem   src\external\libjxl\lib\           libjxl.lib    (static, x64)
rem   build\external\libjxl\             object files + libjxl.pdb
rem
rem Vendored dependencies (under src\external\libjxl\src\third_party):
rem   highway   SIMD dispatch library
rem   skcms     colour management
rem   brotli    box ("brob") and JPEG-metadata decompression
rem
rem Only x86-64 SIMD targets are compiled (scalar, SSE2, SSE4, AVX2); the
rem AVX3 family and the targets of other architectures are disabled through
rem HWY_DISABLED_TARGETS. Highway picks the fastest one at run time.
rem
rem Linking libjxl.lib needs: kernel32.lib (plus the CRT).
rem ---------------------------------------------------------------------------

setlocal enabledelayedexpansion

rem Project root = three levels up from src\external\libjxl
set ROOT=%~dp0..\..\..
for %%i in ("%ROOT%") do set ROOT=%%~fi

set SRC=%ROOT%\src\external\libjxl\src
set LIB=%SRC%\lib
set DEC=%LIB%\jxl
set CMS=%DEC%\cms
set MOD=%DEC%\modular
set RP=%DEC%\render_pipeline
set THREADS=%LIB%\threads
set HWY=%SRC%\third_party\highway
set SKCMS=%SRC%\third_party\skcms
set BRO=%SRC%\third_party\brotli\c
set INC=%ROOT%\src\external\libjxl\include
set LBDIR=%ROOT%\src\external\libjxl\lib
set OBJ=%ROOT%\build\external\libjxl

if not exist "%INC%" mkdir "%INC%"
if not exist "%INC%\jxl" mkdir "%INC%\jxl"
if not exist "%LBDIR%" mkdir "%LBDIR%"
if not exist "%OBJ%" mkdir "%OBJ%"

if "%1"=="--clean" (
    echo [clean] removing %OBJ%
    rd /s /q "%OBJ%"
    if not exist "%OBJ%" mkdir "%OBJ%"
)

rem ---------------------------------------------------------------------------
rem Public headers: the decoder API and the runner. They sit in include\jxl\
rem because the code includes them as "jxl/decode.h". encode.h/encode_cxx.h
rem describe the encoder, which is not built, so they are not copied and any
rem leftover copy from an earlier run is removed.
rem ---------------------------------------------------------------------------
copy /y "%LIB%\include\jxl\decode.h"                    "%INC%\jxl\decode.h"                    >nul
copy /y "%LIB%\include\jxl\decode_cxx.h"                "%INC%\jxl\decode_cxx.h"                >nul
copy /y "%LIB%\include\jxl\cms.h"                       "%INC%\jxl\cms.h"                       >nul
copy /y "%LIB%\include\jxl\cms_interface.h"             "%INC%\jxl\cms_interface.h"             >nul
copy /y "%LIB%\include\jxl\codestream_header.h"         "%INC%\jxl\codestream_header.h"         >nul
copy /y "%LIB%\include\jxl\color_encoding.h"            "%INC%\jxl\color_encoding.h"            >nul
copy /y "%LIB%\include\jxl\compressed_icc.h"            "%INC%\jxl\compressed_icc.h"            >nul
copy /y "%LIB%\include\jxl\memory_manager.h"            "%INC%\jxl\memory_manager.h"            >nul
copy /y "%LIB%\include\jxl\parallel_runner.h"           "%INC%\jxl\parallel_runner.h"           >nul
copy /y "%LIB%\include\jxl\thread_parallel_runner.h"    "%INC%\jxl\thread_parallel_runner.h"    >nul
copy /y "%LIB%\include\jxl\thread_parallel_runner_cxx.h" "%INC%\jxl\thread_parallel_runner_cxx.h" >nul
copy /y "%LIB%\include\jxl\gain_map.h"                  "%INC%\jxl\gain_map.h"                  >nul
copy /y "%LIB%\include\jxl\stats.h"                     "%INC%\jxl\stats.h"                     >nul
copy /y "%LIB%\include\jxl\types.h"                     "%INC%\jxl\types.h"                     >nul
for %%F in (encode.h encode_cxx.h resizable_parallel_runner.h resizable_parallel_runner_cxx.h) do (
    if exist "%INC%\jxl\%%F" del "%INC%\jxl\%%F" >nul
)

rem version.h and the export headers are produced by cmake in the upstream
rem build; here they are written directly (static lib: export macros empty).
rem Only the EXPORT macro is emitted: JXL_INLINE and friends come from
rem lib\jxl\base\compiler_specific.h.
set VER=%ROOT%\src\external\libjxl\version.txt
set /p VLINE=<"%VER%"
if "%VLINE:~0,1%"=="v" set VLINE=%VLINE:~1%
for /f "tokens=1,2,3 delims=." %%a in ("%VLINE%") do (set MAJ=%%a& set MIN=%%b& set PAT=%%c)

echo #ifndef JXL_VERSION_H_ > "%INC%\jxl\version.h"
echo #define JXL_VERSION_H_ >> "%INC%\jxl\version.h"
echo #define JPEGXL_MAJOR_VERSION %MAJ% >> "%INC%\jxl\version.h"
echo #define JPEGXL_MINOR_VERSION %MIN% >> "%INC%\jxl\version.h"
echo #define JPEGXL_PATCH_VERSION %PAT% >> "%INC%\jxl\version.h"
echo #define JPEGXL_COMPUTE_NUMERIC_VERSION(major,minor,patch) ((major) * 16777216 + (minor) * 65536 + (patch) * 256) >> "%INC%\jxl\version.h"
echo #define JPEGXL_NUMERIC_VERSION JPEGXL_COMPUTE_NUMERIC_VERSION(JPEGXL_MAJOR_VERSION, JPEGXL_MINOR_VERSION, JPEGXL_PATCH_VERSION) >> "%INC%\jxl\version.h"
echo #endif >> "%INC%\jxl\version.h"

echo #ifndef JXL_EXPORT_H > "%INC%\jxl\jxl_export.h"
echo #define JXL_EXPORT_H >> "%INC%\jxl\jxl_export.h"
echo #define JXL_EXPORT >> "%INC%\jxl\jxl_export.h"
echo #endif >> "%INC%\jxl\jxl_export.h"

echo #ifndef JXL_CMS_EXPORT_H > "%INC%\jxl\jxl_cms_export.h"
echo #define JXL_CMS_EXPORT_H >> "%INC%\jxl\jxl_cms_export.h"
echo #define JXL_CMS_EXPORT >> "%INC%\jxl\jxl_cms_export.h"
echo #endif >> "%INC%\jxl\jxl_cms_export.h"

echo #ifndef JXL_THREADS_EXPORT_H > "%INC%\jxl\jxl_threads_export.h"
echo #define JXL_THREADS_EXPORT_H >> "%INC%\jxl\jxl_threads_export.h"
echo #define JXL_THREADS_EXPORT >> "%INC%\jxl\jxl_threads_export.h"
echo #endif >> "%INC%\jxl\jxl_threads_export.h"

rem ---------------------------------------------------------------------------
rem The public headers include each other as <jxl/name.h>, which only resolves
rem when the include root is on the compiler's search path. The relativizer
rem turns those into paths relative to the header that contains them, so the
rem headers can be included without any -I.
rem ---------------------------------------------------------------------------
call "%ROOT%\src\tools\include-relativizer\build.bat"
if errorlevel 1 (
    echo [error] include-relativizer build failed
    exit /b 1
)

set RELFILES=
for %%F in ("%INC%\jxl\*.h") do set RELFILES=!RELFILES! "%%F"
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
rem Sources: decoder + cms + runner + skcms + highway.
rem A response file feeds them all to cl in one parallel (/MP) pass.
rem ---------------------------------------------------------------------------
set SRCLIST=%OBJ%\sources.txt
(
    echo "%DEC%\base\debug_message.cc"
    echo "%DEC%\ac_strategy.cc"
    echo "%DEC%\alpha.cc"
    echo "%DEC%\ans_common.cc"
    echo "%DEC%\blending.cc"
    echo "%DEC%\chroma_from_luma.cc"
    echo "%DEC%\coeff_order.cc"
    echo "%DEC%\color_encoding_internal.cc"
    echo "%DEC%\compressed_dc.cc"
    echo "%DEC%\convolve_slow.cc"
    echo "%DEC%\convolve_symmetric5.cc"
    echo "%DEC%\dct_scales.cc"
    echo "%DEC%\dec_ans.cc"
    echo "%DEC%\dec_bit_reader.cc"
    echo "%DEC%\dec_cache.cc"
    echo "%DEC%\dec_context_map.cc"
    echo "%DEC%\dec_external_image.cc"
    echo "%DEC%\dec_frame.cc"
    echo "%DEC%\dec_group.cc"
    echo "%DEC%\dec_group_border.cc"
    echo "%DEC%\dec_huffman.cc"
    echo "%DEC%\dec_modular.cc"
    echo "%DEC%\dec_noise.cc"
    echo "%DEC%\dec_patch_dictionary.cc"
    echo "%DEC%\dec_xyb.cc"
    echo "%DEC%\box_content_decoder.cc"
    echo "%DEC%\decode_to_jpeg.cc"
    echo "%DEC%\jpeg\dec_jpeg_data.cc"
    echo "%DEC%\jpeg\dec_jpeg_data_writer.cc"
    echo "%DEC%\jpeg\jpeg_data.cc"
    echo "%DEC%\decode.cc"
    echo "%DEC%\entropy_coder.cc"
    echo "%DEC%\epf.cc"
    echo "%DEC%\fields.cc"
    echo "%DEC%\frame_header.cc"
    echo "%DEC%\headers.cc"
    echo "%DEC%\huffman_table.cc"
    echo "%DEC%\icc_codec.cc"
    echo "%DEC%\icc_codec_common.cc"
    echo "%DEC%\image.cc"
    echo "%DEC%\image_bundle.cc"
    echo "%DEC%\image_metadata.cc"
    echo "%DEC%\image_ops.cc"
    echo "%DEC%\loop_filter.cc"
    echo "%DEC%\luminance.cc"
    echo "%DEC%\memory_manager_internal.cc"
    echo "%MOD%\encoding\dec_ma.cc"
    echo "%MOD%\encoding\encoding.cc"
    echo "%MOD%\modular_image.cc"
    echo "%MOD%\transform\palette.cc"
    echo "%MOD%\transform\rct.cc"
    echo "%MOD%\transform\squeeze.cc"
    echo "%MOD%\transform\squeeze_params.cc"
    echo "%MOD%\transform\transform.cc"
    echo "%DEC%\opsin_params.cc"
    echo "%DEC%\passes_state.cc"
    echo "%DEC%\quant_weights.cc"
    echo "%DEC%\quantizer.cc"
    echo "%RP%\low_memory_render_pipeline.cc"
    echo "%RP%\render_pipeline.cc"
    echo "%RP%\render_pipeline_stage.cc"
    echo "%RP%\simple_render_pipeline.cc"
    echo "%RP%\stage_blending.cc"
    echo "%RP%\stage_chroma_upsampling.cc"
    echo "%RP%\stage_cms.cc"
    echo "%RP%\stage_epf.cc"
    echo "%RP%\stage_from_linear.cc"
    echo "%RP%\stage_gaborish.cc"
    echo "%RP%\stage_noise.cc"
    echo "%RP%\stage_patches.cc"
    echo "%RP%\stage_splines.cc"
    echo "%RP%\stage_spot.cc"
    echo "%RP%\stage_to_linear.cc"
    echo "%RP%\stage_tone_mapping.cc"
    echo "%RP%\stage_upsampling.cc"
    echo "%RP%\stage_write.cc"
    echo "%RP%\stage_xyb.cc"
    echo "%RP%\stage_ycbcr.cc"
    echo "%DEC%\simd_util.cc"
    echo "%DEC%\splines.cc"
    echo "%DEC%\toc.cc"
    echo "%CMS%\jxl_cms.cc"
    echo "%THREADS%\thread_parallel_runner.cc"
    echo "%THREADS%\thread_parallel_runner_internal.cc"
    echo "%SKCMS%\skcms.cc"
    echo "%SKCMS%\src\skcms_TransformBaseline.cc"
) > "%SRCLIST%"

rem Brotli units: decoder + common only, no encoder. They are compiled in their
rem own object subdirectory because c\dec\decode.c would otherwise collide with
rem lib\jxl\decode.cc (both yield decode.obj).
set BROCLIST=%OBJ%\brotli_sources.txt
set BROOBJ=%OBJ%\brotli
if not exist "%BROOBJ%" mkdir "%BROOBJ%"
(
    echo "%BRO%\common\constants.c"
    echo "%BRO%\common\context.c"
    echo "%BRO%\common\dictionary.c"
    echo "%BRO%\common\platform.c"
    echo "%BRO%\common\transform.c"
    echo "%BRO%\common\shared_dictionary.c"
    echo "%BRO%\dec\bit_reader.c"
    echo "%BRO%\dec\decode.c"
    echo "%BRO%\dec\huffman.c"
    echo "%BRO%\dec\prefix.c"
    echo "%BRO%\dec\state.c"
    echo "%BRO%\dec\static_init.c"
) > "%BROCLIST%"

rem Highway units: every library .cc under hwy\ (tests, contrib, examples
rem excluded).
powershell -NoProfile -Command "$q=[char]34; foreach ($f in Get-ChildItem -Path '%HWY%\hwy' -Recurse -Filter '*.cc') { if ($f.FullName -notmatch '\\(tests|contrib|examples)\\' -and $f.BaseName -notmatch '_test$|gbench') { Write-Output ($q + $f.FullName + $q) } }" >> "%SRCLIST%"
if errorlevel 1 (
    echo [error] highway source scan failed
    exit /b 1
)

rem Keep only the units whose .obj is missing or older than its source or the
rem newest header anywhere in the library.
set STALELIST=%OBJ%\stale_sources.txt
set STALEBRO=%OBJ%\stale_brotli.txt
call :scan "%SRCLIST%" "%OBJ%" "%STALELIST%"
if errorlevel 1 (
    echo [error] staleness scan failed
    exit /b 1
)
call :scan "%BROCLIST%" "%BROOBJ%" "%STALEBRO%"
if errorlevel 1 (
    echo [error] brotli staleness scan failed
    exit /b 1
)

set SRCCOUNT=0
for /f "usebackq delims=" %%A in ("%SRCLIST%") do set /a SRCCOUNT+=1
set STALECOUNT=0
for /f "usebackq delims=" %%A in ("%STALELIST%") do set /a STALECOUNT+=1
set BROCCOUNT=0
for /f "usebackq delims=" %%A in ("%BROCLIST%") do set /a BROCCOUNT+=1
set BROSTALE=0
for /f "usebackq delims=" %%A in ("%STALEBRO%") do set /a BROSTALE+=1

if %SRCCOUNT% equ 0 (
    echo [error] no libjxl translation units found
    exit /b 1
)

rem /arch:AVX2 makes __AVX2__ visible to highway's target detection. Language
rem comes from the file extension: .cc is C++, .c is C.
set CFLAGS=/nologo /W3 /MP /O2 /Zi /c /bigobj /EHsc /std:c++17 /utf-8 /arch:AVX2 /D_CRT_SECURE_NO_WARNINGS /DJPEGXL_ENABLE_BOXES=1 /DJPEGXL_ENABLE_TRANSCODE_JPEG=1 /DJPEGXL_ENABLE_SKCMS=1 /DSKCMS_DISABLE_HSW /DSKCMS_DISABLE_SKX "/DHWY_DISABLED_TARGETS=(HWY_AVX3|HWY_AVX3_DL|HWY_AVX3_SPR|HWY_AVX3_ZEN4|HWY_SSSE3|HWY_EMU128|HWY_NEON|HWY_NEON_BF16|HWY_NEON_WITHOUT_AES|HWY_PPC8|HWY_PPC9|HWY_PPC10|HWY_RVV|HWY_SVE|HWY_SVE_256|HWY_SVE2|HWY_SVE2_128|HWY_WASM|HWY_WASM_EMU256|HWY_Z14|HWY_Z15)" /I"%SRC%" /I"%INC%" /I"%HWY%" /I"%SKCMS%" /I"%BRO%\include"

rem Brotli is plain C; its headers sit in c\include, its units include siblings
rem through relative paths.
set BROFLAGS=/nologo /W3 /MP /O2 /Zi /c /utf-8 /D_CRT_SECURE_NO_WARNINGS /I"%SRC%" /I"%BRO%\include" /I"%BRO%"

if %STALECOUNT% equ 0 (
    echo [skip] all %SRCCOUNT% libjxl translation units up to date
) else (
    echo [compile] %STALECOUNT% of %SRCCOUNT% libjxl translation units
    cd /d "%OBJ%"
    cl %CFLAGS% /Fd"%OBJ%\libjxl.pdb" @"%STALELIST%"
    set CLERR=!errorlevel!
    cd /d "%ROOT%"
    if !CLERR! neq 0 (
        echo [error] libjxl compile failed
        exit /b 1
    )
)

if %BROSTALE% equ 0 (
    echo [skip] all %BROCCOUNT% brotli translation units up to date
) else (
    echo [compile] %BROSTALE% of %BROCCOUNT% brotli translation units
    cd /d "%BROOBJ%"
    cl %BROFLAGS% /Fd"%BROOBJ%\brotli.pdb" @"%STALEBRO%"
    set CLERR=!errorlevel!
    cd /d "%ROOT%"
    if !CLERR! neq 0 (
        echo [error] brotli compile failed
        exit /b 1
    )
)

rem ---------------------------------------------------------------------------
rem bundle
rem ---------------------------------------------------------------------------
rem A response file feeds every object to lib: the command line would exceed the
rem 8191 character limit of cmd once all of them are inline.
set OBJLIST=%OBJ%\libjxl_objs.rsp
set OBJCOUNT=0
> "%OBJLIST%" echo /OUT:"%LBDIR%\libjxl.lib"
for /r "%OBJ%" %%F in (*.obj) do (
    set /a OBJCOUNT+=1
    echo "%%F" >> "%OBJLIST%"
)
if %OBJCOUNT% equ 0 (
    echo [error] no object files in %OBJ%
    exit /b 1
)

lib /nologo @"%OBJLIST%"
if errorlevel 1 (
    echo [error] libjxl.lib bundling failed
    exit /b 1
)
echo [ok] %LBDIR%\libjxl.lib

echo [done] static libjxl built for MSVC x64
exit /b 0

rem ---------------------------------------------------------------------------
rem :scan <source list> <object dir> <stale list>
rem Writes the units whose .obj is missing or older than the unit itself or the
rem newest header under src.
rem ---------------------------------------------------------------------------
:scan
powershell -NoProfile -Command "$hdr=Get-ChildItem -Path '%SRC%' -Recurse -Filter '*.h' | Sort-Object LastWriteTime -Descending | Select-Object -First 1; foreach ($line in Get-Content '%~1') { $src=$line.Trim([char]34); if (-not $src) { continue }; $o=Join-Path '%~2' ((Get-Item $src).BaseName + '.obj'); $ot=$null; if (Test-Path -LiteralPath $o) { $ot=(Get-Item -LiteralPath $o).LastWriteTime }; $newest=(Get-Item $src).LastWriteTime; if ($hdr -and $hdr.LastWriteTime -gt $newest) { $newest=$hdr.LastWriteTime }; if (-not $ot -or $newest -gt $ot) { Write-Output $src } }" > "%~3"
exit /b %errorlevel%
