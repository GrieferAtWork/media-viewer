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
