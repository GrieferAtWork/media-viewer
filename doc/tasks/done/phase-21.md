## Phase 21 — PCX files (`.pcx`, `.pcc`, `.dcx`)

**Goal:** A PCX file is recognised and shown as an image instead of producing a
"no decoder" message; a multi-page PCX is shown as a sequence of frames.

**Extra requirements**

- The extensions `.pcx`, `.pcc` and `.dcx` are accepted.
- Multi-page files are accepted whatever the extension says.
- Multi-page files behave like `.ico` files: every page is a frame, with no frame
  times, so playback never advances on its own.
- Format details: `doc/references/wikipedia.PCX.txt`.

**Tests**

- `T21.1` — the `pcx reader` row has `open`/`first`/`next`/`seek`/`close`, no
  `load`/`raster`/`text`, kind image; `.pcx`, `.pcc` and `.dcx` map to `FMT_PCX`,
  and probing `pcx_256.pcx` gives format pcx, kind image, identified by the header.
- `T21.2` — `open` reports the size of the largest page, one frame per page,
  `loops` 1 and `can_seek` true: `pcx_256.pcx` 40x30/1, `pcx_mono.pcx` 22x6/1,
  `pcx_rgb.pcx` 24x18/1, `pcx_runs.pcx` 200x4/1, `pcx_two.pcx` 10x10/2,
  `pcx_pages.dcx` 20x16/3.
- `T21.3` — every pixel of `pcx_256.pcx` equals the palette entry its index selects
  (40x30, no alpha); the header's declared origin (3,2) does not shift the pixels.
- `T21.4` — `pcx_ega.pcx` (4 bits) and `pcx_mono.pcx` (1 bit) decode against the 16
  triples in their own headers, at the sizes those headers declare.
- `T21.5` — `pcx_rgb.pcx` (three planes) and `pcx_rgba.pcx` (four planes) decode
  channel by channel; the four-plane page reports alpha, the three-plane page none.
- `T21.6` — four 1-bit planes of `pcx_rgi.pcx` stack into one index into the header
  palette.
- `T21.7` — `pcx_pages.dcx` yields its pages in index order, each with
  `delay_ms = FRAME_DELAY_FOREVER`; `next` past the last page is `LOAD_END` and
  leaves the frame info untouched; `seek(3)` and `seek(-1)` are `LOAD_ERROR`, never
  `LOAD_END`.
- `T21.8` — seeking to pages 0, 1 and 2 of `pcx_pages.dcx` produces 20x16, 12x12 and
  8x8 images, page 2 with its own RGB pixels.
- `T21.9` — `pcx_two.pcx` reports 2 frames under a plain `.pcx` name and both pages
  decode; a DCX whose index points past the end of the file fails to open, with the
  offset named and no context left behind.
- `T21.10` — `pcx_runs.pcx`, whose 200-byte rows are encoded as 63/63/63/11 pairs,
  decodes whole rows.
- `T21.11` — `pcx_planes.pcx` (5 planes), `pcx_no_rle.pcx` (compression 0) and
  `pcx_stride.pcx` (stride below the row width) fail to open with a message naming
  the field that is wrong.
- `T21.12` — `pcx_cut.pcx` opens with its declared geometry, `first` returns
  `LOAD_ERROR` naming the scanline bytes it is missing, and produces no pixels.
- `T21.13` — cancellation returns `LOAD_CANCELLED` from `open` before the file is
  read, from `open` partway through reading it, from `first` (checked per scanline)
  and from `next`; a cancelled decode leaves no pixels and no context.
- `T21.14` — non-streaming: after `first(last_call=false)` exactly the caller's
  pixel buffer is live, `close` leaves that count unchanged, and `image_fini`
  returns it.
- `T21.15` — the PCX header beats the extension (`pcx_as_txt.txt` is pcx, from the
  header); `not_pcx.pcx` is identified only by its extension and the decoder rejects
  it.
- `T21.16` — in the window `pcx_256.pcx` displays as an image, is not animated, has
  a 40x30 natural size and shows no Play/Pause control.
- `T21.17` — `pcx_pages.dcx` is animated with 3 frames, is not playing, holds its
  frame forever, shows a seek bar spanning 0..2, steps 1, 2, 0, 1 on Next frame
  without starting playback, and lands back on page 0 after Previous frame.

**Commit.**
