# Self-test harness (Phase 0)

Everything here is the skeleton that later phases plug into. Nothing in it is
viewer-specific yet: it creates a window, renders a placeholder, injects input,
and asserts on pixels.

## Running it

```
build.bat                      release build  -> out\image-viewer.exe
build.bat --debug              debug build    -> out\image-viewer-d.exe  (/MTd, _DEBUG)
test.bat                       build + run the whole suite
test.bat --debug               same, but against the debug binary (heap checks on)
out\image-viewer.exe -selftest --list
out\image-viewer.exe -selftest --only T0.3
out\image-viewer.exe -selftest --phase 0
```

Exit code: `0` = all pass, `1` = at least one failure, `2` = bad usage or no
test matched the filter, `3` = an unhandled exception was caught by the
top-level `__try`, `4` = the CRT heap was found corrupt at the end of the run,
`5` = memory leaks were still present when the run ended (both debug build
only).

The self-test never calls `ShowWindow`, so running the suite never pops a window
on the desktop. `ui_invalidate()` still composites and blits, so captures and
control clicks behave exactly as they will in normal mode.

## Files

| File | Role |
|---|---|
| `src/app/main.c` | arg parsing; the master `__try/__except` around the suite |
| `src/app/definc.h` | CRT debug config + the `LEAK_DBG_*` allocation-attribution macros (first include in every file) |
| `src/app/tests/test_core.c` | registry, `expect()`, timers, failure dumps, report |
| `src/app/tests/test_phase0.c` | the Phase 0 tests |
| `src/app/tests/fixtures.c` | seed-derived media writers + decoder |
| `src/app/settings.c` | every tunable (colours, geometry, fonts) in one place |
| `src/app/util.c` | dynamic buffers, heap-allocated strings, CRT debug setup |
| `src/app/window.c` | window, DPI, client-size forcing, fullscreen toggle |
| `src/app/render.c` | off-screen BGRA buffer, composite, `frame_capture` |
| `src/app/ui_bar.c` | the control bar (real GDI `BUTTON`s) |
| `src/app/input.c` | command table + injected key/click dispatch |
| `src/app/clock.c` | the manual media clock object |
| `src/app/stubs.c` | side-effect stubs (open-externally, explorer, audio) |

Artifacts go to `build\selftest\` (fixtures in `build\selftest\media\`, failure
dumps as `fail-<ID>.png`).

Every module that owns memory for the lifetime of the process has an explicit
`*_shutdown()` (`render_shutdown`, `ui_bar_shutdown`, `input_shutdown`,
`clock_shutdown`, `stubs_shutdown`, `test_shutdown`, `util_shutdown`), which the
self-test calls before it exits.

## How a test is registered

```c
void register_phase0_tests(void)
{
    test_register("T0.1", "harness negative probe", t0_1_negative_probe);
    ...
}
```

`test_register()` appends to a heap-grown table in `test_core.c`, so there is no
fixed test count. Later phases call their own `register_phaseN_tests()`; nothing
is ever removed, so old tests stay as regression protection.

Each test runs under its own `__try/__except`, so one crashing test cannot take
the process down or hide the other results.

## Assertions

```c
expect(cond, "printf-style detail", args...);
expect_region_is(frame, x0, y0, x1, y1, r, g, b, a, "what it is");
```

The test id is implicit: the harness knows which test is running. On failure it
prints `FAIL <ID> <detail>`, dumps the whole captured frame to
`build\selftest\fail-<ID>.png` with the offending region outlined in red, and
records the failure. `expect_region_is` also fails when the region is outside
the frame, so a test cannot silently assert on nothing.

`test_probe_begin()` / `test_probe_end()` temporarily allow failures. This is
what makes `T0.1` possible: the probe deliberately asserts something false, the
probe must report it as a failure, and the real test still passes. It proves the
harness can actually detect a broken assertion.

## Frame capture

`render.c` keeps one off-screen top-down 32-bit DIB section sized to the client
area. `render_composite()` fills the display background, then the control-bar
band, then the status text. `render_paint()` does a single `BitBlt` to the
window - no flicker.

`frame_capture()` returns that composited buffer as RGBA. It captures the buffer,
not the on-screen window, because in self-test mode the window is never shown and
an unshown window's client area is never painted. The buffer is exactly what
`ui_invalidate()` blits, so the test sees what the user would. GDI child controls
(buttons) are asserted through their `HWND`s, not through pixels.

## Input injection

Control-bar buttons are created with a numeric `hMenu` id from
`ui_control_alloc_id("fullscreen")`. `WM_COMMAND` delivers that id in `LOWORD(wp)`
(the `HWND` is *not* the id), so `input_handle_command()` looks the id up in the
control registry and executes the command.

```c
ui_click_button("fullscreen");   /* SendMessageW(BM_CLICK) through the real handler */
ui_send_key(VK_F11);             /* posts WM_KEYDOWN/WM_KEYUP to the window */
ui_mouse_click(x, y);            /* press + release, no movement */
ui_mouse_drag(x0, y0, x1, y1);   /* press, move, release */
input_command_exec_count(CMD_FULLSCREEN);
```

A click and a drag are distinguished by whether the pointer moved between press
and release (`input_click_count()` / `input_drag_count()`).

## Settings seam

`settings.c` is the single source of tunables; `settings()` hands out the current
values and every setter validates them (a bar height too small for the buttons is
clamped, bad colours are ignored). `ui_bar.c` and `render.c` read from it, so a
setter followed by `ui_invalidate()` changes what the next capture shows - which
is how `T0.3` proves the seam is real rather than decorative.

## Media clock

`clock_create()` / `clock_advance(ms)` / `clock_pause()` / `clock_resume()` /
`clock_delete()` model the animation clock; `clock_live_count()` reports how many
exist. No test sleeps: `T0.8` creates clocks, advances them, deletes them and
asserts the recorded state.

## Heap discipline and debugging

`util.c` provides `Buf` (self-growing) plus `heap_strdup`, `heap_dup_n`,
`heap_format`, `heap_read_file`, ... so there are no fixed-size string buffers
anywhere.

In the debug build `debug_runtime_setup()`:

- `_set_error_mode(_OUT_TO_STDERR)` - a CRT error prints to stderr instead of
  raising a dialog;
- `_CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_CHECK_ALWAYS_DF)` - every
  allocation/free validates the heap immediately, so corruption is caught at the
  instruction that caused it rather than at exit.

`debug_heap_check()` runs `_CrtCheckMemory()` at the end of the suite *inside*
the master `__try`, so corruption is reported as exit code 4 instead of surfacing
as a heap-corruption abort after `main()` returns.

Memory-leak detection is active in the debug build: `debug_dump_leaks()` calls
`_CrtDumpMemoryLeaks()` after `shutdown_all()` and reports any block still
allocated, each with the file and line of the call site that allocated it. A
leak exits with code 5. The `LEAK_DBG_*`/`dbg_*` macros in `definc.h` and the
`*_dbg` variants in `util.h` are what make that attribution point at the caller
instead of at `util.c`; see `doc/leak-detection.md`.

In the release build the debug helpers collapse to no-op macros, so the suite is
identical and fast.

Both builds emit `.pdb` files (`out\image-viewer.pdb`, `out\image-viewer-d.pdb`,
and one per object under `build\app*\`).
