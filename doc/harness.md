# Self-test harness

CLI-driven test skeleton: window, placeholder render, input injection, pixel
assertions. No user interaction, no sleeps.

## Commands

```
build.bat                 debug   -> out\media-viewer-d.exe  (/MTd, _DEBUG) - the default
build.bat --release       release -> out\media-viewer-r.exe
test.bat                  build + run whole suite (debug binary)
test.bat --release        same, against the release binary
media-viewer.exe --selftest [--list | --only <ID> | --phase N] [--verbose]
media-viewer.exe [file] [--perf-log] [--vo-seed=<file> | --vo-seed-and-delete=<file>]
```

All builds emit `.pdb` files.

The codes a run returns are listed in `doc/exit-codes.md`.

The binaries are **GUI-subsystem** processes (`/SUBSYSTEM:WINDOWS`), so starting
them never opens a command window. Their standard handles come from whatever
started them - a command prompt, a pipe, or nothing at all when they are launched
from Explorer. `main` calls `util_attach_console()` (`src/app/util.c`) before the
harness runs, which attaches the spawning process's console when none was
inherited; without one, the report simply goes nowhere. In self-test mode `stdout`
and `stderr` are set to no buffering (`setvbuf(..., _IONBF, 0)`), so every line is
written the moment it is printed.

Arguments are split from the **wide** command line (`command_line_split(GetCommandLineW(), &argc)`,
`src/app/util.c`) into heap-allocated UTF-8 strings: the CRT's `argv` is ANSI, so a
file name with non-ASCII characters would otherwise arrive as `?`.

## Report

```
self-test suite: 350 test(s)
  FAIL  T2.3   the status text is clipped to the band
PASS T2.4     the bar is hidden in fullscreen       (3 ms)

4 assertion(s) failed, 348 test(s) passed
```

The header line and the closing summary - `ALL TESTS PASSED (N)`, or
`<M> assertion(s) failed, <N> test(s) passed` - are printed in every run. A
`PASS` line for a test needs `--verbose`; `--only <ID>` and `--phase N` set it
on their own, so a partial run always names the tests it executed. Without it,
only `FAIL` lines are printed. A filter that matches nothing prints
`no test matched the filter`.

In self-test mode a window is never `ShowWindow`'d; `ui_invalidate()` still
composites and blits, so captures and clicks behave exactly as in normal mode.

## Test-only functions

Every function in `src/app` (outside `src/app/tests`) that exists solely to drive
the suite - input injection, frame capture, counters, state getters - is named
`test_...`: `test_ui_send_key()`, `test_render_composite_count()`,
`test_media_display_rect(render_media(), &x0, &y0, &x1, &y1)`, `test_scale_nearest()`. Nothing in the application
calls them; they are dead code in a normal run. A function loses the prefix as
soon as the app itself starts calling it.

Every such function - and its declaration - sits at the very end of its `.c`/`.h`
file inside a single `#ifndef WITHOUT_TESTS` block: a build that defines
`WITHOUT_TESTS` leaves them all out. Test-only globals stay at the head of the
file, since application code writes them.

## Modules

| File | Role |
|---|---|
| `src/app/main.c` | command-line setup, master `__try/__except`, `shutdown_all()` |
| `src/app/cli.c` | argument parsing: `[file]`, `--selftest`, `--list`, `--only`, `--phase`, `--verbose`, `--perf-log`, `--vo-seed=`, `--vo-seed-and-delete=` |
| `src/app/definc.h` | CRT debug config + `LEAK_DBG_*` macros, `countof()`, `app_assert()` (first include everywhere) |
| `src/app/tests/test_core.c` | phase tables, `expect()`, failure dumps, report, the per-test `test_reset_state()`, shared scene helpers (`test_open_scene`, `test_scene`, `test_scene_logical`, `test_close_scene`, `test_press`, `test_display_rect`, `test_control_shown`, `test_ink_extent`, `test_window_title`) |
| `src/app/tests/test_frame.c` | the captured frame: `test_frame_capture()` copies the pipeline's viewport, `test_frame_px()` reads one pixel, `test_frame_free()` releases the copy |
| `src/app/tests/test_phase0.c` | Phase 0 tests |
| `src/app/tests/test_phase0_util.c` | Phase 0 (`src/app/util.c`: buffers, heap blocks, strings, paths, file I/O, error slots, DPI scaling) tests |
| `src/app/tests/test_phase1.c` | Phase 1 (config) tests |
| `src/app/tests/test_phase1_window.c` | Phase 1 (the window position and size the config remembers) tests |
| `src/app/tests/test_phase2.c` | Phase 2 (window/render pipeline) tests |
| `src/app/tests/test_phase2_bar.c` | Phase 2 (control bar, fullscreen, status-text clipping) tests |
| `src/app/tests/test_phase3.c` | Phase 3 (media-type detection, loader registry) tests |
| `src/app/tests/test_phase4.c` | Phase 4 (still-image decoding, error view) tests |
| `src/app/tests/test_phase4_5.c` | Phase 4.5 (decode interface: status codes, cancellation, frame-0 ownership, capabilities) tests |
| `src/app/tests/test_phase5.c` | Phase 5 (async loading: previews, cancellation, re-entrancy) tests |
| `src/app/tests/test_phase5_pool.c` | Phase 5 (the loader worker pool: an idle worker leaving, a parked one being reused) tests |
| `src/app/tests/test_phase5_overlay.c` | Phase 5 (the "Loading..." overlay and its shadow, the pipelines a navigation abandoned, the `Media` objects that own a decode) tests |
| `src/app/tests/test_phase6.c` | Phase 6 (zoom/pan maths, resampling kernels, media background) tests |
| `src/app/tests/test_phase6_render.c` | Phase 6 (the resampling kernels, the single-pass composite, the scene a pan reuses) tests |
| `src/app/tests/test_phase6_refine.c` | Phase 6 (the nearest-first paint, the row-by-row refinement, the destination-cell cache) tests |
| `src/app/tests/test_phase7.c` | Phase 7 (which controls the bar has, when they are enabled, how they are laid out) tests |
| `src/app/tests/test_phase7_input.c` | Phase 7 (clicks, the double-click, the band, the seek/volume bars, the play state, the pan direction `pan-invert` flips) tests |
| `src/app/tests/test_phase7_touchpad.c` | Phase 7 (the two-finger pad gestures and the sessions they run through) tests |
| `src/app/tests/test_phase7_menu.c` | Phase 7 (the right-click menu: its entries, which are greyed, what invoking one does) tests |
| `src/app/tests/test_phase7_icons.c` | Phase 7 (the embedded command glyphs: size, ink, blending) tests |
| `src/app/tests/test_phase7_bindings.c` | Phase 7 (the trigger lists: which key runs which command, remapping, conflicts) tests |
| `src/app/tests/test_phase8_play.c` | Phase 8 (animation playback: frame count, clock ticks, pause, looping, streamed residency, first-frame event, seek bar, transparency, non-seekable handles, pipe-fed stb decoding, autoplay, animated-vs-still) tests |
| `src/app/tests/test_phase8_gif.c` | Phase 8 (GIF parsing: header geometry, frame index, delays, disposal, transparency, interlacing, streaming) tests |
| `src/app/tests/test_phase8_apng.c` | Phase 8 (APNG parsing: header counts, frame order and delays, compositing, disposal, blending, interlacing, malformed fcTLs, streaming) tests |
| `src/app/tests/test_phase8_ico.c` | Phase 8 (icon files: directory geometry, entry sizes, AND-mask and PNG entries, forever delays, the missing play state) tests |
| `src/app/tests/test_phase9_svg.c` | Phase 9 (SVG: nanosvg parsing, the per-paint raster and its geometry, the single scratch buffer a vector item keeps) tests |
| `src/app/tests/test_phase10.c` | Phase 10 (the Explorer view-order and its seed files) tests |
| `src/app/tests/test_phase11.c` | Phase 11 (text media: the Scintilla pane, decoding, focus, panes living side by side) tests |
| `src/app/tests/test_phase11_split.c` | Phase 11 (the split-screen unit: pairing, layouts, the separator, the description pane) tests |
| `src/app/tests/test_phase11_backdrop.c` | Phase 11 (the panes of a unit and the media objects holding them while one side is still decoding) tests |
| `src/app/tests/test_phase12_watch.c` | Phase 12 (the change watch: a rewritten file reloading the unit, one live watch per directory, a directory keeping its watch across a navigation, a new directory getting its own, a watch ending with its last registration, monitoring off, a deleted file, zoom and pan surviving a reload, a named pipe engaging nothing) tests |
| `src/app/tests/test_phase12_reference.c` | Phase 12 (the "Copy reference" clipboard text: path, frame time, selection, caret line, split pairs) tests |
| `src/app/tests/test_phase12_trash.c` | Phase 12 ("Move to trash": the confirmation popup, files handed to the Bin, the entries navigation skips, the empty order) tests |
| `src/app/tests/test_phase12_reload.c` | Phase 12 ("Reload": the error view's "Retry" control, re-reading a failed file, the menu entry and its glyph, `f5` and `ctrl+r`, reloading a split unit) tests |
| `src/app/tests/fixtures.c` | seed-derived media writers + decoder; the text fixtures in every encoding the pane reads |
| `src/app/tests/fixtures_gif.c` | GIF fixture writers, with `src/external/gifcap`'s `jo_gif.c`/`kdtree.c` included as source |
| `src/app/tests/fixtures_apng.c` | APNG fixture writers through libpng's APNG writer |
| `src/app/tests/fixtures_svg.c` | SVG fixture writers: the shapes the raster tests read, a viewBox-only file, a truncated one |
| `src/app/tests/fixtures_ico.c` | icon fixture writers: a hand-built directory plus one BMP or PNG entry per record |
| `src/app/mediatype.c` | header sniff + extension table (see `doc/mediatype.md`) |
| `src/app/vieworder.c` | the `ViewOrder` object: its list, cursor, waits and name filter (see `doc/vieworder.md`) |
| `src/app/vieworder_explorer.c` | the Explorer enumeration that fills the view-order, and selecting a file in the originating view |
| `src/app/stream.c` | the `ByteSource` a decoder reads through: one handle per file, head-prefix replay, `source_seek`/`source_pos` (see `doc/decoders.md`) |
| `src/app/anim.c` | the opaque `Anim` object: one per animated item, its reference count, frame cursor, clock, looping and residency (see `doc/anim.md`) |
| `src/app/loader.h` | the decode interface: `LoadStatus`, entry-point typedefs, `LoaderInfo`, `FrameInfo`, `RasterRequest` (see `doc/loader.md`) |
| `src/app/loader.c` | handler registry: routing and capabilities (see `doc/loader.md`) |
| `src/app/image.c` | one decoded still image: heap BGRA + its error string (see `doc/decoders.md`) |
| `src/app/dec_stb.c` | stb decoder for bmp/tga/psd/ppm/pgm |
| `src/app/dec_png.c` | libpng decoder for still PNGs and APNG, always 8-bit BGRA (see `doc/decoders.md`) |
| `src/app/dec_jpeg.c` | libjpeg decoder, always 8-bit BGRA |
| `src/app/dec_gif.c` | GIF decoder: header-only frame index, LZW, disposal, transparency, interlacing (see `doc/decoders.md`) |
| `src/app/dec_ico.c` | icon decoder: the directory walk, BMP and PNG entries, AND masks, forever frame delays (see `doc/decoders.md`) |
| `src/app/dec_txt.c` | the text handler: encoding detection and conversion to UTF-8 (see `doc/decoders.md`) |
| `src/app/media.c` | a `Media` object: the item's load, composite and observables (see `doc/media.md`) |
| `src/app/media_overlay.c` | a `MediaOverlay` object: the loading overlay, the error view and its "Open Externally" and "Retry" buttons; declared in `src/app/media_overlay.h` (see `doc/media.md`) |
| `src/app/media_paint.c` | the composite's background: bar band, display background beside the media rect, the runs a slid viewport exposes (see `doc/media.md`) |
| `src/app/media_refine.c` | the exact linear downsample: a `MediaRefine` object - the destination-cell cache and the row-by-row pass `render.c` walks - embedded in every `Media`; declared in `src/app/media_refine.h` (see `doc/media.md`) |
| `src/app/split.c` | the split-screen unit: pairing, pane rects, the separator, pane-local coordinates, reading the unit again (see `doc/split.md`) |
| `src/app/textview.c` | the text pane: a `TextView` whose storage the owner supplies (`textview_init`/`textview_fini` fill and retire it - handle, direct-call function, document, visibility), its style, layout, focus rule, subclassed window procedure and the messages forwarded to it; the only module state is a lock and the count of live panes, which drives `Scintilla_RegisterClasses` / `Scintilla_ReleaseResources` (see `doc/textview.md`) |
| `src/app/transform.c` | the zoom/pan model: one `Transform` object per view, created and initialized by the caller, its members private to the module (see `doc/transform.md`) |
| `src/app/scale.c` | resampling kernels + media background (see `doc/scale.md`) |
| `src/app/config.c` | every tunable: defaults, .ini parsing, validation |
| `src/app/util.c` | dynamic buffers, heap strings, CRT debug setup, perf tracing |
| `src/app/window.c` | the opaque `Window` object: creation, DPI, client-size forcing, fullscreen, the components it owns |
| `src/app/render.c` | a `Render` instance: its `MediaSplit` pipeline, the composite off-screen DIB, commit, downsample refinement |
| `src/app/ui_bar.c` | control bar (real GDI `BUTTON`s), visibility rules |
| `src/app/ui_menu.c` | owner-draw right-click menu: one `UIMenu` object per menu, owned by the window that shows it (see `doc/rendering.md`) |
| `src/app/icons.c` | command glyphs: resource lookup, masks, alpha blending (see `doc/icons.md`) |
| `src/app/input.c` | command table + injected key/click dispatch |
| `src/app/reference.c` | the clipboard text a "copy reference" writes: path plus position inside the file |
| `src/app/trash.c` | "Move to trash": the unit on screen handed to the Recycle Bin, its view-order entries retired, the display stepped onward |
| `src/app/watch.c` | the `ChangeWatch` object (one directory: the handle it reads, its watch thread, its registrations) and the `ChangeWatchManager` hashing them by directory name (see `doc/watch.md`) |
| `src/app/clock.c` | media clock: a `Clock` object created by animation playback while it plays, advanced by `SetTimer` in the GUI and by `clock_advance(clock, ms)` in tests |
| `src/app/stubs.c` | side-effect stubs (open-externally, explorer, clipboard, trash move, yes/no popup, audio, restart registration) |

Artifacts: `build\selftest\` (fixtures in `build\selftest\media\`, see
`doc/media-fixtures.md`, failure dumps as `fail-<ID>.png`).

## Icon resources

`build.bat` runs `src\tools\icon-generator\icon-generator.exe`, which writes one
`.ico` per menu command plus the application icon into
`tools\icon-generator\icons` (command glyphs: one image per size — 16, 24, 32,
48, 64 and the 96 px master; white pixels, coverage in the alpha channel, plus
the 1-bit AND mask for mask-only readers. The application icon: the same ladder
extended to 128 and 256 px, drawn in colour). `src\app\res.rc` embeds them as
`ICON` resources named by the numeric ids of `src\app\icon_ids.h` — `CMD_ICON_<COMMAND>`
for the glyphs, `IDI_APP` = 1 for the application icon, the first icon group of
the exe and therefore the icon Explorer shows for it. rc compiles it into
`build\app_X\res.res`, which the link step folds into the exe. `src\app\icons.c`
reads them (see `doc/icons.md`). The generator and the icons are regenerated
only when they are stale.

Every module that owns process-lifetime memory has a `*_shutdown()`;
`shutdown_all()` calls them before exit.

## Tests

A phase has exactly one header - `src/app/tests/test_phase<N>.h` - declaring the
test tables of every source file that belongs to that phase; each of those files
includes it.

Each phase file exports its own table of tests, terminated by a NULL row:

```c
const Test phase0_tests[] = {
    UNIT_TEST("T0.1", "harness negative probe", t0_1_negative_probe),
    ...
    TEST_TABLE_END   /* end of table */
};
```

`test_core.c` lists those tables in run order, so the suite size is known at
build time; no test is ever removed (old tests stay as regression protection). A
test that crashes is not caught by the harness: the exception unwinds to the
`__try/__except` in `main.c`, which prints the code and stops the run.

Two kinds of entry. `UNIT_TEST(id, name, fn)` registers `void fn(void)`: the test
touches no window. `INTEGRATION_TEST(id, name, fn)` registers `void fn(Window *win)`:
`run_test()` creates the window with `window_create(NULL)`, hands it to the test and
destroys it when the test returns - a test never releases the window it was given.
The window brings its own pipeline, bar, menu, view order and pad session, so
nothing is shared between tests and no test can see another one's state. A test
that must control the window itself - one created with a given title, or one it
closes and rebuilds - takes no parameter, creates and releases its own window, and
is registered as a `UNIT_TEST`.

Before every test `test_reset_state()` (`test_core.c`) clears the worker pool
(`loader_pool_clear()`), resets the config to the documented defaults and pins
`default-zoom` to `100`. Everything else - pipeline, playback, text pane, view
order, geometry - starts fresh with the window the test runs on.

`test_close_scene()` frees the captured frame, resets the config, re-applies the
zoom pin, sets the status placeholder and resizes the window to the configured
logical size - the state a following test expects.

Every test function is `static`: only its own table refers to it. Helpers shared
between test files are the exceptions: the general ones sit in `test_core.c`
(`test_`) and `fixtures.c` (`fixture_`), the phase-specific ones carry that
phase's prefix (`p7_bar_always`, `p7_menu_index_of`). Nothing else from the
tests reaches the linker namespace.

## Assertions

```c
expect(cond, "printf-style detail", args...);
expect_region_is(frame, x0, y0, x1, y1, r, g, b, a, "what it is");
```

`expect` is a macro: the detail arguments are evaluated only when the predicate
fails. The running test id is implicit. On failure the harness prints `FAIL <ID> <detail>`,
dumps the captured frame to `build\selftest\fail-<ID>.png` with the offending
region outlined in red, and records the failure. `expect_region_is` also fails if
the region lies outside the frame.

**Use `expect_region_is` for every pixel/region check**: it also fails when the
region lies outside the frame. Single-pixel probes (`test_frame_px`) are fine when the
point itself is the assertion.

`test_probe_begin()` / `test_probe_end()` temporarily allow failures — used by
`T0.1` to prove a broken assertion is actually detected.

## Invariants (`app_assert`) and `countof`

`app_assert(expr)` (`src/app/definc.h`) checks a precondition the code relies on:
invariants a function assumes are asserted before the function touches them. A
constructor (`*_init`, `*_create`) asserts every argument it stores or
dereferences instead of reporting a bad argument - the caller is responsible for
passing a valid object, window and path. An object accessor asserts its instance
argument for the same reason: passing NULL is a caller bug, never a state the
function has to survive. Those constructors still fail for a
genuine reason (no memory, an OS call that refused) and then return false or NULL
with the reason in the thread's last-error slot. A failing `app_assert` calls
`_app_assert()` (`src/app/tests/test_core.c`), which prints the expression, the
source file, line and function, and the id of the test that was running:

- in self-test mode: `subsequent tests were skipped` follows and the run stops;
- in normal mode: the same text goes to a dialog and the process breaks into the
  debugger.

`app_assert` compiles away when `WITHOUT_TESTS` is defined.

`countof(A)` (`src/app/definc.h`) is the element count of a fixed array — it
replaces `sizeof(A) / sizeof(A[0])` everywhere, including the length arguments of
APIs that take a character count (`GetWindowTextW`, `GetClassNameW`).

## Frame capture

Every `Render` instance keeps an off-screen top-down 32-bit BGRA DIB — the world: the client
area plus 256 device px of slack on each side — with a client-sized viewport inside
it: the scene. `render_stage()` fills the viewport (control-bar band, media area,
status text); `render_commit()` copies it to the window with one `BitBlt`.
`ui_invalidate()` is the only redraw entry point (stage + commit + control
repaint). See `doc/rendering.md`.

`test_frame_capture()` (`src/app/tests/test_frame.c`) returns that DIB as BGRA — the exact content the `BitBlt`
delivers, since an unshown window is never painted by the system. GDI
child controls are asserted through their `HWND`s, not pixels.
`test_render_composite_count()`, `test_render_commit_count()`, `test_render_blit_count()` and
`test_render_pending()` make "exactly one render pass" an assertion.

## Input injection

Bar controls are created with `hMenu` = band slot + 1 (`UI_BAR_CONTROL_ID(SLOT_FULLSCREEN)`);
`WM_COMMAND` reports it in `LOWORD(wp)`, and `input_handle_command()` maps it back
to the slot's command with `ui_bar_command_for_id()`. A bar button dispatches on
`BN_CLICKED`, which its control sends on release; the second press of a double-click
is passed to the control as a plain press, so its release dispatches as well.
Menu entries and the error view's "Open Externally" and "Retry" buttons carry `MENU_COMMAND_BASE + command`.

```c
test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_FULLSCREEN));  /* SendMessageW(BM_CLICK) through the real handler */
test_ui_send_key(win, VK_F11);            /* posts WM_KEYDOWN/WM_KEYUP */
test_ui_send_key_combo(win, 'W', KEY_MOD_CTRL);   /* modifier keydowns, the key, the releases */
test_ui_mouse_click(win, x, y);           /* press + release */
test_ui_mouse_double_click(win, x, y);    /* press, double-click, release */
test_ui_mouse_middle_click(win, x, y);    /* WM_MBUTTONDOWN/WM_MBUTTONUP */
test_ui_mouse_back_click(win, x, y);      /* WM_XBUTTON*, XBUTTON1: mouse back */
test_ui_mouse_forward_click(win, x, y);   /* WM_XBUTTON*, XBUTTON2: mouse forward */
test_ui_mouse_drag(win, x0, y0, x1, y1);  /* press, move, release */
test_ui_mouse_down(win, x, y);            /* press, held until test_ui_mouse_up(win, x, y) */
test_ui_mouse_move(win, x, y);            /* pointer travels while the press is held */
test_ui_mouse_wheel(win, x, y, delta);    /* delta in wheel units */
test_input_command_exec_count(CMD_TOGGLE_FULLSCREEN);
test_input_modifier_state();              /* KEY_MOD_CTRL / KEY_MOD_SHIFT / KEY_MOD_ALT */
```

Injected input never really presses a key, so `input.c` tracks the modifier state
from the injected `WM_KEYDOWN`/`WM_KEYUP` messages in self-test mode and reads
`GetAsyncKeyState` in the GUI.

Injected mouse coordinates are **client** coordinates; the window handler converts
the wheel message (which arrives in screen coordinates) back with `ScreenToClient`,
so `test_input_cursor_x()`/`test_input_cursor_y()` are always client-space. A control is
clickable only while its `HWND` exists, holds the `WS_VISIBLE` bit and is enabled:
`test_ui_click_button()` returns false otherwise — window closed, hidden by the visibility
rule, dropped from a too narrow band, or disabled — without firing its command.
`test_ui_bar_control_shown()`/`test_ui_bar_control_enabled()` report those states.

A click vs. a drag is decided by whether the pointer moved between press and
release (`test_input_click_count()` / `test_input_drag_count()`); a press that ends because
the window loses mouse capture counts as a drag too, and a release with no press
before it is not a click at all. `GetCapture()` reports which window owns the
pointer.

## Configuration

`config.c` is the only source of tunables; `config()` returns the current values
and every setter validates its input (see `doc/config.md`). `ui_bar.c`,
`render.c` and `window.c` read from it, so a setter plus `ui_invalidate()`
changes the next capture. In self-test mode the config file is
`build\selftest\config.ini`, so the tests never touch a real `media-viewer.ini`.

## Media clock

`clock_init(clock, owner_window, tick, ctx)` prepares a `Clock` the caller supplies
and remembers the window its timer is armed on; every other call takes the clock as
its first argument: `clock_set_interval(clock, ms)`,
`clock_resume(clock)`, `clock_advance(clock, ms)`, `clock_pause(clock)`,
`clock_fini(clock)`. Any
number of clocks can live in the process and each counts on its own. Animation
playback owns the clock of the item on screen: `anim_clock()` returns it, and it
is NULL while nothing plays. The struct's members are private to `clock.c`;
`clock_fini` clears the timer and the counters, and whether a clock is in use at
all is the owner's bookkeeping: `test_clock_exists(clock)` is true for any
non-NULL pointer, `test_clock_interval_ms(clock)` reads its tick spacing and `test_clock_now_ms(clock)`
the time it has counted - the latter two assert that a clock is there. In a running GUI `clock_resume` arms a `SetTimer` on the
window the clock belongs to, with the clock's own address as its timer id (only a timer belonging to
a window keeps the id it is given), whose callback feeds `clock_advance`
with the real time since the previous tick; in the self-test (`stubs_active()`)
no timer is armed and tests advance and delete the clock by hand.

## Threads

Two threads run: the UI/main thread, which never waits for a decode, and the
image loader thread (`doc/loaderthread.md`). The view-order enumeration
(`doc/vieworder.md`) runs on its own STA thread, which exits once the order is
complete. Nothing polls: every wait is a blocked `WaitForSingleObject` on an event the
producer sets at each state change, so an idle app uses no CPU. Tests express an
async expectation as a wait (`test_media_wait_loaded`, `loader_wait_idle`,
`test_loader_wait_terminal`, `test_loader_wait_thumbnail`, `test_loader_wait_overlay`) whose
timeout is a safety net rather than a delay. `test_budget_tripped()` and
`test_budget_would_trip(ms)` report a test that runs past `TEST_BUDGET_MS`
(1000 ms).

## Heap discipline

`util.c` provides `Buf` (self-growing) and `heap_strdup`, `heap_dup_n`,
`heap_format`, `heap_read_file`, ... — no fixed-size string buffers anywhere.
Debug builds track every allocation and report leaks and corruption; see
`doc/leak-detection.md`.

## Last error (one per thread)

`util_set_error()` / `util_last_error()` address the **calling thread's** slot
(`__declspec(thread)`), so a loader thread's failure never overwrites the message
the UI thread is about to show. `util_thread_shutdown()` releases the slot of the
thread that calls it: every thread that sets an error calls it before it exits
(the image loader and the view-order loader threads as well as the main thread).
Errors that belong to one media item live in that item's own `char*` slot
(`error_set`/`error_clear`/`error_get`), not in the thread's last error.
A message that names a file names only its basename: `path_basename()` (in
`src/app/util.c`) returns the tail after the last `\` or `/` as a pointer into
the string it was given - no copy, no allocation.

## Message dialogs

`show_messagebox(fmt, ...)` formats a message printf-style, widens it and shows it
in a modal dialog titled "Media viewer"; both buffers are released inside the call.
Only the GUI path uses it - the self-test harness never raises a dialog, which
would block a headless run.
