# PLAN.md — Implementation plan for `media-viewer.exe`

**Author:** the implementer (me). **Reader:** the implementer (me).
This is the order I will actually build things in, driven by what each phase makes *testable*.
Every phase ends with a set of fully autonomous tests compiled into `out/media-viewer_(r|d).exe` and run by `test.bat [--release]`.
A phase is "done" only when `build.bat` succeeds **and** `test.bat` reports zero failures for every test ever added (old tests stay in the suite forever = regression protection). Then commit.

---

## 0. Non-negotiable ground rules (established in Phase 0, enforced forever)

1. **One binary, two modes.** `media-viewer.exe` = normal viewer; `media-viewer.exe --selftest` = runs the whole suite in-process and exits with `0`/`1`. `test.bat` never launches the GUI interactively.
2. **Test IDs never disappear.** `T3.1`, `T3.2`, … Each test is one function registered in a single table. New phases append; nothing is deleted (obsolete behaviour is rewritten, not removed).
3. **No sleeps, no polling, no wall-clock expectations.** Every async operation exposes an explicit wait:
   `media_wait_loaded(idx, timeout_ms)`, `vo_wait_resolved(idx, timeout_ms)`, `watch_wait_reload(timeout_ms)`, `loader_wait_idle(timeout_ms)`.
   Timeouts are generous (2000 ms) but only as a safety net — the wait is on an event, not on a timer.
4. **Deterministic environment for tests:** fixed window geometry (800×600 client), fixed test config file, fixed font, fixtures written to `build/selftest/media/` before the first assertion. DPI-dependent assertions are computed from `GetDpiForWindow(hwnd)` at runtime, never hard-coded.
5. **Assertions are pixel/state based, not "looks plausible":**
   - `frame_capture(Frame*)` — BitBlt the *real* window client area into an RGBA buffer.
   - `frame_px(f,x,y)`, `frame_region_is(f,x0,y0,x1,y1,rgba)`, `frame_region_matches(f, golden_bytes)`.
   - `expect(cond, "T4.3", printf-style detail)`; on failure dump `build/selftest/fail-T4.3.png` and the actual-vs-expected pixels.
6. **Input is injected, not emulated by hand.** The control bar is real GDI controls with stable IDs, so tests call `ui_click_button("prev")` (→ `BM_CLICK`), `ui_send_key(VK_LEFT)`, `ui_mouse_move(x,y)`, `ui_mouse_wheel(x,y,+120)`, `ui_mouse_drag(...)`. These go through exactly the same handlers real input uses.
7. **External side effects are stubbed in selftest mode** so tests stay deterministic and side-effect-free:
   - `open_externally(path)` → records the path in `test_last_open`.
   - `show_in_explorer(folder)` → records the folder in `test_last_explorer`.
   - `audio_sink` → a null sink that still runs the decode/resample path (so audio *data* is verified).
   - view-order source → can be fed from a committed CIDA fixture instead of a live Explorer window.
8. **Frame timing is the UI thread's job.** The message loop waits until the frame on screen has run out of its hold and takes the next one; tests advance playback with `anim_tick(anim, ms)` / `video_tick(video, ms)`. Nothing renders on a timer.
9. **File-size discipline:** every `.c` under ~1000 lines; split when exceeded.

---

## 1. Source layout I will end up with

```
src/app/
  main.c              arg parsing, mode selection, phase wiring
  config.c/.h         .ini model + defaults + dirty-only writing
  util.c/.h           heap-allocated string wrappers, error reporting, dynamic buffers
  window.c/.h         window creation, DPI awareness, resize, fullscreen
  render.c/.h         off-screen buffer, blit, background, checkerboard
  transform.c/.h      zoom/pan model (Fit/Fill/100%), anchor math
  scale.c/.h          nearest + linear upscale, nearest + area-average downsample
  mediatype.c/.h      extension + magic-header detection
  loader.c/.h         extensible loader registry + loader thread
  dec_stb.c/.h        bmp/jpg/tga/psd/ppm/pgm via stb
  dec_png.c/.h        png/apng via libpng (incl. thumbnail + streaming)
  dec_svg.c/.h        nanosvg rasterizer
  anim.c/.h           animation state machine, frame streaming
  media.c/.h          MediaItem/MediaUnit, current media, thumbnails, errors
  vieworder.c/.h      explorer view-order (STA thread), filtering, lazy load
  split.c/.h          split-screen layout, separator, pairing
  textview.c/.h       text decoding, wrap, line numbers, GDI textbox
  ui_bar.c/.h         control bar (GDI controls)
  ui_menu.c/.h        right-click menu
  ui_rename.c/.h      rename popup
  ui_settings.c/.h    settings dialog
  input.c/.h          keyboard/mouse dispatch, configurable bindings
  watch.c/.h          directory change notification for current file
  ...
tests/
  test_core.c/.h      registry, assertions, frame capture, fixture factory, report
  test_*.c
  ...
```

`build.bat` compiles `src/app/*.c` + `src/app/tests/*.c` into `build/app_X/`, links `out/media-viewer-X.exe` with `/DEBUG` (`.pdb`), and copies the FFmpeg DLLs next to it.
Incremental: recompile a `.c` only if its timestamp is newer than its `.obj`.

`test.bat`:
```bat
@echo off
call build.bat || exit /b 1
out\media-viewer-d.exe --selftest
if errorlevel 1 (echo TESTS FAILED & exit /b 1)
echo ALL TESTS PASSED
```
Extras: `--selftest --list`, `--selftest --only T4.3`, `--selftest --phase 4`.

---

## Phase 0 — Harness skeleton (nothing viewer-specific yet)

**Goal:** a binary that opens a window, can be inspected pixel-by-pixel by itself, and reports pass/fail reliably.

1. Write `build.bat` (incremental compile, link, DLL copy, `.pdb`).
2. `tests/test_core.c`: test table, `expect()`, per-test timer budget check (>1000 ms ⇒ test fails as "too slow"), summary report, exit code.
3. `frame_capture` + golden-region comparison + failure PNG dump.
4. `Fixture factory` (`tests/fixtures.c`): generate known-content media with `stb_image_write` (BMP/PNG/JPG) and hand-written PPM/PGM/TGA/PSD-plain/EXIF-thumbnail-JPEG/APNG writers; every fixture is *derived from a seed*, so expected pixels are known analytically.
5. Programmatic input injection (`ui_click_button`, `ui_send_key`, `ui_mouse_*`) and the frame-tick API (`anim_tick`, `video_tick`).
6. Stub layer for external actions (open-externally / show-in-explorer / null audio sink).

**Tests**
- `T0.1 harness_negative_probe` — deliberately assert a false pixel value inside a "probe" that must FAIL. Suite passes only if the probe is detected as failing. (This proves the harness can actually detect failures — the most important test in the whole plan.)
- `T0.2 window_creates` — window exists, client size == 800×600, capture is non-zero and not all-black.
- `T0.3 fixture_roundtrip` — write a seeded 8×8 PNG, read the file back, verify magic bytes and pixel count.
- `T0.4 determinism` — two consecutive `frame_capture()` calls return byte-identical buffers.
- `T0.5 budget` — a trivial test completes in well under 1 s and the budget check does not trip.

**Definition of done:** `test.bat` prints `ALL TESTS PASSED (5)`. Commit.

---

## Phase 1 — Config subsystem (`.ini`)

**Goal:** the settings model that everything else reads, including the defaults listed in AGENTS.md.

1. `util.c`: heap-allocated string wrappers (`get_module_path()`, `wide_to_heap_utf8()`), dynamic buffer type.
2. `config.c`: defaults struct; parser (`key=value`, `#`/`;` comments, case-insensitive keys); typed setters; validators/clamps; "dirty flag"; write-on-change only.
3. Colour parsing: `#RRGGBB`, `RRGGBB`, and the alias `display-background`.
4. Keyboard binding map parsed from ini with the defaults from AGENTS.md.

**Tests**
- `T1.1 defaults` — every documented key exists with the documented default value (enumerate all of them explicitly).
- `T1.2 typed_parse` — one fixture ini sets every key to a non-default value; all are read back correctly.
- `T1.3 invalid_values` — garbage value ⇒ default, with a recorded warning (assert warning list length, no crash).
- `T1.4 unknown_keys_ignored` — unknown key does not change anything.
- `T1.5 write_only_when_dirty` — load, no change ⇒ file byte-identical and `config_write_count()==0`; change one value ⇒ exactly one write.
- `T1.6 roundtrip_idempotent` — write then reload ⇒ identical config object.
- `T1.7 clamps` — separator 1.7 → 1.0, −3 → 0.0; zoom step 0 → 0.01; negative sizes rejected.
- `T1.8 colour_aliases` — alias resolves to display background; malformed colour falls back.
- `T1.9 bindings_remap` — config binds `J` to prev; internal dispatch resolves `J`→prev and arrow keys still resolve.
- `T1.10 window_position_roundtrip` — remembered geometry survives reload; `remember_position=false` drops it.

**Commit.**

---

## Phase 2 — Window shell + flicker-free rendering pipeline

**Goal:** a real DPI-aware GDI window whose client area I can assert on.

1. `window.c`: create window, DPI awareness (`SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)`), responsive client sizing, fullscreen mode.
2. `render.c`: off-screen DIB the size of the client area; draw background into it; single `BitBlt` to window. `ui_invalidate()` is the only redraw entry point.
3. Display-background colour taken from config; verify with pixel probes.

**Tests**
- `T2.1 client_size` — after `window_set_size(640,480)`, capture is 640×480 px.
- `T2.2 background_colour` — every pixel in the "no media" area equals the configured display background.
- `T2.3 no_flicker` — full redraw then capture equals capture before redraw for an unchanged scene (proves the buffer is composited atomically, and there is no intermediate visible state).
- `T2.4 fullscreen_hides_bar` — toggling fullscreen (programmatically) removes the bar region; the bar rows become display background.
- `T2.5 dpi_scaling` — bar/control heights scale by `GetDpiForWindow/96`; a control window's `GetWindowRect` height is the DPI-scaled value.
- `T2.6 resize_reactivity` — resize triggers exactly one render pass and the new capture contains the bar in the new geometry.
- `T2.7 degenerate_sizes` — resize to minimal window size and 3000×3000 without crash or allocation failure (dynamic buffers, no fixed limits).

**Commit.**

---

## Phase 3 — Format detection + extensible loader registry

**Goal:** decide "what is this file" from extension and header, and route it to a handler.

1. `mediatype.c`: table of (extension set, magic byte rule) → `MediaKind` {IMAGE, TEXT, VIDEO, UNKNOWN}. Header sniffing implemented as a pure function over the first 64 bytes.
2. `loader.c`: `loader_find(kind)` → handler struct (open, load_frame, close, capabilities: supports_animation?, has_thumbnail?, etc.). Adding a format = adding one struct.
3. Explicit precedence rule: **header wins over extension** (extension only used when header is inconclusive).
4. Loaders and media-types are not runtime-extensible, but hard-coded.

**Tests** (pure header unit tests, no file I/O — fast and total)
- `T3.1 magic_table` — one case per supported format: `BM`, `PNG 89 50 4E 47 0D 0A 1A 0A`, JPEG `FF D8 FF`, GIF `GIF87a`/`GIF89a`, PPM `P3,P6`, PGM `P2,P5`, (PBM `P1,P4` unsupported for now), TGA signature, PSD `8BPS`, MP4 `....ftyp`, MKV `0x1A45DFA4`, AVI `RIFF...AVI`, FLV `FLV`, SVG `<svg` / `<?xml`, plain text heuristic.
- `T3.2 header_beats_extension` — file named `.txt` whose bytes are a PNG ⇒ IMAGE.
- `T3.3 unknown` — random bytes ⇒ UNKNOWN with an error string usable by the error view.
- `T3.4 truncated_headers` — 3-byte file, 0-byte file, 1-byte file each return a specific error, never crash.
- `T3.5 disabled_categories` — video disabled by config ⇒ video kinds map to "unsupported" (but the *initial* file is never filtered — tested later).

**Commit.**

---

## Phase 4 — Still-image decoding (stb + libpng) and the error view

**Goal:** decode every still format, always into a full-resolution RGBA buffer on the heap, and report failures textually.

1. `image.h`: `Image { w, h, channels, rgba*, source_error }`; all allocations heap-based, no caps.
2. `dec_stb.c`: bmp, jpg, tga, psd, ppm, pgm. Capture stb's error message (`stbi_failure_reason()`) into `source_error`.
3. `dec_png.c`: libpng; RGBA expansion; grayscale→RGB; 16-bit→8-bit.
4. `media.c`: render error text in place of media (monospace, config font) + an "Open Externally" button control.

**Tests**
- `T4.1 bmp_golden` … `T4.6 ppm/pgm_golden` — one test per format, fixtures generated by the factory with seeded gradients/regions; assert exact pixels at 20 probe points, plus `w`/`h`.
- `T4.7 grayscale_upscale` — 1-channel fixture becomes R=G=B.
- `T4.8 alpha_preserved` — PNG with alpha keeps A channel values.
- `T4.9 16bit_png` — downsampled to 8-bit with rounding, not truncation.
- `T4.10 psd_simple` — PSD file loading test
- `T4.11 corrupt_file` — truncated PNG ⇒ error view containing a non-empty technical message; assert a specific substring from the library.
- `T4.12 1x1_and_extreme` — 1×1 image and an 8000×2000 image both decode (no hard-coded limits).
- `T4.13 open_externally_button` — clicking the button in selftest records the file path in `test_last_open`.

**Commit.**

---

## Phase 5 — Asynchronous loading, thumbnails, "Loading…" overlay, cancellation

**Goal:** main thread never blocks; a loader thread does the work and can be aborted mid-flight.

1. Loader thread + request queue; `media_load_request(item)` returns immediately.
2. Thumbnail stage: JPEG EXIF thumbnail, PSD thumbnail plane, video poster (Phase 13). If present, thumbnail is promoted to "displayable media" instantly, full image replaces it when ready.
3. Overlay: only if the full decode takes longer than 10 ms of *decode* time (passive timer started when request is issued; no polling).
4. Cancellation: a navigation request kills the primary in-flight decode (cooperative flag checked in chunk loops); the new item is loaded instead.
5. If no thumbnail exists, the previous media stays on screen.
6. Extensible to allow media preloading in phase 16

**Tests**
- `T5.1 thumbnail_first` — a fixture with an embedded thumbnail: immediately after request, the visible pixels match the *thumbnail* (smaller geometry), and later match the full image.
- `T5.2 loading_overlay` — decode of a deliberately large fixture (4000×4000 PNG) → overlay text is present in the capture at the moment the loader is still working (wait on loader state, not sleep).
- `T5.3 no_overlay_for_fast` — small fixture finishes before any overlay is drawn.
- `T5.4 previous_stays` — start loading an unknown-format file; assert capture still equals the previously displayed media.
- `T5.5 cancel_on_navigate` — request a huge file, then immediately `ui_send_key(VK_RIGHT)`; assert the loader reports `cancelled` for the first and `loaded` for the second, and the second is what is on screen.
- `T5.6 zoom_survives_promotion` — pan/zoom applied while the thumbnail is showing is preserved exactly when the full image replaces it.
- `T5.7 main_thread_never_blocks` — the UI thread's render function is callable while a load is in progress (assert it returns within a bounded number of internal steps, not by timing).
- `T5.8 loader_is_reentrant` — 50 rapid navigation requests in a row end with exactly one loaded item and no leaked buffers (assert live allocation counter returns to baseline).

**Commit.**

---

## Phase 6 — Zoom, pan and sampling math

**Goal:** the transform model and the four resampling modes, before they are wired to the mouse.

1. `transform.c`: zoom modes Fit/Fill/100%; anchor point; pan offset; clamping; "allow pan beyond edges".
2. `scale.c`: nearest + linear (upscale), nearest + area-average (downscale). Pure functions: `scale_nearest(src,dst)`, `scale_linear(...)`, `scale_area(...)`.

**Tests**
- `T6.1 fit_vs_fill` — 100×50 media in 200×200 window: Fit ⇒ 2×, Fill ⇒ 4×. Exact.
- `T6.2 zoom_100` — displayed size equals native size.
- `T6.3 plus_minus_step` — with `zoom_step=0.15`, two presses of `+` produce exactly 1.15² relative zoom; step change via config is honoured.
- `T6.4 wheel_anchor` — zoom around the cursor point `(x,y)`: the media pixel under `(x,y)` is still under `(x,y)` after the zoom (computed analytically and verified by pixel probes).
- `T6.5 resize_fit` — changing window size while Fit/Fill recomputes zoom so fit/fill still holds.
- `T6.6 resize_100pct` — changing window size at 100% keeps the on-screen centre of the media identical.
- `T6.7 pan_clamp_off` — with clamping on, pan cannot push the image fully out of view; with clamping off, beyond-edge pixels are display background.
- `T6.8 upscale_nearest` / `T6.9 upscale_linear` / `T6.10 downsample_area` — tiny seeded fixtures with hand-computed expected outputs (exact integer/float comparisons).
- `T6.11 scaling_mode_configs` — image/animation/video-upscale / -downscale each select the right kernel (dispatch assertion).
- `T6.12 checkerboard_invariant` — checkerboard tile boundaries are at the same screen positions at zoom 1.0 and zoom 4.0; the checkerboard is only drawn inside the media rect, outside it is display background.
- `T6.13 fit_bars_visible` — even with pan-beyond-edges disabled, Fit zoom still shows display-background bars.

**Commit.**

---

## Phase 7 — Control bar, keyboard, mouse, right-click menu

**Goal:** the actual GDI UI, fully driveable by the harness.

1. `ui_bar.c`: real `BUTTON`/`Trackbar` controls with stable IDs (`prev`, `next`, `fullscreen`, `playpause`, `seek`, `zoomfit`, `zoomin`, `zoomout`, `volume`; some always invisible until Phase 8 / 13 resp.); visibility rules per config; hidden in fullscreen.
2. `input.c`: keyboard dispatch through the configurable binding map; mouse wheel/drag/double-click/single-click.
3. `ui_menu.c`: right-click menu whose items mirror the keyboard commands + "Open in default program".

**Tests**
- `T7.1 prev_next_state` — with a seeded view-order (internal `vo_seed()` API), buttons are enabled/disabled per neighbour availability and per loop config; disabled buttons are no-ops even when clicked.
- `T7.2 fullscreen_button` ≡ `T7.3 F11` ≡ `T7.4 double_click` — all three produce the identical state change.
- `T7.5 ESC_exits_fullscreen` — and does nothing when not fullscreen.
- `T7.6 zoom_cycle` — `O` cycles Fit→Fill→100%→Fit.
- `T7.7 WASD_pan` — each key moves the pan vector in the expected direction.
- `T7.8 bar_visibility_modes` — `never` / `animation-only` / `always` verified by pixel probes on the bar band.
- `T7.9 wheel_zoom_direction` and `T7.10 drag_pan` — injected mouse events change zoom/pan as expected.
- `T7.11 menu_items` — menu text contains the same actions as the keyboard map (compare the two lists programmatically).
- `T7.12 bindings_config_live` — reconfiguring a binding mid-run immediately changes what the key does (no restart).
- `T7.13 zoom_not_shown_for_text` — zoom controls are hidden for pure `.txt` media.

**Commit.**

---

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

---

## Phase 9 — SVG: rasterize at the current zoom, O(1) memory

**Goal:** arbitrary zoom without caching rasters.

1. `dec_svg.c`: parse once (`nsvg_parse`), rasterize per render with `nsvg_raster` at the *current* zoom; discard the raster after blitting.
2. SVG never participates in "keep original resolution in memory".

**Tests**
- `T9.1 raster_golden` — seeded SVG (filled rect + circle) rasterized at zoom 1 matches the hand-computed expected pixels.
- `T9.2 zoom_geometry` — at zoom 4 the rect boundary moves exactly 4× in screen space.
- `T9.3 memory_o1` — after 50 zoom changes, peak raster allocation is one buffer (assert `svg_raster_alloc_count` and live-buffer count == 1).
- `T9.4 viewbox_scaling` — a `viewBox`-only SVG fits the window.
- `T9.5 malformed_svg` — parsing failure ⇒ error view with nanosvg's message.

**Commit.**

---

## Phase 10 — Media view-order (Explorer integration)

**Goal:** navigate in the order Explorer shows the files, lazily, and fall back gracefully.

1. `vieworder.c`: STA thread (`CoInitializeEx(..., COINIT_APARTMENTTHREADED)`) → `IShellWindows` → find the view whose selection contains our file → `GetItemObject(SVGIO_ALLVIEW|SVGIO_FLAG_VIEWORDER)` → CIDA → heap-allocated path list. Thread exits when done.
2. **Test source injection:** `vo_seed(array_of_paths)`.
3. Filtering by enabled categories; initial file always kept; lazy population; snapshot frozen once complete.
4. Keep handles/references needed for "Show in Explorer", which (if still open) brings the original explorer window to the front and selects the current file (not testable), or spawns a new window for the containing folder, with the current file pre-selected.
5. Fallback when no Explorer context exists: treat the file as living alone (no siblings).

**Tests**
- `T10.1 filtering` — seeded list with `.exe`, `.png`, `.mp4`, `.txt`; with video disabled the `.mp4` is excluded but the initial file is always present.
- `T10.2 lazy_prev_next` — prev/next stay disabled until the neighbour is resolved (assert per-index resolved flags).
- `T10.3 frozen_snapshot` — after full load, re-enumerating does not change the order (assert snapshot hash).
- `T10.4 gone_sibling` — rename a fixture file mid-run, navigate to it ⇒ skipped, next live item shown, no crash.
- `T10.5 loop_config` — at the first/last item with loop enabled the wrap-around works; with loop disabled the button is disabled.
- `T10.6 origin_folder_recorded` — `test_last_explorer` equals the fixture folder after pressing `U`.
- `T10.7 thread_exits` — after load, the view-order thread has terminated (assert thread handle signalled).
- `T10.8 filtered_initial_file_included` — A file with an extension that is excluded by filtering, is still included in the view-order if it is currently shown.

**Commit.**

---

## Phase 11 — Text rendering + split-screen pairing

**Goal:** `.txt` as a first-class media, plus the paired split-screen unit.

1. `textview.c`: encoding detection (UTF-8, UTF-16 LE/BE, UTF-32 LE/BE, CP1252), newline normalization (LF/CR/CRLF), monospace font config, word-wrap, line numbers, current-line highlight, scroll state.
2. Use scintilla for rendering and GDI component integration.
3. `split.c`: pairing rule — media + adjacent `.txt` with the same basename in view-order become one unit; layouts LR/RL/TB/BT/disabled; separator ratio from config, draggable.

**Tests**
- `T11.1 line_endings` — LF, CR, CRLF and mixed fixtures each yield the documented line count.
- `T11.2 encodings` — each of the 6 encodings decodes the same text to identical code points.
- `T11.3 word_wrap` — a 500-char line in a 40-column area wraps to the expected line count; wrapped continuation is not counted as a new logical line for line numbers.
- `T11.4 scrollbar` — appears only when content exceeds height; `ui_set_scrollbar(pos)` changes the first visible line index (state + pixel probe on the line-number gutter).
- `T11.5 line_numbers` — gutter shows 1..N; scrolling shifts numbers correctly.
- `T11.6 current_line_highlight` — arrow-up/down moves the current line; the highlighted row's colour changes exactly at that row.
- `T11.7 cursor_navigation` — key navigation produces the expected cursor line/col.
- `T11.8 layouts` — all 5 layout configs place media and text in the expected halves (pixel probes at corners).
- `T11.9 separator_drag` — dragging the separator to x moves the boundary to the computed ratio; config value updates.
- `T11.10 pairing_rule` — pair only when adjacent in view-order and basenames match; non-adjacent `.txt` is not paired; disabled split ⇒ no pairing.
- `T11.11 split_delayed_until_neighbors_known` — split activates exactly when both neighbours are resolved (assert state transitions, no premature split).
- `T11.12 mixed_encoding_invalid` — invalid UTF-8 byte sequence ⇒ documented fallback (CP1252), no crash.

**Commit.**

---

## Phase 12 — Change monitoring of the current file

**Goal:** auto-reload when the displayed file changes.

1. `watch.c`: `ReadDirectoryChangesW` on the current file's directory with a filter for exactly that filename; reload event; explicit `watch_wait_reload(timeout)` used by tests.
2. Re-arm on rename; stop watch when media changes to another directory.

**Tests**
- `T12.1 reload_on_write` — rewrite the fixture with a known new colour, wait for the reload event, assert new pixels.
- `T12.2 only_one_watch` — internal watch list length is exactly 1, and the watched directory is the current media's directory.
- `T12.3 navigation_rearms` — after navigating, the watch target follows the new file.
- `T12.4 monitoring_off` — config disables it ⇒ writing the file produces no reload event (assert no event within the wait timeout path, via a "watch active" flag).
- `T12.5 delete_detected` — deleting the watched file moves to the next item rather than crashing.
- `T12.6 reload_preserves_zoom` — pan/zoom survive an automatic reload.

**Commit.**

---

## Phase 13 — Video via FFmpeg (lazy DLLs, streaming, audio)

**Goal:** mp4/mov/mkv/avi/flv, streamed, with audio.

1. `LoadLibrary` the necessary DLLs on first video open only; resolve functions with `GetProcAddress`; keep a capability struct.
2. Streaming decode: `avformat_open_input` on the file, decode one packet at a time into a bounded ring buffer; convert with `swscale`; never hold the whole file.
3. Audio: `swresample` to 16-bit PCM into a bounded buffer; feed the `audio_sink` interface (real WaveOut in normal mode, null sink in selftest).
4. Duration/seek in `AVStream.time_base` (unlike animations, which operate on frame numbers); loop semantics per config; seek bar + volume control wired to trackbars in UI.
5. `build.bat` copies `ffmpeg.exe` into `out` and selftests call it to generate fixtures

**Tests**
- `T13.1 lazy_dll` — no av* module handle before the first video; handle present after.
- `T13.2 frame_pixels` — frame 0 and frame k match the known colours baked into the fixture by the factory.
- `T13.3 seek_accuracy` — seeking to t advances to the expected frame index (frame ticks, no wall-clock).
- `T13.4 audio_samples` — PCM buffer contains the expected sample pattern (a generated sine/step); volume factor scales the samples exactly.
- `T13.5 loop_video` — with loop on, advancing past the end returns to frame 0; with loop off it pauses at the last frame.
- `T13.6 streaming_bound` — after decoding the whole fixture, packets held in flight ≤ a fixed small constant.
- `T13.7 unsupported_codec` — a fixture with an un-decodable stream produces an error view containing FFmpeg's error text.
- `T13.8 video_without_audio` — no volume control, no audio path taken.
- `T13.9 pause_stops_playback` — pausing stops the frame advance; a still image never plays.
- `T13.10 volume_only_with_audio` — present for a video fixture with an audio stream, absent for video without one, absent for images.

**Commit.**

---

## Phase 14 — Rename dialog (F2) and Show-in-Explorer (U)

1. GDI dialog: filename text field + Confirm/Cancel; write back to disk; update view-order entry and watch target.
2. `U` re-opens/brings-to-front the originating Explorer view (stubbed in selftest).
3. In split-view, rename renames both files (keeping their original extensions). The UI shows the filename of the A-file, and the OK button remains grayed out if the user tries to change the extension (extension can be changed for an unpaired media file though)

**Tests**
- `T14.1 dialog_prefills` — field contains the current name.
- `T14.2 confirm_renames` — file on disk renamed; view-order index updated; watch re-armed to the new name.
- `T14.3 cancel_no_effect` — file unchanged.
- `T14.4 collision` — renaming to an existing name reports an error and leaves the file alone.
- `T14.5 extension_change` — renaming a file that is actually text from `.png`→`.txt` re-detects the kind (now text) and renders text.
- `T14.6 show_in_explorer_stub` — records the origin folder; safe when no origin exists.

**Commit.**

---

## Phase 15 — Settings dialog

1. GDI dialog exposing every config key (colour pickers, checkboxes, dropdowns, numeric fields with up/down buttons, etc.).
2. Apply on change: config object updated, dirty flag set, immediate re-render.

**Tests**
- `T15.1 complete_coverage` — the dialog's control list equals the config key list (compare programmatically; guarantees nothing is missing).
- `T15.2 live_apply` — changing the display background in the dialog changes the captured pixels immediately, without restart.
- `T15.3 persistence` — the change is written to the `.ini` and read back identically on a second run.
- `T15.4 invalid_input_reverts` — typing garbage keeps the previous value and records a warning.
- `T15.5 window_position_saved` — moving/resizing the window writes geometry only when `remember_position=true`.

**Commit.**

---

## Phase 16 — Preloading prev/next

1. After the current item is loaded, kick a background load for prev/next.
2. Preload errors are silent until navigation.
3. During navigation, the previous item is moved to the preload-cache.

**Tests**
- `T16.1 next_preloaded_by_default` — the next image is resident before navigation; navigating to it takes zero decode steps.
- `T16.2 prev_not_preloaded_by_default` — prev slot empty unless configured.
- `T16.3 preload_errors_deferred` — a corrupted preload target shows no error until navigated to.
- `T16.4 categories_excluded` — video/txt/SVG never occupy a preload slot.
- `T16.5 memory_capped` — resident preloads ≤ 2; memory returns to baseline after navigating past them.
- `T16.6 svg_not_prerasterized` — SVGs are preloaded, but not prerasterized.

**Commit.**

---

## Cross-phase invariants I must maintain (checked as tests, not as good intentions)

| Invariant | Enforcing test |
|---|---|
| Loader is pluggable | `T3.6` |
| No hard-coded limits | `T2.7`, `T4.12` |
| Main thread never blocks | `T5.7` |
| DLLs loaded lazily | `T4.14`, `T13.1` |
| Config write-on-change only | `T1.5` |
| Zoom/pan continuity across thumbnail→full→reload | `T5.6`, `T12.6`, `T13.10` |
| Harness detects real failures | `T0.1` |

---

## Build/test rules I will follow while implementing

- Run `build.bat` + `test.bat` after **every** step, not just at phase end.
- A failing test blocks moving on; never mark a phase done with a known failure.
- When a later phase changes behaviour asserted by an earlier test, fix the code, not the test — unless the plan legitimately changed, in which case record it in `doc/selftest.md`.
- Keep the suite fast: if a test exceeds 1 s, reduce fixture size or move the assertion to a pure-function unit test.
- Commit per phase: `feat(phase-N): …` / `fix: …`.
