# `dec_raw.c` — camera raw (LibRaw)

`src/app/decoder/dec_raw.c`, `src/app/decoder/dec_raw.h`

Files whose header carries one of the camera raw magics (`FMT_RAW`, see
`doc/mediatype.md`) go through `libraw_init` →
`libraw_open_buffer` → `libraw_unpack` → `libraw_dcraw_process` →
`libraw_dcraw_make_mem_image`, the C API of the statically linked
`src\external\libraw\lib\libraw-d.lib` / `libraw-r.lib` (`LIBRAW_NODLL` is defined before
`libraw.h` so the symbols are not `dllimport`-decorated).

| step | what happens |
|---|---|
| open | the stream is read whole into memory in 4096-byte blocks (LibRaw seeks inside it); `libraw_open_buffer` identifies the format, `libraw_get_iwidth`/`get_iheight` give the geometry, `frames`/`loops` are 1 and `can_seek` is false |
| load | `libraw_unpack_thumb` + `libraw_dcraw_make_mem_thumb`; a `LIBRAW_IMAGE_BITMAP` preview of 8 bits and 1 or 3 channels is converted and handed to the sink. No preview, or a JPEG one, is not an error |
| first | `libraw_unpack` once per context, `libraw_dcraw_process`, `libraw_dcraw_make_mem_image`, RGB → BGRA with alpha 255, then `loader_hand_over_frame` |
| close | `libraw_close`, the source handle, the buffered bytes |

Cancellation is wired to LibRaw's progress handler (`libraw_set_progress_handler`):
`raw_progress_cb` asks the loader's cancel predicate and returns non-zero to stop.
Every call that can be cut short — `open_buffer`, `unpack`, `unpack_thumb`,
`dcraw_process`, `make_mem_image`/`make_mem_thumb` — is preceded by `raw_hook` and
maps `LIBRAW_CANCELLED_BY_CALLBACK` to `LOAD_CANCELLED`. Failures report
`libraw_strerror(code)` plus the code.

LibRaw also serves as the sub-decoder a TIFF file falls back to when libtiff cannot
read it (`doc/decoders/tiff.md`).

## Fixtures (`src/app/tests/fixtures_raw.c`)

`fixture_write_dng(name, w, h, bands, tw, th, preview_seed)` writes a little-endian
DNG by hand: TIFF magic `II`, revision 42, IFD0 with `NewSubfileType` 0,
`BitsPerSample` 16, `Compression` 1, `PhotometricInterpretation` 34892,
`SamplesPerPixel` 3 and `DNGVersion` 1.0 — no colour filter array, so the samples
are straight RGB. The raw plane is `w*h*3` 16-bit samples: row `y` of band
`y / (h / bands)` is the flat value `fixture_raw_band_value(band) = (band+1)*10000`.
When `tw` and `th` are non-zero a second IFD follows — `NewSubfileType` 1, 8-bit
RGB, uncompressed — carrying `fixture_expected_pixel(preview_seed, x, y)`.
`fixture_write_dng_short(name, w, h, bands)` declares the full strip in
`StripByteCounts` and writes only half of it.

| name | shape | used by |
|---|---|---|
| `raw_bands.dng` | 64x48, four twelve-row bands, 16x12 preview (seed 301) | T20.2, T20.3, T20.4, T20.6, T20.8, T20.9 |
| `raw_plain.dng` | 32x24, two twelve-row bands, no preview | T20.2, T20.5; its bytes under a `.tif` name: T22.21 |
| `raw_short.dng` | 32x32, two bands, half the declared strip present | T20.7 |

## Tests

T20.1–T20.9 (routing by the raw header magic, geometry, band values, the IFD1
preview, cancellation, a short strip). Full catalogue: `doc/selftest.md`.
