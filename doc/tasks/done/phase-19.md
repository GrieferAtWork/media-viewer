## Phase 19 — WebP through libwebp (still and animated)

**Goal:** `.webp` files — still and animated — are decoded by a dedicated libwebp
handler instead of FFmpeg, with frame-by-frame playback, delays, canvas compositing
and frame addressing by index, like the PNG/APNG handler.

Routing, before and after:

| format | handler | kind |
|---|---|---|
| webp (still + animated) | `libwebp` | `KIND_IMAGE` |
| mp4/mov/m4v/3gp, mkv/webm, avi, flv, asf/wmv, mpeg, mpegts, ogv | `ffmpeg` | `KIND_VIDEO` |

1. `src/external/libwebp/`: vendored libwebp (`source.txt`: v1.6.0 tag),
   `build.bat` compiles the decoder (`src/src/dec`), the animation demuxer
   (`src/src/demux`), the utils and the x86-64 dsp units (C fallback + SSE2/SSE4.1/
   AVX2, dispatched by `VP8GetCPUInfo`) into `src\external\libwebp\lib\libwebp.lib`,
   with the public headers flat in `src\external\libwebp\include\`. Encoding units
   (`enc`, `mux`) are not compiled. Objects land in `build\external\libwebp\`, with
   `libwebp.pdb`. Only stale translation units are recompiled.
2. `build.bat`: `WEBPLIB` set to that `.lib`; when it is missing, `build.bat` calls
   `src\external\libwebp\build.bat`. `.vs/media-viewer.vcxproj`: `<WebpLib>` added to
   `AdditionalDependencies` next to the PNG/JPEG libs.
3. `src/app/dec_webp.h` / `dec_webp.c` (new): the handler shape is the same as
   `dec_png.c` — `dec_webp_open/first/next/seek/close` on an opaque `LoaderCtx`.
   `WebpCtx` holds the adopted `ByteSource`, the app, the bitstream (`data`/`data_len`,
   owned), the `WebPAnimDecoder`, canvas `w`/`h`, `frames`, `loops`, `opaque`, the
   `streaming` flag, the walk cursor plus its timestamp and delay, and `frame0`.
4. `dec_webp_open`: `webp_read_all` reads the file whole into a `Buf` in
   `WEBP_READ_BLOCK` (4096) byte `source_read` chunks and hands the buffer to the
   context. `WebPGetFeatures` then `WebPAnimDecoderNew` (`color_mode = MODE_BGRA`,
   `use_threads = 0`) provide `width`/`height`/`frames`/`loops` from `WebPAnimInfo`;
   `can_seek` is true. A canvas or frame count of zero or less is an error.
   `opaque` is set for a still whose bitstream carries no alpha; everything else is
   `ALPHA_UNKNOWN`.
5. `webp_fetch`: one `WebPAnimDecoderGetNext` — libwebp composites the ANMF frame onto
   the canvas itself (blend "over" composites, "no-blend" writes straight, dispose 0
   leaves the frame, dispose 1 clears its rectangle) — the full canvas BGRA is copied
   into the destination `Image` via `image_reuse`. `delay_ms` is the delta of two
   consecutive decoder timestamps.
6. `dec_webp_first`: `WebPAnimDecoderReset` rewinds the walk, frame 0 is decoded into
   `c->frame0` and handed to the caller through `loader_hand_over_frame` (kept for the
   streaming loop, released at `close`). `dec_webp_next` fetches into the caller's
   `Image` in place; past the last frame it returns `LOAD_END`.
7. `dec_webp_seek`: an index at or behind the cursor rewinds the decoder, then the
   walk runs up to the index; `info->index`/`delay_ms` report the frame reached. An
   index outside `0..frames-1` fails with `frame N is outside the M frames`.
8. Failures and cancellation: `VP8StatusCode` maps to the messages `libwebp could not
   read the WebP header: the bitstream is truncated / malformed / ...`; an empty file
   reports `the WebP file is empty`, an oversized one `the WebP file is too large to
   hold in memory`. The cancel predicate is checked before the file is read, before
   every read block, before `first`, before `next` and before every frame of a `seek`
   walk, returning `LOAD_CANCELLED` with no error text.
9. Routing: `src/app/loader.c` registers `{ "libwebp", KIND_IMAGE, { FMT_WEBP, ... },
   dec_webp_open, NULL, dec_webp_first, dec_webp_next, dec_webp_seek, NULL, NULL,
   dec_webp_close }` after `libpng`; the FFmpeg row drops `FMT_WEBP`.
   `src/app/mediatype.c`: `FMT_WEBP` reports `KIND_IMAGE` in `g_format_kinds[]` (was
   `KIND_VIDEO`), so the loader thread takes the image path; the extension table
   comment lists only the containers FFmpeg demuxes. The `RIFF` + `WEBP` at offset 8
   magic already identifies WebP.
10. Fixtures: `src/app/tests/fixtures_webp.h` / `.c` (new), prepared by
    `fixtures_prepare_webp()` from `fixtures.c`. Stills are FFmpeg-encoded lossless
    WebP from a seeded RGBA raw file, so their pixels are `fixture_expected_pixel`;
    `fixture_webp_alpha_at(seed,x,y)` gives the alpha of a varied-alpha fixture,
    lifted into `[128..255]` so no fixture pixel is fully transparent. Animations are
    assembled by hand: `VP8X` canvas, one `ANIM` chunk (background colour, play count),
    one `ANMF` per frame carrying its rectangle, duration, dispose and blend flags.
    `fixtures_video.c` exposes `fixture_run_ffmpeg()` for the encoder calls and no
    longer writes a `container.webp`.
11. Existing tests that assumed FFmpeg-owned WebP are updated: `T3.1` (kind of
    `shot.webp` is `KIND_IMAGE`, `webp` dropped from the FFmpeg extension sweep),
    `T3.8` (`container.webp` replaced by `webp_still.webp`), `T13.17` (the container
    list loses `container.webp`).

**Tests** — `src/app/tests/test_phase19_webp.c`, table `phase19_webp_tests[]`
registered in `tests/test_core.c` as phase 19 (`src/app/tests/test_phase19_webp.h`).

- `T19.1` — the registry entry for `FMT_WEBP` is named `libwebp`, is `KIND_IMAGE`,
  `loader_decoder_ready`, `loader_is_animated`, has no `raster` and no `load`, and has
  a `seek`; FFmpeg's format list holds no `FMT_WEBP`; `mediatype_format_from_extension
  ("shot.webp") == FMT_WEBP`.
- `T19.2` — `webp_still.webp` (40x30), `webp_alpha.webp` (36x24) and `webp_clear.webp`
  (20x16) report their exact canvas, `frames == 1`, `loops == 1`, `can_seek`; frame 0
  is index 0 with a 0 ms delay and every pixel of the opaque still matches the fixture;
  `next` after the only frame is `LOAD_END`.
- `T19.3` — every pixel of `webp_alpha.webp` has the fixture RGB and the alpha
  `fixture_webp_alpha_at(7,x,y)`; `image_has_alpha` is true.
- `T19.4` — every pixel of `webp_clear.webp` has alpha 0 while `image_has_alpha` stays
  true.
- `T19.5` — `webp_spin.webp` (32x24, 4 frames, `loops == 0`) walks 0..3 in file order
  with delays 100/200/50/300 ms and the seeded pixels of seeds 101..104; the fourth
  `next` is `LOAD_END`; a second `first` restarts at index 0 with 100 ms and seed 101.
- `T19.6` — `webp_canvas.webp` (48x32, 3 frames, `loops == 2`): frame 1 (24x16 at
  (12,8), blend "no-blend") paints only its rectangle over frame 0 (seed 201); frame 2
  (16x16 at (4,4), blend "over") composites there and the disposed rectangle of frame 1
  reads back transparent, the rest of the canvas keeps frame 0's pixels.
- `T19.7` — `seek` to 3, 0 and 2 returns those indices with delays 300/100/50 ms and
  the matching pixels; the walk continues from the cursor (index 3, then `LOAD_END`);
  `seek(4)` and `seek(-1)` are `LOAD_ERROR` and the message contains "outside".
- `T19.8` — `webp_cut.webp` (the first 20 bytes of `webp_still.webp`) fails to open
  with a non-empty message containing "truncated", and leaves no context.
- `T19.9` — `webp_outside.webp` (20x20 canvas, a 10x10 frame at (15,15)) fails to open
  with a non-empty message and leaves no context.
- `T19.10` — cancellation returns `LOAD_CANCELLED` before the file is read, while it is
  being read (flag set after 2 blocks), and from `first`, `next` and `seek`.
- `T19.11` — streaming: after `first(last_call=false)` the walk holds exactly 2 live
  pixel buffers, every `next` refills the caller's buffer in place (same `bgra`
  pointer), and `close` leaves exactly the caller's buffer.
- `T19.12` — non-streaming: `first` hands over frame 0, holding 1 live pixel buffer;
  later frames reuse it; `close` leaves no context buffer behind. Pixel-buffer counts
  are per-test (`test_app()`), so these are plain `UNIT_TEST`s, not SOLO ones.
- `T19.13` — in the window, `webp_spin.webp` is animated, has an active `Anim` with 4
  frames and is playing; `webp_still.webp` is not animated, has no `Anim`, and the
  control bar shows neither Play/Pause nor the seek bar.

**Commit.**
