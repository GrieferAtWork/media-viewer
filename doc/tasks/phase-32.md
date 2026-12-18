## Phase 32 — Silicon Graphics Image files (`.sgi`, `.rgb`, `.rgba`, `.bw`, `.int`, `.inta`)

**Goal:** An SGI (Silicon Graphics Image / "RGB") file is recognised and shown as an image
instead of producing a "no decoder" message.

**Extra requirements**

- The extensions `.sgi`, `.rgb`, `.rgba`, `.bw`, `.int` and `.inta` are accepted.

### The format

One picture per file; the header has no frame or loop field. Every multi-byte value — header
fields, samples, RLE tokens — is big-endian.

**Header** — 512 bytes at offset 0:

| Bytes | Field | Meaning |
|---|---|---|
| 0..1 | magic | `01 DA` (`0x01DA`, decimal 474) |
| 2 | storage | `0` uncompressed, `1` run-length encoded |
| 3 | bytes_per_channel | `1` (8-bit samples) or `2` (16-bit samples) |
| 4..5 | dimension | `1` one plane, one scanline; `2` one plane, several scanlines; `3` several planes, several scanlines |
| 6..7 | xsize | width, in pixels |
| 8..9 | ysize | number of scanlines |
| 10..11 | zsize | number of planes |
| 12..15 | pixmin | unused |
| 16..19 | pixmax | unused; never scales samples |
| 20..23 | dummy | unused |
| 24..103 | name | 80-byte NUL-terminated image name; unused |
| 104..107 | colormap | pixel-data kind: `0` plain, `1` dithered packed RGB (3 bits R, 3 bits G, 2 bits B), `2` indices into a stored palette (one plane), `3` palette-only file |
| 108..511 | dummy | unused, pads the header to 512 |

**Validation.** The magic identifies the format; `DA 01` does not. Refuse a header shorter
than 512 bytes, a `storage` other than `0`/`1`, a `bytes_per_channel` other than `1`/`2`, a
`dimension` other than `1`/`2`/`3`, a `colormap` other than `0` (name the value in the
error), or a plane count outside the rules below. `xsize`, `ysize` and `zsize` are 16-bit,
so `65535` is each one's maximum.

`width = xsize`. `plane_count = zsize` for dimension `3`, `1` for dimensions `1` and `2`:
refuse a `zsize` other than `1` for those two, and one other than `1`, `3` or `4` for
dimension `3`. `height = ysize` (refuse `0`), except for dimension `1`, where `height` is
`1` whatever `ysize` says.

**Pixel layout.** Planes follow one another, never interleaved: plane 0 red, plane 1 green,
plane 2 blue, plane 3 alpha — not the BGRA order the viewer draws with. Within a plane the
scanlines come bottom row first (scanline 0 is the bottom row) and their samples run left to
right.
Samples are unsigned. One plane is gray (red = green = blue), three is RGB, a fourth is alpha
with `0` transparent and `255` opaque; with fewer than four planes every pixel's alpha is
`255`. Every 16-bit sample, alpha included, is reduced to 8 bits by integer division by
`257`, so `65535` becomes `255`.

**Uncompressed data** starts at byte 512: plane 0's scanlines bottom-to-top, then plane 1's,
and so on. Each scanline is exactly `width * bytes_per_channel` bytes, no padding. The file
must be at least `512 + width * height * plane_count * bytes_per_channel` bytes; bytes after
the last scanline are ignored. That byte count needs 64 bits: `65535 * 65535 * 4 * 2` is
`34359737800`.

**Run-length data** also starts at byte 512: an offset table followed by a length table, each
`height * plane_count` big-endian 32-bit unsigned entries, so the file is at least
`512 + 8 * height * plane_count` bytes and every compressed block starts at or after that
byte. Entry `y + z * height` of each table (`z` = plane, `y` = scanline within it, `y = 0` the
bottom row — the same row order as the uncompressed layout) is that scanline's absolute start
offset from byte 0 and its compressed byte count. The tables are independent: a length is not
the difference of neighbouring offsets. Blocks need not follow table order — offsets may be
unsorted, overlap or leave gaps — so every scanline is decoded by seeking to its own offset,
which may be odd even when its samples are 16-bit. RLE needs a source that can be re-read at
an arbitrary position.

Before decoding, refuse an offset below the first compressed byte, an offset or
`offset + length` past the end of the file, or a `length` above `4 * width + 10`.

Each scanline is decoded from its own offset over exactly its own `length` bytes until it
holds `width` samples:

- `bytes_per_channel` 1 — a token is one byte; `count = token & 0x7f`, literal flag =
  `token & 0x80`. `count == 0` ends the scanline (`00` is the terminator the format writes;
  `80` also counts as `0`). Flag clear: the byte after the token is repeated `count` times.
  Flag set: the `count` bytes after the token are literal samples, taken in order.
- `bytes_per_channel` 2 — a token is a big-endian 16-bit value with the same `count` and
  literal flag in its low byte; its high byte is ignored (`0` in files the format writes).
  `count == 0` ends the scanline. Flag clear: the big-endian 16-bit value after the token is
  repeated `count` times. Flag set: the `count` big-endian 16-bit values after it are literal
  samples, taken in order.

`count` counts samples, never bytes, and is at most `127`. A scanline is complete once it
holds `width` samples; the rest of its `length` is ignored. Refuse the file if a token, or
anything a token refers to, runs past the scanline's `length` or past the end of the file, if
`count` exceeds the samples still needed, or if the scanline ends — by a terminator or by its
`length` — before `width` samples are filled.

### Tests

- `T<N>.1 <name>` — <observable assertion>. <!-- TODO: Implementer must fill -->
- ...

**Commit.**
