## Phase 31 — Sun Raster files

**Goal:** A Sun Raster (Sun bitmap) file is recognised and shown as an image instead of
producing a "no decoder" message.

**Extra requirements**

- The extensions `.ras`, `.sun`, `.sunras`, `.im1`, `.im8`, `.im24` and `.im32` are accepted.
- **Header**: 32 bytes, eight big-endian 32-bit unsigned fields (a little-endian head is
  not a Sun Raster).

  | Bytes | Field |
  |---|---|
  | 0..3 | magic `59 A6 6A 95` |
  | 4..7 | width, in pixels |
  | 8..11 | height, in pixels |
  | 12..15 | depth: bits per pixel — `1`, `4`, `8`, `24`, `32` |
  | 16..19 | length: byte count of the pixel data; `0` means unknown |
  | 20..23 | type: `0` old, `1` standard, `2` run-length encoded, `3` RGB, `4` TIFF, `5` IFF, `65535` experimental |
  | 24..27 | colour map type: `0` none, `1` RGB, `2` raw |
  | 28..31 | colour map length, in bytes |

- The magic alone identifies the format; the whole header must be readable before it is
  trusted. Every header field must fit in a positive signed 32-bit value (bit 31 clear).
  A zero width or height, a depth outside `1/4/8/24/32`, a type outside
  `0/1/2/3/4/5/65535`, a map type outside `0/1/2`, a map type `1` whose length is not a
  multiple of `3`, a map length above `768`, or a non-zero map length with map type `0` are
  all refused. Types `4`, `5` and `65535` are valid headers but unsupported content (see
  below). `length` is a hint only: the pixel data is sized from width, height and depth,
  never from it — for type `2` it is the size of the compressed stream instead. Bytes
  between the end of one picture's raster and the next magic are ignored.
- Several pictures may be concatenated in one file: after the pixel data of one picture
  another magic may follow, and each such picture is a separate frame of the same item.
  Each frame carries its own header, map and pixel data, and each may use its own depth,
  type and map.
- **Colour map**: read straight after the header, before the pixel data.
  - type `1` (RGB): the map is stored as three planes — `length / 3` red bytes, then
    `length / 3` green bytes, then `length / 3` blue bytes. Entry *i* is
    `(R[i], G[i], B[i])`. A `1`-bit picture's map is normally three entries (`6` bytes),
    but a longer one is read the same way; entries the depth cannot address are ignored.
  - type `2` (raw): `length` bytes, one gray value per index.
  - a map on a `24`- or `32`-bit image is read and skipped: those pixels carry their
    colour directly.
  - a map type `1` with a length of `0` behaves as no map.
  - type `0`: no map. A `1`-bit pixel with its bit set is black, a clear bit white. A
    `4`-bit index runs from `0` black to `15` white, an `8`-bit pixel is gray as-is, and
    every such pixel has alpha 255.
- **Pixel data**: rows top to bottom. Each row takes exactly
  `((width * depth + 15) / 16) * 2` bytes — a whole 16-bit word, so a row whose
  `width * depth` is not a multiple of 16 carries one trailing padding byte that holds
  no pixels.
  - depth 1: 1 bit per pixel, most significant bit first, then padding.
  - depth 4: two pixels per byte, high nibble first.
  - depth 8: one byte per pixel.
  - depth 24: type `3` stores red, green, blue; every other supported type stores
    blue, green, red.
  - depth 32: the colour bytes come first and the fourth byte of the pixel carries no
    colour: type `3` red, green, blue; every other supported type blue, green, red.
    Pictures written by the format itself put the pixel's alpha in that fourth byte
    (`0` transparent, `255` opaque). The picture reports alpha only when its pixels
    carry different alpha bytes and the pixels those bytes hide share one colour;
    otherwise all pixels are drawn fully opaque.
  - a pixel of every other kind (1, 4, 8 or 24 bits) has alpha 255.
- **Run-length encoding** (type `2`): the escape works on bytes, so a run covers whole
  pixels of any depth. The pixel data is one continuous stream that includes every row's
  padding byte, so a run may span a row boundary. Any byte other than `128` is a literal.
  `128` is an escape; the byte after it decides:
  - `0` → a literal `128` value;
  - `n > 0` → the byte after that is repeated `n + 1` times (up to 256).
  Decoding stops when the stream has produced `height * ((width * depth + 15) / 16) * 2`
  bytes — the same byte count an uncompressed image has — and any remaining input is
  ignored. A stream that runs out before that is a decode failure.
- Every depth above decodes with either encoding: `1`, `4`, `8` (with or without a map),
  `24` and `32`, uncompressed or run-length encoded.
- Types `4`, `5` and `65535` are named by the format but not decoded: the error says so.

**Tests**

- `T31.1` — `.ras`, `.sun`, `.sunras`, `.im1`, `.im8`, `.im24` and `.im32` route to the
  sun raster reader; it is kind image, has open/first/next/seek/close and no text or
  raster path; an unknown extension such as `.rsz` does not.
- `T31.2` — the big-endian magic identifies the picture: `rast_mono.ras`, `rast_4bit.ras`,
  `rast_rgba.ras`, `rast_odd.bin` and `rast_as_txt.txt` probe as Sun Raster from their
  header, with the rule named `Sun Raster magic 59 A6 6A 95`.
- `T31.3` — open reports geometry: width/height of the widest/tallest picture, one frame
  per picture, `loops` 1 and seekability; `rast_two.ras` reports 2 frames.
- `T31.4` — a little-endian head is none: `rast_le.ras` is identified only by its
  extension and fails with "no magic 59 A6 6A 95 at its start".
- `T31.5` — a mapless picture uses its depth's ramp: 1-bit set=black/clear=white,
  4-bit index*17, 8-bit gray as-is, and none of them report alpha.
- `T31.6` — rows are padded to a 16-bit word: 24x1 is 4 bytes, 13x4 is 8, 10x8 is 10,
  16x24 is 48, 8x32 is 32; `rast_4bit.ras` decodes to exactly 13 columns.
- `T31.7` — the colour map is read before the pixels: a 768-byte RGB map, a 16-byte raw
  map, a 6-byte map on a 1-bit picture, a 768-byte map whose entries the depth cannot
  reach, and a map on a 24-bit picture that is read and skipped.
- `T31.8` — the channel order follows the type: `rast_rgb24.ras` (type 3, red first) and
  `rast_bgr24.ras` (type 1, blue first) of the same colour decode identically.
- `T31.9` — a 32-bit pixel carries its alpha in the byte after its colour: type 3 and
  type 1 pictures report alpha with that byte as the alpha; `rast_alpha0.ras` (all alpha
  bytes zero), and
  `rast_alpha_diff.ras` (alpha 0 on pixels of different colours) are drawn fully opaque
  and report no alpha; `rast_alpha_flat.ras` (alpha 0 on pixels of one colour) keeps its
  alpha.
- `T31.10` — a run-length stream decodes byte by byte: `rast_rle8.ras` holds the literal
  escape `128 0`, a `128 n` run spanning a row's padding byte, and trailing junk that is
  ignored; `rast_rle_long.ras` holds the longest run, `128 255 value`.
- `T31.11` — runs work at every depth: 1, 4, 8, 24 and 32 bits run-length encoded.
- `T31.12` — every depth decodes with either encoding: 1/4/8 with and without maps, 24 and
  32, uncompressed and run-length.
- `T31.13` — the `length` field is a hint only: `rast_wronglen.ras` (0) and
  `rast_biglen.ras` (99999) decode to their pixels.
- `T31.14` — several pictures are several frames: `rast_two.ras` walks picture 0, picture 1,
  then `LOAD_END`; `seek` returns picture 0 again, and `seek(2)`/`seek(-1)` report
  "out of range". Each picture has its own size.
- `T31.15` — a header that refuses itself says why: zero width, zero height, depth 16,
  type 7, an RGB map of 7 bytes, a map of 771 bytes, a 12-byte map with map type 0 and a
  width of 2147483649 each fail to open and leave no context.
- `T31.16` — a head shorter than the header is reported: `rast_truncated.ras` (20 bytes)
  probes as Sun Raster but fails with "its header is shorter than 32 bytes";
  `not_rast.ras` is identified by extension only and fails to decode; `png_as_rast.ras`
  is identified as PNG by its signature.
- `T31.17` — pixel data cut short is reported: `rast_cut.ras` fails with "the sun raster
  picture ends after 3 of its 16 rows", `rast_rle_cut.ras` with "run-length stream ends
  after".
- `T31.18` — types 4, 5 and 65535 open but name themselves: each reports "type N (TIFF /
  IFF / experimental); that raster type is not decoded".
- `T31.19` — cancellation stops the decode: a predicate that trips before the read, one
  that trips mid-read and one that trips during the row expansion return
  `LOAD_CANCELLED` and leave no pixel buffers.
- `T31.20` — frame 0 is handed over: the non-streaming handover and the last call both
  produce the picture, and closing leaves no buffers.
- `T31.21` — integration: `rast_mono.ras` on screen is kind image, format `sun raster`,
  natural size 24x16, with no Play/Pause control.
- `T31.22` — integration: `rast_two.ras` is multi-frame media with 2 frames, starts paused,
  each picture held `FRAME_DELAY_FOREVER`, the seek bar spans 0..1, and Next/Previous
  frame step through the pictures without ever starting playback.

**Commit.**
