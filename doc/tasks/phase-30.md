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

- `T30.1 <name>` — <observable assertion>. <!-- TODO: Implementer must fill -->
- ...

**Commit.**
