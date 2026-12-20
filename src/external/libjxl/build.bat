@echo off
rem ---------------------------------------------------------------------------
rem build.bat - build the static libjxl-d.lib / libjxl-r.lib (JPEG XL decoder) and the
rem libjxlenc-d.lib / libjxlenc-r.lib (the encoding units on top of it) for the
rem MSVC x64 toolchain
rem
rem   Usage:  src\external\libjxl\build.bat               -> lib\libjxl-d.lib, lib\libjxlenc-d.lib
rem           src\external\libjxl\build.bat --release     -> lib\libjxl-r.lib, lib\libjxlenc-r.lib
rem           src\external\libjxl\build.bat --clean       wipe the object directory
rem
rem libjxl is C++17. The viewer only reads JPEG XL, so each libjxl lib holds the
rem decoder (src\lib\jxl, its cms / modular / render_pipeline units) plus the
rem thread parallel runner. libjxlenc.lib holds the units the encoder needs that
rem the decoder does not (enc_*, encode.cc, butteraugli, the modular/jpeg
rem encoders); it is linked next to the libjxl lib of the same variant, which
rem provides every unit both of them share. extras/ is not compiled.
rem
rem Boxes ("brob"/Exif/XMP/JUMBF) and JPEG reconstruction are compiled in;
rem they pull in the brotli decoder units from third_party\brotli\c.
rem
rem Layout produced (per the project structure):
rem   src\external\libjxl\include\jxl\   decode.h, decode_cxx.h, encode.h,
rem                                        types.h, ... plus the generated
rem                                        version.h, jxl_export.h,
rem                                        jxl_cms_export.h, jxl_threads_export.h
rem   src\external\libjxl\lib\           libjxl-d.lib, libjxl-r.lib,
rem                                      libjxlenc-d.lib, libjxlenc-r.lib (static, x64)
rem   build\external\libjxl-d\           object files + libjxl.pdb (debug variant)
rem   build\external\libjxl-d\enc\       encoder object files + libjxlenc.pdb
rem   build\external\libjxl-r\           the same, release variant
rem   build\external\libjxl-r\enc\       encoder object files + libjxlenc.pdb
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
rem Linking libjxl-d.lib / libjxl-r.lib needs: kernel32.lib (plus the CRT).
rem ---------------------------------------------------------------------------

setlocal enabledelayedexpansion

rem Project root = three levels up from src\external\libjxl
set ROOT=%~dp0..\..\..
for %%i in ("%ROOT%") do set ROOT=%%~fi

rem Variant: the default is the debug one (matches out\media-viewer-d.exe),
rem --release builds the one the optimized app links against.
rem Both variants are optimized: the highway units are one-line templates that
rem collapse to a call per operation without optimization, which makes the
rem spline/render pipeline ~100x slower. The debug variant keeps the debug CRT,
rem /Zi and the assertions (no NDEBUG); it only drops /GL, which needs a /GL
rem link.
set VAR=d
set MODEFLAGS=/O2 /Oi /Ob2 /Ot /MTd
set VARIANTFLAGS=
for %%A in (%*) do (
    if "%%A"=="--release" (
        set VAR=r
        set MODEFLAGS=/O2 /Oi /Ob2 /Ot /Oy /GL /MT
        set VARIANTFLAGS=/DNDEBUG
    )
)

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
set OBJ=%ROOT%\build\external\libjxl-%VAR%
set JXLLIB=%ROOT%\src\external\libjxl\lib\libjxl-%VAR%.lib
set JXLENCLIB=%ROOT%\src\external\libjxl\lib\libjxlenc-%VAR%.lib

if not exist "%INC%" mkdir "%INC%"
if not exist "%INC%\jxl" mkdir "%INC%\jxl"
if not exist "%LBDIR%" mkdir "%LBDIR%"
if not exist "%OBJ%" mkdir "%OBJ%"

if "%1"=="--clean" (
    echo [clean] removing %OBJ%
    rd /s /q "%OBJ%"
    if not exist "%OBJ%" mkdir "%OBJ%"
)

call "%ROOT%\src\external\flagstamp.bat" "%OBJ%" "%MODEFLAGS% %VARIANTFLAGS%"

rem ---------------------------------------------------------------------------
rem Public headers: the decoder API, the encoder API and the runner. They sit in
rem include\jxl\ because the code includes them as "jxl/decode.h". The viewer
rem calls the C encoder API only from the self-test fixtures, so encode_cxx.h,
rem the C++ wrapper, is not copied and any leftover copy from an earlier run is
rem removed.
rem ---------------------------------------------------------------------------
copy /y "%LIB%\include\jxl\decode.h"                    "%INC%\jxl\decode.h"                    >nul
copy /y "%LIB%\include\jxl\decode_cxx.h"                "%INC%\jxl\decode_cxx.h"                >nul
copy /y "%LIB%\include\jxl\encode.h"                    "%INC%\jxl\encode.h"                    >nul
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
for %%F in (encode_cxx.h resizable_parallel_runner.h resizable_parallel_runner_cxx.h) do (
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

rem ---------------------------------------------------------------------------
rem Encoder units: the encoding half of the library. Every unit here is one the
rem decoder does not compile; the ones both halves need (fields.cc,
rem frame_header.cc, image.cc, the render pipeline, ...) stay in libjxl.lib, so
rem libjxlenc.lib is linked together with it and never on its own.
rem ---------------------------------------------------------------------------
set ENCLIST=%OBJ%\encoder_sources.txt
set ENCOBJ=%OBJ%\enc
if not exist "%ENCOBJ%" mkdir "%ENCOBJ%"
(
    echo "%DEC%\butteraugli\butteraugli.cc"
    echo "%DEC%\enc_ac_strategy.cc"
    echo "%DEC%\enc_adaptive_quantization.cc"
    echo "%DEC%\enc_ans.cc"
    echo "%DEC%\enc_ans_simd.cc"
    echo "%DEC%\enc_aux_out.cc"
    echo "%DEC%\enc_bit_writer.cc"
    echo "%DEC%\enc_butteraugli_comparator.cc"
    echo "%DEC%\enc_cache.cc"
    echo "%DEC%\enc_chroma_from_luma.cc"
    echo "%DEC%\enc_cluster.cc"
    echo "%DEC%\enc_coeff_order.cc"
    echo "%DEC%\enc_comparator.cc"
    echo "%DEC%\enc_context_map.cc"
    echo "%DEC%\enc_convolve_separable5.cc"
    echo "%DEC%\enc_debug_image.cc"
    echo "%DEC%\enc_detect_dots.cc"
    echo "%DEC%\enc_dot_dictionary.cc"
    echo "%DEC%\enc_entropy_coder.cc"
    echo "%DEC%\enc_external_image.cc"
    echo "%DEC%\enc_fast_lossless.cc"
    echo "%DEC%\enc_fields.cc"
    echo "%DEC%\enc_frame.cc"
    echo "%DEC%\enc_gaborish.cc"
    echo "%DEC%\enc_group.cc"
    echo "%DEC%\enc_heuristics.cc"
    echo "%DEC%\enc_huffman.cc"
    echo "%DEC%\enc_huffman_tree.cc"
    echo "%DEC%\enc_icc_codec.cc"
    echo "%DEC%\enc_image_bundle.cc"
    echo "%DEC%\enc_linalg.cc"
    echo "%DEC%\enc_lz77.cc"
    echo "%DEC%\enc_modular.cc"
    echo "%DEC%\enc_modular_simd.cc"
    echo "%DEC%\enc_noise.cc"
    echo "%DEC%\enc_patch_dictionary.cc"
    echo "%DEC%\enc_photon_noise.cc"
    echo "%DEC%\enc_progressive_split.cc"
    echo "%DEC%\enc_quant_weights.cc"
    echo "%DEC%\enc_splines.cc"
    echo "%DEC%\enc_toc.cc"
    echo "%DEC%\enc_transforms.cc"
    echo "%DEC%\enc_xyb.cc"
    echo "%DEC%\encode.cc"
    echo "%DEC%\jpeg\enc_jpeg_data.cc"
    echo "%DEC%\jpeg\enc_jpeg_data_reader.cc"
    echo "%DEC%\jpeg\enc_jpeg_huffman_decode.cc"
    echo "%MOD%\encoding\enc_debug_tree.cc"
    echo "%MOD%\encoding\enc_encoding.cc"
    echo "%MOD%\encoding\enc_ma.cc"
    echo "%MOD%\transform\enc_palette.cc"
    echo "%MOD%\transform\enc_rct.cc"
    echo "%MOD%\transform\enc_squeeze.cc"
    echo "%MOD%\transform\enc_transform.cc"
) > "%ENCLIST%"

rem Brotli's encoder is part of the encoder half too: boxes and JPEG
rem reconstruction data are compressed on the way out. These units are plain C,
rem so they are compiled with the C flags; their objects land in the encoder
rem object directory and end up in libjxlenc.lib.
set BROELIST=%OBJ%\brotli_enc_sources.txt
set BROEOBJ=%ENCOBJ%\brotli
if not exist "%BROEOBJ%" mkdir "%BROEOBJ%"
(
    echo "%BRO%\enc\backward_references.c"
    echo "%BRO%\enc\backward_references_hq.c"
    echo "%BRO%\enc\bit_cost.c"
    echo "%BRO%\enc\block_splitter.c"
    echo "%BRO%\enc\brotli_bit_stream.c"
    echo "%BRO%\enc\cluster.c"
    echo "%BRO%\enc\command.c"
    echo "%BRO%\enc\compound_dictionary.c"
    echo "%BRO%\enc\compress_fragment.c"
    echo "%BRO%\enc\compress_fragment_two_pass.c"
    echo "%BRO%\enc\dictionary_hash.c"
    echo "%BRO%\enc\encode.c"
    echo "%BRO%\enc\encoder_dict.c"
    echo "%BRO%\enc\entropy_encode.c"
    echo "%BRO%\enc\fast_log.c"
    echo "%BRO%\enc\histogram.c"
    echo "%BRO%\enc\literal_cost.c"
    echo "%BRO%\enc\memory.c"
    echo "%BRO%\enc\metablock.c"
    echo "%BRO%\enc\static_dict.c"
    echo "%BRO%\enc\static_dict_lut.c"
    echo "%BRO%\enc\static_init.c"
    echo "%BRO%\enc\utf8_util.c"
) > "%BROELIST%"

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
set STALEENC=%OBJ%\stale_encoder.txt
set STALEBROENC=%OBJ%\stale_brotli_enc.txt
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
call :scan "%ENCLIST%" "%ENCOBJ%" "%STALEENC%"
if errorlevel 1 (
    echo [error] encoder staleness scan failed
    exit /b 1
)
call :scan "%BROELIST%" "%BROEOBJ%" "%STALEBROENC%"
if errorlevel 1 (
    echo [error] brotli encoder staleness scan failed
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
set ENCCOUNT=0
for /f "usebackq delims=" %%A in ("%ENCLIST%") do set /a ENCCOUNT+=1
set ENCSTALE=0
for /f "usebackq delims=" %%A in ("%STALEENC%") do set /a ENCSTALE+=1
set BROECCOUNT=0
for /f "usebackq delims=" %%A in ("%BROELIST%") do set /a BROECCOUNT+=1
set BROESTALE2=0
for /f "usebackq delims=" %%A in ("%STALEBROENC%") do set /a BROESTALE2+=1

if %SRCCOUNT% equ 0 (
    echo [error] no libjxl translation units found
    exit /b 1
)

rem /arch:AVX2 makes __AVX2__ visible to highway's target detection. Language
rem comes from the file extension: .cc is C++, .c is C.
set CFLAGS=/nologo /W3 /MP %MODEFLAGS% %VARIANTFLAGS% /Zi /c /bigobj /EHsc /std:c++17 /utf-8 /arch:AVX2 /D_CRT_SECURE_NO_WARNINGS /DJPEGXL_ENABLE_BOXES=1 /DJPEGXL_ENABLE_TRANSCODE_JPEG=1 /DJPEGXL_ENABLE_SKCMS=1 /DSKCMS_DISABLE_HSW /DSKCMS_DISABLE_SKX "/DHWY_DISABLED_TARGETS=(HWY_AVX3|HWY_AVX3_DL|HWY_AVX3_SPR|HWY_AVX3_ZEN4|HWY_SSSE3|HWY_EMU128|HWY_NEON|HWY_NEON_BF16|HWY_NEON_WITHOUT_AES|HWY_PPC8|HWY_PPC9|HWY_PPC10|HWY_RVV|HWY_SVE|HWY_SVE_256|HWY_SVE2|HWY_SVE2_128|HWY_WASM|HWY_WASM_EMU256|HWY_Z14|HWY_Z15)" /I"%SRC%" /I"%INC%" /I"%HWY%" /I"%SKCMS%" /I"%BRO%\include"

rem Brotli is plain C; its headers sit in c\include, its units include siblings
rem through relative paths.
set BROFLAGS=/nologo /W3 /MP %MODEFLAGS% %VARIANTFLAGS% /Zi /c /utf-8 /D_CRT_SECURE_NO_WARNINGS /I"%SRC%" /I"%BRO%\include" /I"%BRO%"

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

if %ENCSTALE% equ 0 (
    echo [skip] all %ENCCOUNT% encoder translation units up to date
) else (
    echo [compile] %ENCSTALE% of %ENCCOUNT% encoder translation units
    cd /d "%ENCOBJ%"
    cl %CFLAGS% /Fd"%ENCOBJ%\libjxlenc.pdb" @"%STALEENC%"
    set CLERR=!errorlevel!
    cd /d "%ROOT%"
    if !CLERR! neq 0 (
        echo [error] libjxl encoder compile failed
        exit /b 1
    )
)

if %BROESTALE2% equ 0 (
    echo [skip] all %BROECCOUNT% brotli encoder translation units up to date
) else (
    echo [compile] %BROESTALE2% of %BROECCOUNT% brotli encoder translation units
    cd /d "%BROEOBJ%"
    cl %BROFLAGS% /Fd"%BROEOBJ%\brotlienc.pdb" @"%STALEBROENC%"
    set CLERR=!errorlevel!
    cd /d "%ROOT%"
    if !CLERR! neq 0 (
        echo [error] brotli encoder compile failed
        exit /b 1
    )
)

rem ---------------------------------------------------------------------------
rem bundle
rem ---------------------------------------------------------------------------
rem A response file feeds every object to lib: the command line would exceed the
rem 8191 character limit of cmd once all of them are inline. libjxl.lib gets the
rem decoder objects, which sit in %OBJ% itself and in its brotli subdirectory;
rem libjxlenc.lib gets the encoder objects from %ENCOBJ%.
set OBJLIST=%OBJ%\libjxl_objs.rsp
set ENCOBJLIST=%OBJ%\libjxlenc_objs.rsp
powershell -NoProfile -Command "$q=[char]34; foreach ($f in @(Get-ChildItem -Path '%OBJ%' -Filter '*.obj'; Get-ChildItem -Path '%BROOBJ%' -Filter '*.obj')) { Write-Output ($q + $f.FullName + $q) }" > "%OBJLIST%.body"
powershell -NoProfile -Command "$q=[char]34; foreach ($f in @(Get-ChildItem -Path '%ENCOBJ%' -Filter '*.obj'; Get-ChildItem -Path '%BROEOBJ%' -Filter '*.obj')) { Write-Output ($q + $f.FullName + $q) }" > "%ENCOBJLIST%.body"
> "%OBJLIST%" echo /OUT:"%JXLLIB%"
type "%OBJLIST%.body" >> "%OBJLIST%"
del "%OBJLIST%.body" >nul
> "%ENCOBJLIST%" echo /OUT:"%JXLENCLIB%"
type "%ENCOBJLIST%.body" >> "%ENCOBJLIST%"
del "%ENCOBJLIST%.body" >nul

set OBJCOUNT=0
for /f "usebackq skip=1 delims=" %%A in ("%OBJLIST%") do set /a OBJCOUNT+=1
if %OBJCOUNT% equ 0 (
    echo [error] no decoder object files in %OBJ%
    exit /b 1
)

for %%F in (libjxl.lib libjxlenc.lib) do (
    if exist "%LBDIR%\%%F" del "%LBDIR%\%%F" >nul
)

lib /nologo @"%OBJLIST%"
if errorlevel 1 (
    echo [error] !JXLLIB! bundling failed
    exit /b 1
)
echo [ok] %JXLLIB% (%OBJCOUNT% objects)

set ENCOBJCOUNT=0
for /f "usebackq skip=1 delims=" %%A in ("%ENCOBJLIST%") do set /a ENCOBJCOUNT+=1
if %ENCOBJCOUNT% equ 0 (
    echo [error] no encoder object files in %ENCOBJ%
    exit /b 1
)

lib /nologo @"%ENCOBJLIST%"
if errorlevel 1 (
    echo [error] !JXLENCLIB! bundling failed
    exit /b 1
)
echo [ok] %JXLENCLIB% (%ENCOBJCOUNT% objects)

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
