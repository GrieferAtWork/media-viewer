## Phase 23 — JBIG files (`.jbg`, `.jbig`)

**Goal:** A JBIG file is recognised and shown as an image instead of producing a
"no decoder" message.

**Extra requirements**

- The extensions `.jbg` and `.jbig` are accepted.
- The pixels come from libjbig (`src\external\libjbig\lib\libjbig.lib`, built by
  `src\external\libjbig\build.bat`, public header in `src\external\libjbig\include`),
  which is linked into the executable.
- libjbig (JBIG-KIT 1.6) is listed in `src/app/about_licenses.txt`, such that the
  app satisfies requirements from `src\external\libjbig\src\COPYING`.

**Tests**

- `T23.1` — the `libjbig` row has `open`/`first`/`close`, no
  `load`/`next`/`seek`/`raster`/`text`, kind image; `.jbg`, `.jbig` and `.JBG` map
  to `FMT_JBIG`, `.jbgx` to `FMT_UNKNOWN`, and probing `jbg_mono.jbg` gives format
  jbig, kind image, identified by the BIH header rule.
- `T23.2` — `open` reports the picture size from the BIH, one frame, `loops` 1 and
  `can_seek` true: `jbg_mono.jbg` 24x18, `jbg_wide.jbg` 13x9, `jbg_gray.jbg` 16x12,
  `jbg_gray8.jbg` 8x8, `jbg_layers.jbg` 32x24, `jbg_stripes.jbg` 20x16,
  `jbg_plain.jbg` 12x10.
- `T23.3` — every pixel of `jbg_mono.jbg` (24x18) is the black/white value its bit
  plane carries, alpha 255 and no alpha state; the frame is index 0 held
  `FRAME_DELAY_FOREVER`.
- `T23.4` — `jbg_wide.jbg`, whose plane rows are padded to a whole byte (13 pixels),
  decodes 13x9 pixel by pixel.
- `T23.5` — `jbg_gray.jbg` (4 planes) and `jbg_gray8.jbg` (8 planes) stack their
  planes, most significant bit first, into the gray level each pixel encodes.
- `T23.6` — `jbg_layers.jbg`, written over two resolution layers, ends at the full
  32x24 size with the expected pixels.
- `T23.7` — `jbg_stripes.jbg` (2 layer-0 lines per stripe) and `jbg_plain.jbg`
  (no ordering bits, no prediction) decode whole, pixel by pixel.
- `T23.8` — `jbg_cut.jbg`, missing its last 40 bytes, fails to open with a libjbig
  message and leaves no context behind.
- `T23.9` — `not_jbig.jbg` is identified only by its extension and then fails to
  decode, leaving no context.
- `T23.10` — `jbg_as_txt.txt` is identified as jbig by its header despite the
  extension and decodes to 24x18.
- `T23.11` — a cancel predicate stops `open` before the first read and partway
  through the stream, and stops `first` before it delivers pixels: no context, no
  pixels, no live image bytes.
- `T23.12` — non-streaming: the picture's buffer is handed to the caller and held by
  the context until `close`; exactly one live pixel buffer exists between the last
  `first` call and `close`, and none after the caller's image is finished.
- `T23.13` — `jbg_mono.jbg` on screen is kind image, not animated, reports a natural
  size of 24x18 and shows no Play/Pause control.

**Commit.**
