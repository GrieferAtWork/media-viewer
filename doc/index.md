# Documentation index

One document per subsystem. Each describes what the code actually does; when code
and doc disagree, the doc is wrong.

| Document | Covers | Source files |
|---|---|---|
| `doc/harness.md` | CLI self-test harness: commands, exit codes, test registration, `expect()`/`expect_region_is`, frame capture, input injection, media clock, heap discipline, per-thread last error. Module map of the whole app. | `build.bat`, `test.bat`, `src/app/main.c`, `src/app/definc.h`, `src/app/tests/test_core.c`, `src/app/tests/test_phase{0,1,2,2_bar,3,4}.c`, `src/app/input.c`, `src/app/clock.c`, `src/app/stubs.c` |
| `doc/rendering.md` | Window shell and the two-buffer render pipeline: DPI awareness, exact client-size forcing, fullscreen toggle, stage/visible DIBs and atomic commit, render counters, control-bar layout and visibility rules. | `src/app/window.c`, `src/app/render.c`, `src/app/ui_bar.c` |
| `doc/config.md` | The single key table (defaults, kinds, ranges), `.ini` syntax and warnings, locking rules, derived rules in `normalize()`, remembered window geometry, serialisation/checksum. | `src/app/config.c` |
| `doc/mediatype.md` | Format sniffing before decoding: header signatures vs. extension precedence, the plain-text heuristic, truncation reporting, the `MediaProbe`, config-category filtering. | `src/app/mediatype.c` |
| `doc/loader.md` | Handler registry: one struct per decoder, routing, capability flags (animation, thumbnail, rasterize-at-zoom, full-res, preloadable), `loader_registry_consistent()`, how to add a format. | `src/app/loader.c` |
| `doc/decoders.md` | Still-image decoding to heap RGBA: the `Image` struct and ownership, the stb handler trio, libpng transforms (16-bit rounding, tRNS, interlace), `longjmp` error capture. | `src/app/image.c`, `src/app/dec_stb.c`, `src/app/dec_png.c` |
| `doc/media.md` | The current media item: synchronous load path, error messages for every failure mode, centred/clipped composite, wrapped error text plus the "Open Externally" button. | `src/app/media.c` |
| `doc/media-fixtures.md` | Self-test media: seed-derived pixel formulae, every fixture file (shape, writer, which test uses it), the lossy-JPEG tolerance, `fixture_decode_rgba()`. | `src/app/tests/fixtures.c` |
| `doc/leak-detection.md` | Debug-build heap tracking: call-site attribution macros, `dbg_*` allocators, CRT setup, how to read a leak dump, how to add an attributed helper. | `src/app/definc.h`, `src/app/util.h`, `src/app/util.c`, `src/app/main.c`, `build.bat` |

Reading order for a newcomer: `harness.md` (how everything is wired and tested) →
`rendering.md` → `config.md` → `mediatype.md` → `loader.md` → `decoders.md` →
`media.md` → `media-fixtures.md` → `leak-detection.md`.

Tool notes live with the tools, not here:
`src/tools/explorer-items/doc/notes-enumerate-explorer.txt` (POC for capturing
Explorer sibling order) and `src/tools/explorer-items/doc/notes-find-explorer-parent.txt`.
`src/tools/loader-api-mock/doc/design.md` describes the loader interface as the
mock implements it (entry points, ownership, cancellation, threading).
