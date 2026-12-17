## Phase 30 — WBMP files (`.wbmp`)

**Goal:** A WBMP file is recognised and shown as an image instead of producing a
"no decoder" message.

**Extra requirements**

- The extension `.wbmp` is accepted.
- Layout:

  | Bytes | Description |
  |---|---|
  | 1 | type field: `0` |
  | 1+ | extended header: septets, ending with the first byte whose bit 7 is clear (at least one byte) |
  | 1+ | width: septets |
  | 1+ | height: septets |
  | 1+ | bitmap: `ceil(width / 8) * height` bytes, 1 bit per pixel, MSB first, each row padded to a byte boundary; `0` = black, `1` = white |

- Septets ("MBI" integers): every byte carries 7 data bits (`& 0x7f`); bit 7 (`0x80`)
  means another septet follows; the most significant septet comes first. A value that
  fits in 7 bits is a single byte.
- The extended header is normally the single byte `00`, so the width starts at byte 2.
- The picture is monochrome.
- **Identifying a header.** WBMP has no magic value, so `bytes[0] == 0` alone is not
  enough. The rule is structural and must work on the head bytes only — the length of
  the input is unknown when it is a pipe:
  - byte 0 is `0`, and the extended header, width and height septets all sit inside the
    head;
  - the extended header has at least one byte;
  - width and height are non-zero, each encoded in at most 5 septets, with no leading
    zero septet;
  - the rule is tried after every other rule whose head starts with `00` (ico, cur,
    mpeg, jbig, tga), so those win; unless the extension is `.wbmp`. Then, wbmp always
    wins as long as the first byte is 0.

**Tests**

- `T30.1` — `.wbmp` is routed to the `wbmp reader`: the handler's name, kind,
  `open`/`first`/`close` and the absence of `next`, `seek`, `load`, `text` and
  `raster`; `.wbmp` and `.WBMP` map to the format, `.wbm` does not, and the
  format is kind image and named `wbmp`.
- `T30.2` — the septet header identifies the picture: `wbmp_plain.wbmp`,
  `wbmp_odd.wbmp`, `wbmp_big.wbmp`, `wbmp_ext_header.wbmp` and `wbmp_odd.bin` are
  recognised by their header, not by the name, and none of them is reported as a
  truncated head.
- `T30.3` — `open` reports the geometry of every fixture: the declared size,
  `frames = 1`, `loops = 1` and a seekable handle.
- `T30.4` — a picture decodes to black and white: every pixel of
  `wbmp_plain.wbmp` is the black or white its bitmap bit says, alpha 255, and
  the image carries no alpha.
- `T30.5` — a row ends in padding bits, not pixels: `wbmp_odd.wbmp` (13 wide)
  decodes to exactly 13 columns.
- `T30.6` — dimensions of several septets are read: `wbmp_big.wbmp` (200x130)
  and `wbmp_ext_header.wbmp` (a two-septet extended header) decode to their
  pixels.
- `T30.7` — a bitmap that never starts is reported: `wbmp_header_only.wbmp`
  fails to open with a wbmp error and leaves no context.
- `T30.8` — a bitmap cut mid-file is reported: `wbmp_cut.wbmp` fails with
  "the wbmp file ends after 7 of its 10 rows".
- `T30.9` — a bad header says what is wrong with it: a zero width reports a
  leading zero septet, a type byte of 1 reports "type byte is 1", and
  `wbmp_zero_width.bin` and `wbmp_six_septets.bin` (no `.wbmp` name) are not
  identified as WBMP.
- `T30.10` — bytes named `.wbmp` that are none: `not_wbmp.wbmp` is identified by
  its extension and fails to decode with a wbmp error.
- `T30.11` — the `.wbmp` name beats another header: `icon_as_wbmp.wbmp` probes
  as WBMP by its header rule and fails to decode; `wbmp_as_ico.ico` is
  identified as WBMP by its structure.
- `T30.12` — wbmp bytes beat a text extension: `wbmp_as_txt.txt` probes as WBMP
  and decodes to its pixels.
- `T30.13` — cancellation stops the decode: a predicate that trips before the
  header, one that trips on the first bitmap row, and one that trips before the
  frame handover all return `LOAD_CANCELLED` and leave no pixel buffers.
- `T30.14` — a still is held forever and has no next frame: frame 0 reports
  `FRAME_DELAY_FOREVER`, can be handed over twice, and the handler has no `next`.
- `T30.15` — integration: `wbmp_plain.wbmp` on screen is kind image, format
  `wbmp`, natural size 24x16, with no Play/Pause control.

**Commit.**
