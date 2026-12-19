# `dec_jxr.c` — JPEG XR

`src/app/decoder/dec_jxr.c`, `src/app/decoder/dec_jxr.h`

The HD Photo container is read through a `struct WMPStream` built on the decoder's
`ByteSource` (`src\external\libjxr`, built by `src\external\libjxr\build.bat`), so
the file is never held whole in memory; libjxr's format converter brings the
samples to 8-bit gray, RGB or RGBA and the reader turns those into BGRA.

| part | contents |
|---|---|
| header | `II`, the compression marker `BC` with the version byte, the PFD offset and the PFD entries |
| pixels | the tile data, in the pixel format the PFD names |

- `open` streams the container in 4096-byte blocks, decodes it and reports
  `width`, `height`, `frames = 1`, `loops = 1`, `can_seek` from the handle.
- The stream's `Read` reports `WMP_errFileIO` when the source runs out, so a cut
  container fails inside libjxr rather than silently decoding a short picture;
  `EOS` answers from that same flag; `Write` refuses with
  `WMP_errInvalidArgument`; `Close` only clears the pointer, the object is freed
  by the reader.
- The target pixel format is `32bppRGBA` when the picture carries alpha,
  `8bppGray` when it is `Y_ONLY`, `24bppRGB` otherwise. `PKFormatConverter` does
  the sample-depth work (48bppRGB, 16bppGray, BlackWhite, 32bppRGB101010, half
  and fixed-point formats); when it refuses a format, the reader copies the
  samples itself and scales 16-bit samples by 257. A picture whose converted
  depth is not 1 or 2 bytes per component is refused.
- CMYK, YUV 4:2:0, YUV 4:2:2 and N-component tiles are decoded as RGB by setting
  `guidPixFormat` and `wmiI` before the converter runs; a planar alpha band is
  requested with `wmiSCP.uAlphaMode = 2` when the pixel format has the alpha bit.
- Every frame reports `FRAME_DELAY_FOREVER`; there is no `next` and no `seek`.
- Cancellation is checked before the container read and on every stream read; a
  cancelled read returns `WMP_errFileIO` and the decode stops with
  `LOAD_CANCELLED`.
- Failures name the libjxr call and its error code: `libjxr could not create a
  JPEG XR decoder: <libjxr message> (code N)`, `libjxr could not read the JPEG XR
  container: ...`, `libjxr could not read the size of the JPEG XR picture: ...`,
  `libjxr read the JPEG XR picture as WxH`, `the JPEG XR picture is WxH, too large
  to decode`, `libjxr could not read the pixel format of the JPEG XR picture: ...`,
  `libjxr has no RGB pixel format for a JPEG XR picture ...`, `libjxr cannot
  convert a JPEG XR picture of <format> to <format> ...`, `libjxr decoded the JPEG
  XR picture as <n>-component <color> in <depth> samples (N bits per pixel), which
  the viewer cannot display`, `libjxr could not decode the JPEG XR picture: ...`.
- Frame 0 is kept in the context and handed over with `loader_hand_over_frame`;
  `close` releases the decoder, the converter, the stream object, the buffers,
  the handle and the context.

## Fixtures (`src/app/tests/fixtures_jxr.c`)

Encoded with the vendored libjxr encoder (`PKImageEncode_Create_WMP`), all
subbands kept and no flex bits trimmed, so the decoded samples are the seeded
ones. The samples come from `fixture_expected_pixel(seed, x, y, ...)`; a 16-bit
fixture stores `value * 257`, so the 8-bit raster reads back the same value.
`fixture_jxr_sample(spec, x, y, channel)` is the sample in the file and
`fixture_jxr_pixel(spec, x, y, ...)` the byte the decoder reads back from it.
Subsampled and CMYK pictures are a single flat colour; a decoded pixel of those
may differ from the encoded one by up to `fixture_jxr_tolerance(spec)`.

| name | shape | used by |
|---|---|---|
| `jxr_rgb.jxr` | 40x30 RGB, seed 90 | T28.2, T28.3, T28.4, T28.13, T28.14 |
| `jxr_alpha.jxr` | 20x16 RGBA with planar alpha, seed 91 | T28.2, T28.3, T28.5, T28.15 |
| `jxr_gray.jxr` | 24x18 gray, seed 92 | T28.2, T28.3, T28.6 |
| `jxr_16bit.jxr` | 8x8 RGB with 16-bit samples, seed 93 | T28.2, T28.3, T28.7 |
| `jxr_gray16.jxr` | 12x10 gray with 16-bit samples, seed 94 | T28.3, T28.16 |
| `jxr_rgba16.jxr` | 10x8 RGBA with 16-bit samples and planar alpha, seed 95 | T28.3, T28.17 |
| `jxr_yuv422.jxr` | 32x24 one colour encoded as YUV 4:2:2, seed 96 | T28.3, T28.18 |
| `jxr_yuv420.jxr` | 32x24 one colour encoded as YUV 4:2:0, seed 97 | T28.3, T28.18 |
| `jxr_cmyk.jxr` | 16x12 one colour encoded as CMYK, seed 98 | T28.3, T28.19 |
| `jxr_head_only.jxr` | the first 20 bytes of `jxr_rgb.jxr` | T28.8 |
| `jxr_cut.jxr` | `jxr_rgb.jxr` cut to 40 bytes | T28.9 |
| `not_jxr.jxr` | 16 bytes matching no container rule | T28.10 |
| `jxr_as_txt.txt` | the bytes of `jxr_rgb.jxr` under a `.txt` name | T28.11 |
| `jxr_as_wdp.wdp` | the bytes of `jxr_rgb.jxr` under a `.wdp` name | T28.12 |
| `jxr_as_hdp.hdp` | the bytes of `jxr_rgb.jxr` under a `.hdp` name | T28.12 |

## Tests

T28.1–T28.19 (routing and the `II`+`BC` marker, geometry, RGB/alpha/gray pictures,
16-bit samples, YUV and CMYK tiles within their tolerance, a header-only file, a
cut file, a non-XR file, `.hdp`/`.wdp` names, cancellation, frame handover,
on-screen still media). Full catalogue: `doc/selftest.md`.
