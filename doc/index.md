# Documentation index

One document per subsystem. Each describes what the code actually does; when code
and doc disagree, the doc is wrong.

| Document | Covers | Source files |
|---|---|---|
| `doc/harness.md` | CLI self-test harness: commands, exit codes, test tables, `expect()`/`expect_region_is`, frame capture, input injection, media clock, heap discipline, per-thread last error, the `test_*` naming rule for suite-only functions. Module map of the whole app. | `build.bat`, `test.bat`, `src/app/main.c`, `src/app/cli.c`, `src/app/definc.h`, `src/app/tests/test_core.c`, `src/app/tests/test_phase{0,1,2,2_bar,3,4,4_5,5,6,6_render,7,7_input,7_icons,7_bindings,8_play,8_gif,8_apng,9_svg,10,11}.c`, `src/app/input.c`, `src/app/clock.c`, `src/app/stubs.c` |
| `doc/rendering.md` | Window shell and the render pipeline: DPI awareness, exact client-size forcing, fullscreen toggle, the composite DIB and its commit, render counters, control-bar layout and visibility rules, keyboard/mouse dispatch, the right-click menu. | `src/app/window.c`, `src/app/render.c`, `src/app/ui_bar.c`, `src/app/input.c`, `src/app/ui_menu.c` |
| `doc/icons.md` | Command glyphs: the `CMD_ICON_*` resource ids and their sizes, the application icon (`IDI_APP`) used for the exe and the window class, coverage masks, the alpha blend, the contrast-ink rule, glyph placement in the bar and in the menu. | `src/app/icons.c`, `src/app/icons.h`, `src/app/icon_ids.h`, `src/app/res.rc`, `src/app/window.c`, `src/app/ui_bar.c`, `src/app/ui_menu.c` |
| `doc/config.md` | The single key table (defaults, kinds, ranges), `.ini` syntax and warnings, the trigger-list bindings, locking rules, derived rules in `normalize()`, remembered window geometry, serialisation. | `src/app/config.c`, `src/app/config_bindings.c` |
| `doc/mediatype.md` | Format sniffing before decoding: header signatures vs. extension precedence, the plain-text heuristic, truncation reporting, the `MediaProbe`. | `src/app/mediatype.c` |
| `doc/loader.md` | Handler registry and decode interface: one struct per handler, the `open`/`load`/`first`/`next`/`seek`/`raster`/`text`/`close` lifecycle, status codes, the cancel predicate, frame-0 ownership, the thumbnail sink, capability from entry-point pointers, how to add a format. | `src/app/loader.h`, `src/app/loader.c` |
| `doc/loaderthread.md` | The request queue and the loader thread: request states, the stage FIFO and its ownership, the 10 ms overlay timer inside the cancel predicate, the explicit waits, what is locked and what is an interlocked flag. | `src/app/loaderthread.c`, `src/app/loaderthread.h` |
| `doc/vieworder.md` | The media view-order list and its cursor: seeding, lazy growth, the frozen snapshot, stepping, wrapping, the prev/next neighbour rules, and the Explorer enumeration that fills it. | `src/app/vieworder.c`, `src/app/vieworder.h`, `src/app/vieworder_explorer.c`, `src/app/vieworder_explorer.h` |
| `doc/decoders.md` | Decoding to heap BGRA: the `ByteSource` a decoder reads through (one handle per file, head-prefix replay, seekable vs. one-pass handles), the `Image` struct and ownership, the stb handler (header-first `open`, streamed decode, cancellation at each refill), libpng transforms (16-bit rounding, tRNS, interlace) and APNG frame walking (`acTL`/`fcTL` rectangles, disposal, blending, rewind-and-replay seeking), libjpeg's header-first streamed decode and row widening, the GIF handler's header-only frame index, LZW decoding, disposal, transparency and interlacing, the nanosvg handler's parse-once/raster-per-paint path, the text handler's encoding detection and UTF-8 conversion, embedded EXIF/PSD previews handed to the sink, `longjmp` error capture. | `src/app/image.c`, `src/app/stream.c`, `src/app/dec_stb.c`, `src/app/dec_png.c`, `src/app/dec_jpeg.c`, `src/app/dec_gif.c`, `src/app/dec_gif.h`, `src/app/dec_svg.c`, `src/app/dec_svg.h`, `src/app/dec_txt.c`, `src/app/dec_txt.h` |
| `doc/transform.md` | The zoom/pan model as exact rationals: Fit/Fill/100%/Auto-fit, the `zn/zd` zoom and its rails, pan clamping, anchored wheel zoom, the pan step, a step-free zoom factor, the displayed rect. | `src/app/transform.c`, `src/app/transform.h` |
| `doc/touchpad.md` | Two-finger precision-touchpad pan/zoom: the raw-input hook opens while the pointer is inside the window and closes when it leaves, packet→frame reassembly, HID contact parsing, pad-unit→screen-pixel scaling, sub-pixel pan accumulation, pinch zoom about the fingers' midpoint, wheel suppression during a gesture, gestures follow the mouse pointer, one repaint per packet burst. | `src/app/touchpad.c`, `src/app/touchpad.h`, `src/app/touchpad_motion.c`, `src/app/touchpad_motion.h` |
| `doc/scale.md` | The resampling kernels and their integer weights, the config→kernel dispatch, the composite and its cached destination cells, the media background. | `src/app/scale.c`, `src/app/scale.h` |
| `doc/media.md` | The media item on screen: queueing a request, harvesting stages, preview versus media, the "Loading..." overlay, error messages for every failure mode, frame/loop/animation state, centred/clipped composite, the vector (svg) raster-per-paint path, wrapped error text plus the "Open Externally" button. | `src/app/media.c`, `src/app/media_paint.c` |
| `doc/textview.md` | The text pane: the Scintilla child window, the `TextDoc` it holds, `apply_style()` as the single place the pane's appearance is set, layout and visibility, the focus rule, the self-test observables. | `src/app/textview.c`, `src/app/textview.h`, `src/app/media.c`, `src/app/window.c`, `build.bat` |
| `doc/anim.md` | Animation playback: streamed versus full frame residency, the loader-thread pump, who owns the decoder context and the display buffer, the clock, loop counting, frame stepping and seeking. | `src/app/anim.c`, `src/app/clock.c` |
| `doc/media-fixtures.md` | Self-test media: seed-derived pixel formulae, every fixture file (shape, writer, which test uses it), the lossy-JPEG tolerance, `fixture_decode_rgba()`. | `src/app/tests/fixtures.c`, `src/app/tests/fixtures_gif.c`, `src/app/tests/fixtures_apng.c` |
| `doc/selftest.md` | The test-ID catalogue: what every test proves, grouped by phase. | `src/app/tests/*.c` |
| `doc/leak-detection.md` | Debug-build heap tracking: call-site attribution macros, `dbg_*` allocators, CRT setup, how to read a leak dump, how to add an attributed helper. | `src/app/definc.h`, `src/app/util.h`, `src/app/util.c`, `src/app/main.c`, `build.bat` |
| `doc/perf-tracing.md` | The `perf_trace` macro: enabling it with `--perf-log`, the line format, the log next to the exe, thread safety. | `src/app/util.h`, `src/app/util.c`, `src/app/main.c` |
| `doc/tools.md` | Text-file conventions (UTF-8, no BOM, LF, one trailing newline), the pre-commit normalization hook, the double-encoding repair script. | `tools/git-normalize/git-normalize.py`, `tools/git-normalize/repair-encoding.py`, `.gitattributes` |

Reading order for a newcomer: `harness.md` (how everything is wired and tested) →
`rendering.md` → `icons.md` → `config.md` → `mediatype.md` → `loader.md` → `loaderthread.md` →
`vieworder.md` → `decoders.md` → `transform.md` → `touchpad.md` → `scale.md` → `media.md` → `textview.md` → `anim.md` → `media-fixtures.md` →
`leak-detection.md` → `perf-tracing.md`.

Tool notes live with the tools, not here:
`src/tools/explorer-items/doc/notes-enumerate-explorer.txt` (POC for capturing
Explorer sibling order) and `src/tools/explorer-items/doc/notes-find-explorer-parent.txt`.
`src/tools/loader-api-mock/doc/design.md` is the design note behind the decode
interface: entry points, ownership, cancellation and the UI-thread/loader-thread
split, exercised by a standalone mock consumer (`src/tools/loader-api-mock`).
