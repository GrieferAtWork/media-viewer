# libjxl (static build)

Upstream: https://github.com/jpegxl/jpegxl (JPEG XL reference implementation), version 0.13.0 (`version.txt`, `source.txt`).

## Build

`build.bat` compiles the decoder half of the library with MSVC x64 and bundles the objects into `lib\libjxl.lib`. Objects and `libjxl.pdb` land in `build\external\libjxl\`; `build.bat --clean` recompiles everything. A unit is recompiled when its `.obj` is missing or older than its own source or than any header in the library.

- Compiled: the codestream and container readers (`decode.cc`, `headers.cc`, `toc.cc`, `box_content_decoder.cc`), the frame/group/ANS/Huffman/modular decoders, the inverse transforms and the render pipeline, the colour management units (`jxl_cms.cc` plus vendored skcms), the JPEG-reconstruction units, the thread parallel runner and highway, and the message slot `base/debug_message.cc`.
- Not compiled: the encoding units (`enc_*`, `encode.cc`, butteraugli), the extras, the tools, the tests and the benchmarks.
- Flags: `/O2 /Oi /Ob2 /Ot /Zi /MP /bigobj /EHsc /std:c++17 /utf-8 /arch:AVX2` plus `/D_CRT_SECURE_NO_WARNINGS`. Both variants are optimized: without optimization every highway operation is a call, which makes the spline/render pipeline ~100x slower. The `-d` lib keeps the debug CRT (`/MTd`) and the assertions (no `NDEBUG`), the `-r` lib adds `/Oy /GL /MT /DNDEBUG`. Only the scalar, SSE2, SSE4 and AVX2 highway targets are built (`HWY_DISABLED_TARGETS` hides the rest); highway selects one at run time.
- Public headers are copied to `include\jxl\` and run through `src\tools\include-relativizer`, so `#include <jxl/decode.h>` resolves without an extra `-I`. `encode.h`/`encode_cxx.h` are deliberately removed: the encoder is not built.
- `version.h`, `jxl_export.h`, `jxl_cms_export.h` and `jxl_threads_export.h` are written by `build.bat` (upstream generates them with cmake; a static lib needs empty export macros and the version from `version.txt`).
- Vendored under `src\third_party`: highway, skcms and brotli.
- Linking `libjxl.lib` needs `kernel32.lib` and the C++ CRT.

## Patches to the upstream tree

- `src/lib/jxl/base/status.h` + `src/lib/jxl/base/debug_message.cc`: `Debug` and `StatusMessage` do not write to standard error; every message goes to a per-thread slot. `JxlLastDebugMessage()` returns the last one on the calling thread, unchanged apart from the trailing newline (empty string when nothing was reported), and `JxlClearDebugMessage()` empties the slot. Both are `extern "C"`.
- `src/lib/jxl/modular/options.h`: `ModularOptions`' constructor fills `splitting_heuristics_properties` from a `static constexpr uint32_t` array instead of a function-local `static const std::vector<uint32_t>`. The upstream vector is filled on first use and its 32-byte buffer is still alive when the process ends, so the debug self-test's leak dump (`doc/leak-detection.md`) reports it as a leak. The values themselves are unchanged: `0, 1, 15, 9, 10, 11, 12, 13`.
- `src/lib/jxl/color_encoding_internal.h` + `src/lib/jxl/color_encoding_internal.cc`: `ColorEncoding::SRGB()` and `ColorEncoding::LinearSRGB()` build the encoding on every call (`CreateC2(...)[is_gray ? 1 : 0]`) instead of returning a copy of a function-local `static` cache; the cached entries' ICC vectors stay allocated until the process ends and show up as two ~500-byte leaks in the debug self-test's leak dump (`doc/leak-detection.md`). `CreateICC()` still runs: `ColorSpaceTransform::Init` and `JxlCmsInit` reject an empty ICC profile.
