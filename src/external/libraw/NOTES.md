# LibRaw (static build)

Upstream: https://www.libraw.org/download, version 0.22.3 (`version.txt`, `source.txt`).

## Build

`build.bat` compiles the 79 upstream LibRaw translation units (the `Makefile.am`
list) with MSVC x64 and bundles them into `lib\libraw.lib`. Objects and
`libraw.pdb` land in `build\external\libraw\`. Only units whose `.obj` is missing
or older than its source or the newest header in the library are recompiled.

- `*_ph.cpp` (`preprocessing_ph`, `postprocessing_ph`, `write_ph`) are not part of
  the upstream build and are not compiled.
- Flags: `/TP /EHsc /O2 /Zi /MP /DWIN32 /DLIBRAW_NODLL /DLIBRAW_NO_WINSOCK2`
  plus `/D_CRT_SECURE_NO_WARNINGS` and `/I<src root>` (needed so the
  library-private `internal/...` includes resolve).
- OpenMP is off: `LIBRAW_USE_OPENMP` stays undefined.
- Public headers are copied flat into `include\` (`libraw.h`, `libraw_types.h`,
  `libraw_const.h`, `libraw_internal.h`, `libraw_alloc.h`, `libraw_datastream.h`,
  `libraw_version.h`); their cross-includes are relative.
- Linking `libraw.lib` needs `kernel32.lib` and the C++ CRT only — `ws2_32.lib` is
  never referenced.
- A batch variable must not be called `LIB`: `vcvars.bat` overwrites `%LIB%` with
  the linker's library search path.

## Patches to the upstream tree

- `src/internal/defines.h`: under `LIBRAW_NO_WINSOCK2` the `winsock2.h` include and
  its `#pragma comment(lib, "ws2_32.lib")` are replaced by inline
  `htonl`/`ntohl`/`htons`/`ntohs` byte swaps (the target is x86/x64, little-endian).
  Users: `file_write.cpp`, `sony.cpp`, `postprocessing_utils_dcrdefs.cpp`,
  `mem_image.cpp`, `read_utils.cpp`, `ext_preprocess.cpp`, `decoders_dcraw.cpp`,
  `fp_dng.cpp`, `unpack_thumb.cpp`, `apply_profile.cpp`.
- `src/libraw/libraw_datastream.h`: under `LIBRAW_NO_WINSOCK2` includes
  `<windows.h>` instead of `<winsock2.h>` (`HANDLE`/`TCHAR` for
  `LibRaw_windows_datastream`).
- `src/src/utils/raw_header_probe.cpp`: adds the C-callable
  `is_raw_image_header(head, head_len)`, declared in `raw_probe.h`. The head bytes
  are zero-padded to 2048 and run through `identify()` through a buffer
  datastream; the result is true when `identify()` picked a decoder for a raw
  format. A NULL or empty head returns false. `libraw.h` is the unmodified
  upstream copy.
