# `dec_j2k.c` — JPEG 2000 (libopenjpeg)

`src/app/decoder/dec_j2k.c`, `src/app/decoder/dec_j2k.h`

libopenjpeg (OpenJPEG 2.5.4, `src\external\libopenjpeg`, statically linked by
`src\external\libopenjpeg\build.bat`) does the whole decode; `OPJ_STATIC` is
defined before `openjpeg.h` in every file that includes it.

| part | contents |
|---|---|
| codestream | starts with the SOC marker `FF 4F`; the image size is the CSIZ box's reference-grid area (`x1 - x0`, `y1 - y0`) |
| container | the JP2 signature box `jP  ` + `0D 0A 87 0A`, then boxes; the codestream is the body of the first `jp2c` box. A box whose size field is 1 carries its real size in the 8 bytes after the type |
| components | one per band; `prec`/`sgnd` describe the sample, `dx`/`dy` the sampling grid |

- `open` locates the codestream — offset 0 for a bare one, the byte after the
  header of the first `jp2c` box for a container — and builds an
  `opj_stream_t` over the handle with `J2K_READ_BLOCK` (4096) byte reads, a skip
  function and, for a re-windable handle, a seek function. The read callback
  returns `-1` at the end of the stream. It reports `width`/`height`,
  `frames = 1`, `loops = 1`, `can_seek` from the handle.
- 1 component is gray (r=g=b), 3 are r/g/b, 4 make the fourth the alpha; any
  other count is a failure. A signed sample is biased by `1 << (prec - 1)`, and
  a precision above 8 is scaled to 0..255.
- Every frame reports `FRAME_DELAY_FOREVER`; there is no `next` and no `seek`.
- Cancellation is checked before the header read, before the decode and before
  every raster row; the read callback ends the stream when it fires.
- Failures: `the JPEG 2000 file carries no codestream`,
  `libopenjpeg could not read the JPEG 2000 header: <message>`,
  `libopenjpeg could not decode the image: <message>`,
  `libopenjpeg read the JPEG 2000 image as WxH`,
  `libopenjpeg decoded N components; 1, 3 and 4 are read`.
- Frame 0 is kept in the context and handed over with `loader_hand_over_frame`;
  `close` closes the handle, frees the frame and the context.

## Fixtures (`src/app/tests/fixtures_j2k.c`)

`fixture_write_j2k(spec)` encodes a seeded raw picture with FFmpeg's native
`jpeg2000` encoder at `-pred dwt53`, the reversible transform, so a fixture
reproduces the seeded pixels bit for bit. `-format j2k` writes the bare
codestream; without it FFmpeg writes the JP2 container.

| name | shape | used by |
|---|---|---|
| `jp2_rgb.jp2` | 40x30 RGB, seed 60 | T25.1, T25.2, T25.3, T25.4, T25.12, T25.13, T25.14 |
| `jp2_gray.jp2` | 24x18 gray, seed 61 | T25.2, T25.3, T25.5 |
| `jp2_rgba.jp2` | 20x16 RGBA, seed 62 | T25.3, T25.6 |
| `jp2_tiles.jp2` | 64x48 RGB in 16x16 tiles, seed 63 | T25.3, T25.7 |
| `j2k_raw.j2c` | 32x24 RGB bare codestream, seed 64 | T25.2, T25.3, T25.8 |
| `jp2_head_only.jp2` | the first 12 bytes of `jp2_rgb.jp2`, signature box only | T25.9 |
| `j2k_cut.j2c` | the first 60 bytes of `j2k_raw.j2c` | T25.9 |
| `not_jp2.jp2` | 16 bytes matching no JPEG 2000 rule | T25.10 |
| `jpm_wrapped.jpm` | `j2k_raw.j2c` inside a container with boxes ahead of the `jp2c` box | T25.15 |
| `jpf_wrapped.jpf` | the same, with the `jp2c` box sized by the 64-bit field a size of 1 introduces | T25.16 |
| `jp2_as_txt.txt` | the bytes of `jp2_gray.jp2` under a `.txt` name | T25.11 |

## Tests

T25.1–T25.16 (routing and the extension list, the signature box and the SOC
marker, geometry, RGB/gray/alpha components, tiled and bare codestreams, a
codestream behind other boxes including a 64-bit box size, cut and non-JPEG 2000
files, cancellation, frame handover, on-screen still media). Full catalogue:
`doc/selftest.md`.
