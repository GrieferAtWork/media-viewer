# Documentation index

One document per subsystem. Each describes what the code does; when code and doc
disagree, the doc is wrong.

| Document | Covers | Source |
|---|---|---|
| `object.md` | `init`/`create`/`fini`/`destroy` naming, private `_` fields and data-design annotations (`[1..1]`, `[0..1]`, `[owned]`, `[const]`, `[lock(...)]`), never-NULL self, lifetime, `DBG_memset` end-of-life fill | every `src/app` module |
| `harness.md` | CLI self-test harness: commands, report output, test tables, `expect()`/`expect_region_is`, `app_assert()`, `countof()`, frame capture, input injection, media clock, heap discipline, per-thread last error, `test_*` naming. Module map of the app. | `build.bat`, `test.bat`, `main.c`, `cli.c`, `definc.h`, `tests/test_core.c`, `tests/test_phase*.c`, `input.c`, `clock.c`, `stubs.c` |
| `exit-codes.md` | Exit codes `0`–`6`: meaning, which run produces them, which check wins | `main.c`, `cli.c`, `tests/test_core.c`, `util.c`, `test.bat` |
| `rendering.md` | Window shell and render pipeline: DPI awareness, client-size forcing, fullscreen, composite DIB and commit, render counters, control-bar layout/visibility, keyboard/mouse dispatch, right-click menu, the About window, clipboard reference, Recycle Bin | `window.c`, `render.c`, `ui_bar.c`, `input.c`, `ui_menu.c`, `ui_about.c`, `reference.c`, `trash.c` |
| `icons.md` | `CMD_ICON_*` ids and sizes, app icon (`IDI_APP`), coverage masks, alpha blend, contrast-ink rule, glyph placement in bar and menu | `icons.c`, `icons.h`, `icon_ids.h`, `res.rc`, `window.c`, `ui_bar.c`, `ui_menu.c` |
| `config.md` | Key table (defaults, kinds, ranges), `.ini` syntax and warnings, trigger-list bindings, locking, `normalize()` rules, remembered window geometry, serialisation | `config.c`, `config_bindings.c` |
| `mediatype.md` | Format sniffing before decoding: header vs. extension precedence, text heuristic, truncation reporting, `MediaProbe` | `mediatype.c` |
| `loader.md` | Handler registry and decode interface: one struct per handler, `open`/`load`/`first`/`next`/`seek`/`raster`/`text`/`close` lifecycle, status codes, cancel predicate, frame-0 ownership, thumbnail sink, capability from entry-point pointers, adding a format | `loader.c`, `loader.h` |
| `loaderthread.md` | `LoaderThread`: idle worker-thread pool, stage FIFO and ownership, 10 ms overlay timer in the cancel predicate, explicit waits, locking | `loaderthread.c`, `loaderthread.h` |
| `vieworder.md` | View-order list and cursor: seeding, lazy growth, frozen snapshot, stepping, wrapping, prev/next neighbour rules, Explorer enumeration | `vieworder.c`, `vieworder.h`, `vieworder_explorer.c`, `vieworder_explorer.h` |
| `decoders.md` | Decoding to heap BGRA: `ByteSource` (handle per file, head-prefix replay, seekable vs. one-pass), `Image` ownership, stb, libpng (16-bit rounding, tRNS, interlace) and APNG frames (`acTL`/`fcTL`, disposal, blending, seek by replay), libjpeg streamed decode, GIF (frame index, LZW, disposal, transparency), icons (directory walk, BMP/PNG entries, AND masks, forever delay), nanosvg (parse once, raster per paint), text (encoding detection, UTF-8), EXIF/PSD previews, `longjmp` error capture | `image.c`, `stream.c`, `dec_stb.c`, `dec_png.c`, `dec_jpeg.c`, `dec_gif.c`, `dec_ico.c`, `dec_svg.c`, `dec_txt.c` |
| `transform.md` | Zoom/pan as exact rationals: Fit/Fill/100%/Auto-fit, `zn`/`zd` zoom and rails, pan clamping, anchored wheel zoom, pan step, step-free zoom factor, displayed rect | `transform.c`, `transform.h` |
| `touchpad.md` | Two-finger precision-touchpad pan/zoom: raw-input hook lifetime, packet→frame reassembly, HID contact parsing, pad-unit→pixel scaling, sub-pixel accumulation, pinch zoom about the midpoint, wheel suppression, one repaint per burst | `touchpad.c`, `touchpad_motion.c` |
| `scale.md` | Resampling kernels and integer weights, config→kernel dispatch, composite and cached destination cells, media background | `scale.c`, `scale.h` |
| `media.md` | One `Media` item: decode on its loader thread, harvest stages, preview vs. media, "Loading..." overlay, error messages, frame/loop/animation state, centred/clipped composite, svg raster-per-paint, wrapped error text with "Open Externally"/"Retry" | `media.c`, `media_paint.c`, `media_overlay.c` |
| `split.md` | Split-screen unit: media + adjacent same-stem `.txt` become one unit, the two sides, pane backdrops, layouts and pane rects, draggable separator, pane-local zoom/pan, stepping over a unit as one move, reloading the unit | `split.c`, `split.h`, `render.c`, `input.c` |
| `watch.md` | Change watch: one watch per directory, per-file registrations and callbacks, manager hashing, notification filter and action mapping, overlapped read, race-free stop, window reaction | `watch.c`, `watch.h`, `window.c`, `media.c` |
| `textview.md` | Text pane: caller-supplied storage (`textview_init`/`textview_fini`), `TextDoc`, `apply_style()` as the single styling point, layout and visibility, focus rule, input hand-back, own window procedure, forwarded system messages, Scintilla class registration lock, self-test observables | `textview.c`, `textview.h`, `media.c`, `window.c`, `build.bat` |
| `anim.md` | Animation playback: opaque refcounted `Anim` per animated item, streamed vs. full frame residency, loader-thread pump, clock, loop counting, frame stepping and seeking | `anim.c`, `clock.c` |
| `media-fixtures.md` | Self-test media: seed-derived pixel formulae, fixture files (shape, writer, which test uses them), lossy-JPEG tolerance, `fixture_decode_rgba()` | `tests/fixtures.c`, `tests/fixtures_gif.c`, `tests/fixtures_apng.c`, `tests/fixtures_ico.c` |
| `selftest.md` | Test-ID catalogue: what each test proves, grouped by phase | `tests/*.c` |
| `leak-detection.md` | Debug heap tracking: call-site attribution macros, `dbg_*` allocators, CRT setup, reading a leak dump, adding an attributed helper | `definc.h`, `util.h`, `util.c`, `main.c`, `build.bat` |
| `perf-tracing.md` | `perf_trace`: `--perf-log`, line format, log location, thread safety | `util.h`, `util.c`, `main.c` |
| `tools.md` | Text-file conventions (UTF-8, no BOM, LF, trailing newline), pre-commit normalization hook, double-encoding repair script | `tools/git-normalize/*`, `.gitattributes` |

Newcomer order: `object.md` → `harness.md` → `rendering.md` → `icons.md` →
`config.md` → `mediatype.md` → `loader.md` → `loaderthread.md` → `vieworder.md` →
`decoders.md` → `transform.md` → `touchpad.md` → `scale.md` → `media.md` →
`textview.md` → `split.md` → `watch.md` → `anim.md` → `media-fixtures.md` →
`leak-detection.md` → `perf-tracing.md`.

Tool notes live with the tools:
`src/tools/ffmpeg-poc/doc/ffmpeg-poc.md` (FFmpeg playback POC, generated
function-pointer headers under `src/external/FFmpeg/include-dyn`),
`src/tools/loader-api-mock/doc/design.md` (decode interface design: entry points,
ownership, cancellation, UI-thread/loader-thread split).
