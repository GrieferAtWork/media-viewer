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
