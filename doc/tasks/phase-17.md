## Phase 17 — Windows cursors: `.cur` and `.ani`

**Goal:** a `.cur` file shows like an icon and an `.ani` file plays like a GIF: the
viewer opens animated cursors, steps and seeks their steps, and the view-order list
includes both extensions.

Format notes: `doc/references/wikipedia.ICO_(file_format).txt`,
`doc/references/wikipedia.ANI_(file_format).txt`. A CUR file is an ICO directory with
type 2 and the hotspot in `wPlanes`/`wBitCount`. An ANI file is a RIFF container
(`ACON`) holding an `anih` header, optional `rate`/`seq`/`INFO`/`DISP` chunks, and a
`fram` LIST of `icon` chunks — each chunk a complete CUR-format resource.

1. `src/app/mediatype.c`: add `FMT_CUR` and `FMT_ANI` to `MediaFormat`,
   `g_format_names[]` and `g_format_kinds[]` (both `KIND_IMAGE`); add `cur`/`ani` to
   `g_ext_table[]`.
2. `src/app/mediatype.c` header rules: `00 00 02 00` with a non-zero entry count →
   `FMT_CUR` (conclusive; the count keeps a raw TGA header out); `RIFF` + `ACON` at
   offset 8 → `FMT_ANI`. The "cursor header is not supported" branch is gone.
3. `src/app/dec_ico.c`: accept directory types 1 and 2. For type 2 the entry's
   `wPlanes`/`wBitCount` hold the hotspot and are not read — the depth comes from the
   entry's `BITMAPINFOHEADER`. Everything else (PNG entry, DIB entry, AND mask,
   forever delay) is unchanged.
4. `src/app/dec_ico.c` / `dec_ico.h`: pull the record walk and the record decode out
   of the handler into shared helpers:
   `ico_directory_parse(const unsigned char* blob, size_t len, IcoEntry** out, int* out_count)`
   and `ico_decode_record(const IcoEntry* e, const unsigned char* blob, size_t len, Image* out)`,
   both taking an in-memory directory/record. `dec_ico_open` keeps its file-based
   entry reading and uses them.
5. `src/app/dec_ani.c` (new): walk the RIFF chunks. `open` reads `anih`
   (`cbSizeof == 36`, `cFrames` in 1..65536, `cSteps` in 1..65536, `fl & AF_ICON`),
   then collects the `fram` LIST's `icon` chunks (offset and length of each chunk's
   content). Optional chunks (`INFO`, `DISP`, anything unknown) are skipped;
   `rate` supplies `cSteps` jiffies and `seq` supplies `cSteps` frame indices.
   `frames` = steps, `loops` = 0 (forever), `can_seek` = the handle's,
   `width`/`height` = the largest directory entry across all frames.
6. `src/app/dec_ani.c` step model: step `i` shows frame `seq[i]` when a `seq` chunk
   exists, otherwise `i`. Its delay is `rate[i]` when a `rate` chunk exists, else
   `jifRate`, rounded to whole ms: `(jiffies * 1000 + 30) / 60`. A decoded frame is
   kept in a heap array of `cFrames` images so a repeated step is not re-read from
   the file; the frames' own directory sizes decide each delivered frame's size.
7. `src/app/loader.c`: `FMT_CUR` joins the icon handler's format list; add an
   `"ani reader"` handler (`open`, `first`, `next`, `seek`, `close`).
8. `src/app/config_keys.c`: `VIEW_ORDER_DEFAULT` gains `*.cur;*.ani`.
9. Fixtures: `src/app/tests/fixtures_ico.c` gains `fixture_write_cur(name, frames,
   count, hotspot_x, hotspot_y)` (same entry writers, type 2, hotspot written into
   `wPlanes`/`wBitCount`); new `src/app/tests/fixtures_ani.c` with
   `fixture_write_ani(name, const AniSpec* spec)` that assembles `RIFF/ACON` +
   `anih` + optional `rate`/`seq` + `fram` LIST of CUR blobs from `fixture_write_ico`
   bodies. Registered in `fixtures.c` before the first assertion.
10. Docs: `doc/decoders.md` (CUR accepted by the icon handler, the shared helpers,
    a new `dec_ani.c` section), `doc/mediatype.md` (two header rows, two extension
    entries), `doc/anim.md` (steps vs. frames, forever loops), `doc/vieworder.md`
    (default pattern), `doc/media-fixtures.md`, `doc/selftest.md`, `doc/index.md`.
11. Failure paths: `anih` with `cbSizeof != 36`, `cFrames == 0`, `fl` without
    `AF_ICON`, no `fram` list, a frame chunk that is not `icon`, a `seq` index at or
    above `cFrames`, a `rate` table whose length is not `cSteps` — all report the
    offending value from `open` and leave no context. A frame blob that is not a
    valid CUR directory, or one the file cannot supply in full, fails at
    `first`/`next`/`seek` through the shared record decode. Cancellation is checked
    before every chunk read and every 4096-byte block.

**Tests** — `src/app/tests/test_phase17_cur_ani.c`, table `phase17_cursor_tests[]`
registered in `tests/test_core.c`.

- `T17.1` — `cursor_arrow.cur` probes as `KIND_IMAGE`/`FMT_CUR`, conclusive, from the
  header; a `.cur` named `cursor.ico` still probes as CUR.
- `T17.2` — `ani_spin.ani` probes as `FMT_ANI`; a `.txt` name holding an `ACON`
  header still probes as ANI.
- `T17.3` — `test_mediatype_supported_extension_count()` counts `cur` and `ani`; the
  default view-order pattern matches both (`vo` fixture folder containing one of each).
- `T17.4` — a CUR directory reports `frames` = entry count, `loops` = 1, every frame
  held `FRAME_DELAY_FOREVER`, `next` past the last is `LOAD_END`, and the entries'
  own sizes are kept (16, 8, 24 px in `cursor_arrow.cur`).
- `T17.5` — the hotspot bytes in `wPlanes`/`wBitCount` are not read as planes or
  depth: a 32 bpp entry with hotspot (12,12) decodes at the header's depth, alpha
  from its AND mask, every pixel matching `fixture_ico_pixel(seed, x, y, 32, true, …)`.
- `T17.6` — a CUR entry that is a PNG decodes as a frame, like an icon entry.
- `T17.7` — a CUR with a zero entry count fails to open: `ctx == NULL`, the error
  names the directory.
- `T17.8` — `ani_spin.ani` reports 3 steps, `loops` 0, `can_seek`, and
  `width`/`height` from the largest image in any frame.
- `T17.9` — with no `rate` chunk every step is held `jifRate` jiffies: `jifRate` 6 →
  100 ms on each delivered frame.
- `T17.10` — `ani_seq.ani` (`cFrames` 2, `cSteps` 4, `seq` 0,1,1,0) delivers frames
  0,1,1,0: the pixels of steps 1 and 2 are identical, and the decode of frame 1
  happens once (pixel-buffer count and file-read count unchanged on the repeat).
- `T17.11` — a `rate` chunk overrides `jifRate` per step: 6,12,6,18 → 100,200,100,300 ms.
- `T17.12` — `seek` by step index lands on the mapped frame; an index outside the
  step range is `LOAD_ERROR` naming the step count, and the context still works after.
- `T17.13` — `ani_spin.ani` on screen: Play/Pause and the seek bar are shown, the seek
  range spans 0..2, `anim_tick(anim, 100)` + `test_anim_wait_quiet` advances to step 1,
  and the captured pixels of step 1 differ from step 0.
- `T17.14` — with `loop-animations` false the run stops after one pass of the steps
  and the last frame stays; with it true, past the last step it wraps to step 0.
- `T17.15` — `cursor_arrow.cur` on screen has no play state: no Play/Pause, no frame
  sub-menu, frame stepping walks the entries; each entry is zoomed at its own
  resolution (100% of its own pixels), as with icons.
- `T17.16` — an ANI whose `anih` has `cbSizeof` 40, `cFrames` 0, or `fl` without
  `AF_ICON` fails at `open` with `ctx == NULL` and an error naming the field.
- `T17.17` — an ANI with no `fram` list, and one whose frame chunk fourcc is not
  `icon`, fail at `open`.
- `T17.18` — a `seq` index of 2 with `cFrames` 2, and a `rate` table of length 2 with
  `cSteps` 3, fail at `open`.
- `T17.19` — a frame blob cut inside its DIB fails at `first` with the truncation
  message from the record decoder.
- `T17.20` — cancellation returns `LOAD_CANCELLED` from ANI `open`, `first`, `next`
  and `seek`, with no error text and no context after a cancelled `open`.
- `T17.21` — with `stream-animations` true an ANI holds 2 pixel buffers while
  streaming; with it false every step is cached (`test_image_live_buffers()` grows by
  the step count) and the handler is closed once all frames are decoded.
- `T17.22` — a `.cur` followed by an `.ani` in the view-order list navigates with
  prev/next, zoom and pan carried between the two items.
- `T17.23` — no fixed limits: an ANI with 65536 steps reports step tables sized from
  `cSteps` (heap-allocated `rate`/`seq` arrays); a truncated head reports the
  truncation from the probe.

**Commit.**
