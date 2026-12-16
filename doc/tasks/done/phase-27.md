## Phase 27 — farbfeld files (`.ff`)

**Goal:** A farbfeld file is recognised and shown as an image instead of producing a
"no decoder" message.

**Extra requirements**

- The extension `.ff` is accepted.
- Layout:

  | Bytes | Description |
  |---|---|
  | 8 | `"farbfeld"` magic value |
  | 4 | 32-Bit BE unsigned integer (width) |
  | 4 | 32-Bit BE unsigned integer (height) |
  | [2222] | 4x16-Bit BE unsigned integers [RGBA] / pixel, row-major |

- The magic is the literal 8-byte ascii string `farbfeld`.
- Pixel channels are decoded as `betoh16(CHANNEL) / 257`.

**Tests**

- `T27.1` — `.ff` maps to the farbfeld format, kind image, and the registry entry for
  it has a handler with `open`, `first` and `close` and no `load`, `next`, `seek`,
  `raster` or `text`.
- `T27.2` — the `farbfeld` magic at offset 0 is recognised as farbfeld by the header,
  for every fixture.
- `T27.3` — opening reports the header's size, one frame, no looping and a seekable
  handle.
- `T27.4` — an opaque picture decodes to its colours and is reported as having no
  alpha.
- `T27.5` — the fourth channel becomes the alpha channel.
- `T27.6` — samples that 257 does not divide decode to the truncated quotient.
- `T27.7` — a header with no pixel data reports a failure at `open`: the file ends
  after 0 of its 4 rows.
- `T27.8` — pixel data cut in the middle of the last row reports the failure at
  `open`, naming the row it reached.
- `T27.9` — a header declaring a width of 0 reports a failure at `open`.
- `T27.10` — bytes that match no farbfeld rule under a `.ff` name report an error.
- `T27.11` — a farbfeld header beats a `.txt` extension.
- `T27.12` — cancellation stops `open` before the header is read and mid-picture, and
  leaves no pixels behind.
- `T27.13` — a still reports `FRAME_DELAY_FOREVER`, has no `next` and no `seek`, and
  frame 0 is the pixels the context holds.
- `T27.14` — an `.ff` file on screen renders as a still image (no play controls).

**Commit.**
