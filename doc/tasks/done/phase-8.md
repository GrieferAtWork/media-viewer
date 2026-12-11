## Phase 8 — Animation: APNG + GIF, frame boundaries, streaming

**Goal:** animations play frame-by-frame, start before the whole file is parsed, and are testable frame-exactly.

1. `anim.c`: frame list or streaming cursor; per-frame delay; loop-or-pause semantics; frames are taken by the UI thread only when the one on screen has run out of its hold.
2. Streaming mode: keep only `first` + `current` + `next`; on loop, copy `first`→`current` and re-seek. Always fall back to full-load if `SetFilePointer` isn't supported for the file HANDLE (e.g. named pipe).
3. APNG via the patched libpng; GIF via custom loader based on reference impl from KOS.
4. Seek bar maps 0..duration to frame index.

**Tests**
- `T8.1 frame_count` — generated APNG with N frames ⇒ exactly N frames enumerated.
- `T8.2 frame_boundary_frames` — `anim_tick(anim, delay)` at a frame boundary yields the expected frame index; rendered pixel matches that frame's known colour.
- `T8.3 pause_stops_the_frames` — clicking pause stops the frame advance (`anim_playing()==false`) and the capture stops changing.
- `T8.4 loop_vs_no_loop` — with `loop_anim=false`, advancing past the last frame leaves the last frame displayed; pressing play restarts at frame 0.
- `T8.5 streaming_residency` — in streaming mode, resident frame count ≤ 3 after 100 advances; in full mode it equals N.
- `T8.6 first_frame_early` — the first frame is renderable before the whole file is parsed (wait on "first-frame-ready" event).
- `T8.7 seek_bar` — setting the seek trackbar to a position selects exactly the expected frame index.
- `T8.8 gif_transparency` — transparent GIF pixels show the configured media background (checkerboard) underneath.
- `T8.9 non_seekable_fallback` — a file HANDLE that cannot be seeked auto-switches to full-load mode (assert mode flag).
- `T8.10 autoplay_config` — `autoplay=false` starts paused with frame 0 rendered.
- `T8.11 apng_vs_png` — PNG containing an `acTL` chunk ⇒ animated PNG; otherwise static PNG.
- `T8.11 animated_gif_vs_still_gif` — GIF multiple frames ⇒ animated GIF; otherwise static GIF.
- `T8.12 play_pause_only_for_animation` — button absent for a still image and a `.txt`, present for APNG. Same goes for `seek`.
- `T8.13 streaming_disabled_if_not_seekable` — If seeking the file isn't possible, the file is always fully loaded.

**Commit.**
