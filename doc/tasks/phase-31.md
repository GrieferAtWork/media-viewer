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
  - depth 32: a leading transparency byte, then type `3` red, green, blue or every
    other supported type blue, green, red. The leading byte is the pixel's alpha
    (`0` transparent, `255` opaque) and makes the picture report alpha; it holds no
    colour.
  - a pixel of every other kind (1, 4, 8 or 24 bits) has alpha 255.
- **Run-length encoding** (type `2`): the escape works on bytes, so a run covers whole
  pixels of any depth. The pixel data is one continuous stream that includes every row's
  padding byte, so a run may span a row boundary. A byte `< 128` is a literal pixel.
  `128` is an escape; the byte after it decides:
  - `0` → a literal `128` value;
  - `n > 0` → the next byte is repeated `n` times.
  Decoding stops when the stream has produced `height * ((width * depth + 15) / 16) * 2`
  bytes — the same byte count an uncompressed image has — and any remaining input is
  ignored. A stream that runs out before that is a decode failure.
- Every depth above decodes with either encoding: `1`, `4`, `8` (with or without a map),
  `24` and `32`, uncompressed or run-length encoded.
- Types `4`, `5` and `65535` are named by the format but not decoded: the error says so.

**Tests**

- `T31.1 <name>` — <observable assertion>. <!-- TODO: Implementer must fill -->
- ...

**Commit.**
