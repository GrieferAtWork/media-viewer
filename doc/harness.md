# Self-test harness

CLI-driven test skeleton: window, placeholder render, input injection, pixel
assertions. No user interaction, no sleeps.

## Commands

```
build.bat                 debug   -> out\media-viewer-d.exe  (/MTd, _DEBUG) - the default
build.bat --release       release -> out\media-viewer-r.exe
test.bat                  build + run whole suite (debug binary)
test.bat --release        same, against the release binary
media-viewer.exe --selftest [--list | --only <ID|wildcard>[,<ID|wildcard>...] | --phase <N>[,<N>...]] [--verbose] [--fast-fail] [--times <N>] [--threads <N>]
media-viewer.exe --settings-shot=<tab>   save build\selftest\settings-<tab>.png and exit (`all` captures every tab)
media-viewer.exe --test-decode <file>    decode <file> headlessly, print every step, exit (`doc/decodetest.md`)
media-viewer.exe [file] [--perf-log] [--vo-seed=<file>]
```

`build.bat` compiles through msbuild on `.vs\media-viewer.sln`
(`.vs\media-viewer.vcxproj`): the `Debug` and `Release` configurations,
objects in `build\app_d`, `build\app_r`. Every static library under
`src\external\*\lib` exists twice, `foo-d.lib` (debug CRT, unoptimized) and
`foo-r.lib` (release CRT, `/O2` + `/GL`); the matching object directories are
`build\external\foo-d` and `build\external\foo-r`. `build.bat` calls each
`src\external\*\build.bat` with `--release` when it is building the release or
dist binary, so the linked library always matches the CRT of the executable.

Every `src\external\*\build.bat` takes its flags from two variables:
`MODEFLAGS` (`/Od /MTd` for the debug variant, `/O2 /Oi /Ob2 /Ot /Oy /GL /MT`
for the release one) and `VARIANTFLAGS` (the library-specific defines of that
variant). The release variant always carries `/DNDEBUG` — `/O2` alone does not
define it — plus release-only defines where the library has them
(`/DPNG_INTEL_SSE`, `/DSQLITE_OMIT_LOAD_EXTENSION`). The debug variant carries
the library's own check macros where those exist without producing output
(`/DZLIB_DEBUG`, `/DSQLITE_DEBUG`). No external library is built with
stdout/stderr logging, in either variant, and no external library is built with
`/RTC1`.

`src\external\flagstamp.bat` stores the exact flag set of a build in
`build\external\<lib>-<variant>\buildflags.txt`; when the flags change, it wipes
that object directory so nothing keeps an stale object compiled with the old
flags.

All builds emit `.pdb` files. Exit codes: `doc/exit-codes.md`.

The binaries are GUI-subsystem (`/SUBSYSTEM:WINDOWS`): no command window is opened,
and `util_attach_console()` attaches the spawning console when none was inherited.
Self-test output collected by `test_context_printf()` sits in the `TestContext`'s
pending-output `Buf` and is written to the stdout handle with `WriteFile` by
`test_context_flush()`, which `test_run_one()` calls after every test. Arguments
come from the wide command line
(`command_line_split(GetCommandLineW(), &argc)`) as heap-allocated UTF-8 — the ANSI
`argv` would turn a non-ASCII file name into `?`.

## Report

```
self-test suite: 350 test(s)
  FAIL  T2.3   the status text is clipped to the band
PASS T2.4     the bar is hidden in fullscreen       (3 ms)
  TIME  T5.8   budget exceeded on all 3 attempts: 1180 ms, 1043 ms, 1210 ms (limit 1000 ms)

4 assertion(s) failed, 348 test(s) passed
1 test(s) failed to stay inside the budget on all 3 attempts
```

The header and closing summary (`ALL TESTS PASSED (N)`, or `<M> assertion(s) failed,
<N> test(s) passed`) always print. A `TIME` test is not an assertion failure: it is
counted in its own line and never in the `<M>`/`<N>` figures. `PASS` lines need
`--verbose`; `--only ...` and
`--phase ...` imply it, so a partial run always names its tests. They also imply
`--selftest`: a filter never opens the GUI. Several values are allowed, separated by
`,` or blanks inside one argument (`--phase "1 2"`, `--only T10.1,T10.2`) or as
several arguments (`--phase 1 2`); the `=` form keeps every value in the argument it
is attached to. A repeated flag adds to the values already collected (`--phase 1
--phase 2` = phases 1 and 2). An `--only` value is a wildcard pattern (`*` any run of
characters, `?` exactly one, case-insensitive), so `--only T1.*` selects the same tests
as `--phase 1`; a plain id is a pattern that matches itself. Otherwise only `FAIL`,
`TIME` and `WARN` lines appear. A `WARN` line marks a
test that ran past its budget and only passed on a later attempt; the closing summary
also counts those tests. A `TIME` line marks a test that ran past the budget on every
attempt: it is not an assertion failure, it is counted on its own line after the
re-run line. A filter matching nothing prints `no test matched the filter`.

`--times <N>` (`--times=N`) puts every test the filter matched into the pool N times, 1 by
default: all copies are handed out to the worker threads side by side, so
`--only T0.1 --times 16 --threads 16` runs `T0.1` sixteen times at once. The header
prints once, the closing summary totals every copy, and a solo test still waits for the
pool to be empty before each of its copies starts.

`--fast-fail` ends the process at the first failing assertion: the pending output of
the failing test is flushed, `HALT (--fast-fail enabled): subsequent tests are
skipped.` is printed and the run exits with `1` while the output lock is held, so no
other worker can print after it. Tests still in the pool are never run, so the closing
summary is not printed.

`--threads <N>` (`--threads=N`) hands the filtered tests to a pool of N worker
threads: half the logical processor count when the flag is absent, 2 with
`--real-windows`. Each worker takes the next pending test, runs it and then takes the
next one, so `PASS`/`FAIL` lines appear in completion order rather than table order.
A worker count larger than the number of pending tests is cut down to it. The join
waits for every worker and gives up when no test has been handed out for 20 s — that
is 20 s after the last test finished, not 20 s after the last one was distributed —
then prints `test workers stalled: ...` with one `still running: <ID> <name>` line per
test still in progress and exits with `7`. Tests never handed out are not listed.
`TestContext` is thread-local, the harness counters are atomic and stdout writes are
serialised through the output lock, so a test runs the same on any thread; private
files live in `private-<test id>-<thread id>`.

In self-test mode the window is never `ShowWindow`'d; `ui_invalidate()` still
composites and blits, so captures and clicks behave as in normal mode.

## Test-only functions

Every function outside `src/app/tests` that exists only to drive the suite (input
injection, frame capture, counters, state getters) is named `test_...` and is dead
code in a normal run; it loses the prefix as soon as the app calls it. Each such
function and its declaration sits at the end of its `.c`/`.h` inside one
`#ifndef WITHOUT_TESTS` block. The side effects the stubs record and the pixel-buffer
counters (`image_live_buffers`, `image_live_bytes`) live on the
`Application` the stub call is made with (`src/app/application.h`); the rest of
the runtime state the harness keeps lives in the `TestContext` object
(`src/app/test_context.c`): `test_context()` returns it, `test_context_init()` /
`test_context_fini()` set it up and release it. `test_app()` is the thread-local
suite `Application` (`static __declspec(thread) TestContext g_test_context`), so
those counters are per-test: a test running beside other tests counts only its own
buffers. A test that drives a session end gives its app a session file of its own
with `app_set_session_file()`; without one the process temp session file is used
(`doc/session.md`).

Settings are read through the window the test drives: `window_config(win)`.
`app_config(test_app())` appears only where the test has no `Window` in scope
(config-file parsing, the decode interface, the posstore, the settings dialog).

## Modules

| File | Role |
|---|---|
| `main.c` | command line, master `__try/__except`, `shutdown_all()` |
| `cli.c` | argument parsing |
| `definc.h` | CRT debug config, `LEAK_DBG_*`, `countof()`, `app_assert()` (first include everywhere) |
| `test_context.c` | the `TestContext` singleton: the suite's `Application`, its pending output `Buf`, the harness counters |
| `test_core.c` | phase tables, the test pool, the report |
| `test_utils.c` | `expect()`, the pixel assertions, failure dumps, the budget clock, private files, shared scene helpers (`test_open_scene`, `test_scene`, `test_press`, `test_display_rect`, `test_control_shown`, `test_window_title`, …) |
| `test_decoder_utils.c` | the shared probe + open of a file through a handler: `test_decoder_for()`, `test_open_path()`, `test_open_fixture()`, `test_open_probe()` / `test_open_probe_fixture()` |
| `test_debug.c` | exception/crash reporting, the `app_assert()` message, `gle_warnif()` warnings, the thread stack dump |
| `test_frame.c` | captured frame: `test_frame_capture()`, `test_frame_px()`, `test_frame_free()` |
| `test_phase<N>_<part>.c` | every phase source file carries the phase number and the part of the phase it covers (`test_phase20_raw.c`, `test_phase15_settings.c`) |
| `fixtures*.c` | seed-derived media writers: text in every encoding, GIF, APNG, SVG, icons. Each fixture is written by its `require_fixture_<name>()` on the first call (`doc/selftest.md`, per format in `doc/decoders/`) |
| `mediatype.c`, `vieworder.c`, `vieworder_explorer.c`, `stream.c`, `anim.c`, `loader.c/.h`, `image.c`, `dec_*.c`, `media.c`, `media_overlay.c`, `media_paint.c`, `media_refine.c`, `split.c`, `split_cache.c`, `textview.c`, `transform.c`, `scale.c`, `config.c`, `util.c`, `window.c`, `render.c`, `ui_bar.c`, `ui_menu.c`, `ui_about.c`, `icons.c`, `input.c`, `reference.c`, `trash.c`, `watch.c`, `stubs.c`, `session.c` | application subsystems — each documented in `doc/` (see the index) |

Artifacts: `build\selftest\` (fixtures in `build\selftest\media\`, failure dumps as
`fail-<ID>-<thread id>.png`). The pool scans `build\selftest\fail-*` once before the
first test is handed out and deletes the dumps of a test (every dump whose name starts
with that id) before that test runs.

`build.bat` runs `src\tools\icon-generator\icon-generator.exe`, which regenerates
the `.ico` files in `tools\icon-generator\icons` when stale — each of them
alongside a same-named `.png` of its largest size; `src\app\res.rc`
embeds the `.ico` files into the exe (`doc/icons.md`). Every module that owns
process-lifetime memory has a `*_shutdown()`, called by `shutdown_all()` before
exit.

## Tests

A phase has exactly one header, `test_phase<N>_<topic>.h` (the topic is the phase's
subsystem), declaring the test tables of every source file of that phase. Its include
guard is `APP_TESTS_TEST_PHASE<N>_<TOPIC>_H`. Each phase file exports its own
NULL-terminated table:

```c
const Test phase0_tests[] = {
    UNIT_TEST("T0.1", "harness negative probe", t0_1_negative_probe),
    ...
    TEST_TABLE_END
};
```

`test_core.c` lists the tables in run order, so the suite size is known at build time.
No test is ever removed. A crashing test is not caught by the harness: the exception
unwinds to `main.c`'s `__try/__except`, which prints the code and stops the run.

- `UNIT_TEST(id, name, fn)` — `void fn(void)`, touches no window.
- `INTEGRATION_TEST(id, name, fn)` — `void fn(Window* win)`: `run_test()` creates the
  window with `window_create(NULL)`, passes it in, and destroys it afterwards. The
  window brings its own pipeline, bar, menu, view order and pad session, so no test
  sees another's state. Its position store is pointed at `positions.db` in its
  private directory before the test runs: a remembered position never comes from
  another test and the database beside the exe is never used. A test that must control
  the window itself (custom title, close/rebuild) takes no parameter and is registered
  as a `UNIT_TEST`.
- `SOLO_UNIT_TEST(...)` / `SOLO_INTEGRATION_TEST(...)` — the same, but the pool hands
  the test out only when no other test is running and hands out nothing while it runs;
  workers blocked on it wait on the pool's `drain` event, which is set when the last
  running test finishes. Each one is justified in the `Solo tests` table of
  `doc/selftest.md`.
- `REAL_UNIT_TEST(...)` / `REAL_INTEGRATION_TEST(...)` / `REAL_SOLO_INTEGRATION_TEST(...)`
  — the test needs behaviour the
  mock window table does not imitate. `Test.real_windows` is set, so `test_attempt()`
  clears `Application.fake_windows` before the window is created (unless the run
  already forces real windows with `--real-windows`). doc/win-wrappers.md.
- A test that measures a timer paced by the screen names the rate itself with
  `test_app_set_refresh_rate(app, hz)`: while the stubs are on that is the refresh rate
  the app reports (`Application.refresh_rate_hz`; `0` asks DWM). doc/pannav.md.
- A test that measures time reads the app's own clock: while the stubs are on
  `app_GetTickCount64(app)` answers with `Application.tick_count`, which
  `test_app_set_tick_count(app, tick)` sets and `test_app_advance_tick(app, ms)` moves
  forward by `ms`. doc/win-wrappers.md.

Before every test attempt `test_attempt()` rebuilds the app (`test_context_reset()`),
which starts from a fresh config holding
the documented defaults; it then pins every `default-zoom-*` key to
`100` and pins `preload-prev-count`, `preload-next-count` and `preload-threads` to
`0`, so no test sees a background decode it did not ask for. It pins
`control-bar-visibility` to `never`: the bar takes client area from the media, so a
test that measures the display area from the client size needs it absent unless it
switches it on itself. It also pins
`video-gpu-rendering` to `none`, keeping the media pane on the CPU composite: only phase
42 takes a device, through `gpu_on()`, which sets the app's `gpu_test_enabled` flag
that `gpu_create()` asserts on under the stubs. It also pins
`remember-video-position` and `remember-text-position` to `false`: the position
database is never opened unless a test switches those back on with
`test_posstore_on()`. `test_posstore_path()` is that test's own `positions.db`, in
`build\selftest\media\private-<test id>-<thread id>`, so separate tests never share one.
A test that changes the config does not restore it: the next attempt starts from the
defaults again. `test_frame_free()` frees the captured frame.

Every test function is `static`; helpers shared between files are the exceptions:
general ones in `test_utils.c` (`test_`), decoder opens in `test_decoder_utils.c`
(`test_`), fixtures in `fixtures*.c` (`fixture_`,
`require_fixture_`),
phase-specific ones with the phase prefix after `test_` (`test_p7_bar_always`,
`test_p7_menu_index_of`).

## Opening media in a test

`test_decoder_utils.c` does the probe, the byte source and the handler call in one
step. None of these functions assert: they return a `LoadStatus` and put the reason of
a failure in `util_last_error()`, so the caller decides what to `expect()`.

```c
const Loader* test_decoder_for(MediaFormat fmt);      /* NULL when no decoder answers */

LoadStatus test_open_path(const char* path, MediaFormat fmt, bool streaming,
                          CancelCheckFn cancel, void* cookie,
                          LoaderCtx** ctx, LoaderInfo* info);
LoadStatus test_open_fixture(const char* fixture, MediaFormat fmt, bool streaming,
                             CancelCheckFn cancel, void* cookie,
                             LoaderCtx** ctx, LoaderInfo* info);
LoadStatus test_open_probe(const char* path, bool streaming, CancelCheckFn cancel,
                           void* cookie, LoaderCtx** ctx, LoaderInfo* info,
                           const Loader** loader);
LoadStatus test_open_probe_fixture(const char* fixture, /* same arguments */);
```

`test_open_path` / `test_open_fixture` name the handler by format; `test_open_probe*`
takes the handler from the probe and can hand it back through `loader`. Every phase
keeps a thin wrapper that calls one of them and asserts `LOAD_OK`; a test that expects
the open to fail or to be cancelled calls `test_open_fixture()` directly.

## Assertions

```c
expect(cond, "printf-style detail", args...);
expect_region_is(frame, x0, y0, x1, y1, pixel_bgra_of(b, g, r, a),
                 "the pixel over media pixel (%d,%d)", mx, my);
```

`expect` is a macro: detail arguments are evaluated only on failure. The running test
id is implicit. On failure the harness prints `FAIL <ID> <detail>` and records the
failure.

Every pixel check goes through the region/image helpers, so any failure - tolerance
based ones included - writes `build\selftest\fail-<ID>-<thread id>.png`: the captured
frame with the compared region outlined in red and the offending pixel marked yellow. A
second failure in the same test instance writes `fail-<ID>-<thread id>-2.png`, and so
on; the thread id keeps the instances of one test id (`--times`) from overwriting each
other's dumps. Before a test runs, the
pool removes every dump in `build\selftest` whose name belongs to it. Like `expect`, the last
argument of every helper is a printf-style format: its arguments are formatted only
when the assertion fails.

| helper | compares |
| --- | --- |
| `expect_region_is` / `expect_region_close` | region vs one colour, exact / within `tolerance` |
| `expect_region_rgb_is` / `expect_region_like` / `expect_region_like_rgb` | region vs a region of another frame, alpha ignored in the `_rgb`/`_like` variants |
| `expect_region_differs` | two regions that must not be identical (dump has no marked pixel) |
| `expect_region_opaque` / `expect_region_transparent` | alpha of every pixel in the region |
| `expect_region_ink` / `expect_region_has_ink` | at least `min` pixels differ from a base colour (the region's top-left pixel with `expect_region_has_ink`) |
| `expect_region_colour_count` | how many pixels match a colour, within `min`/`max` |
| `expect_region_is_one_of` | every pixel is one of two colours |
| `expect_image_is` / `expect_image_close` / `expect_image_rgb_is` / `expect_image_like` | the same on an `Image` instead of a captured frame |
| `expect_images_like`, `expect_pixels_like` | two decoded images, or a pixel array against a reference |

Coverage masks (glyph masks) are dumped with `test_failure_mask(first, w, h, second,
w2, h2)`, which writes one grey picture per mask, side by side. Bounds are validated:
a region outside the frame fails, it is not skipped.

`test_probe_begin()` / `test_probe_end()` temporarily allow failures (used by `T0.1`
and `T0.35` to prove a broken assertion is detected and dumped). Those two tests
`file_delete()` the review images they write before returning.

## Invariants (`app_assert`) and `countof`

`app_assert(expr)` (`definc.h`) checks an invariant before the code touches it. A
failing one prints the expression, file, line, function and running test id, then — in
self-test mode — `subsequent tests were skipped` and the run stops; in normal mode it
shows a dialog and breaks into the debugger. It compiles away with `WITHOUT_TESTS`.
Constructors still fail for genuine reasons (no memory, refused OS call), returning
false/NULL with the reason in the thread's last-error slot.

`countof(A)` replaces `sizeof(A) / sizeof(A[0])` everywhere, including length arguments
of APIs that take a character count.

## Frame capture

Every `Render` keeps an off-screen top-down 32-bit BGRA DIB — the client area plus 256
device px of slack on each side — with a client-sized viewport inside it.
`render_stage()` fills the viewport (bar band, display area, status text);
`render_commit()` copies it to the window with one `BitBlt`. `ui_invalidate()` is the
only redraw entry point (stage + commit + control repaint) — see `doc/rendering.md`.

`test_frame_capture()` returns that DIB: the exact content the `BitBlt` delivers, since
an unshown window is never painted by the system. GDI child controls are asserted
through their `HWND`s, not pixels. `test_render_composite_count()`,
`test_render_commit_count()`, `test_render_blit_count()` and `test_render_pending()`
make "exactly one render pass" an assertion.

## Input injection

Bar controls are created with `hMenu` = band slot + 1 (`UI_BAR_CONTROL_ID(SLOT_…)`);
`WM_COMMAND` reports it in `LOWORD(wp)` and `input_handle_command()` maps it back via
`ui_bar_command_for_id()`. Bar buttons dispatch on `BN_CLICKED`; the second press of a
double-click is passed to the control as a plain press, so its release dispatches too.
`test_ui_mouse_double_click()` posts the four messages a real double-click produces on a
`CS_DBLCLKS` class: press, release, double-click, release.
Menu entries carry `MENU_COMMAND_BASE + command` (label-only entries carry
`MENU_LABEL_ID_BASE + n`); the error view's "Open Externally"/"Retry" buttons carry
`MENU_COMMAND_BASE + command`.

```c
test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_FULLSCREEN));  /* SendMessageW(BM_CLICK) */
test_ui_send_key(win, VK_F11);                 /* posts WM_KEYDOWN/WM_KEYUP */
test_ui_send_key_combo(win, 'W', KEY_MOD_CTRL);
test_ui_mouse_click(win, x, y);                /* press + release */
test_ui_mouse_double_click(win, x, y);
test_ui_mouse_middle_click(win, x, y);
test_ui_mouse_middle_down(win, x, y);           /* held until test_ui_mouse_middle_up() */
test_ui_mouse_middle_up(win, x, y);
test_ui_mouse_back_click(win, x, y);           /* WM_XBUTTON*, XBUTTON1 */
test_ui_mouse_forward_click(win, x, y);        /* WM_XBUTTON*, XBUTTON2 */
test_ui_mouse_drag(win, x0, y0, x1, y1);       /* press, move, release */
test_ui_mouse_down(win, x, y);                 /* held until test_ui_mouse_up() */
test_ui_mouse_move(win, x, y);
test_ui_mouse_wheel(win, x, y, delta);         /* wheel units */
test_input_command_exec_count(win, CMD_TOGGLE_FULLSCREEN);
test_input_modifier_state(win);
```

Injected mouse coordinates are **client** coordinates; the wheel message arrives in
screen coordinates and is converted back with `ScreenToClient`, so
`test_input_cursor_x(win)`/`test_input_cursor_y(win)` are always client-space. Injected
input never really presses a key, so `input.c` tracks modifiers from the injected
messages in self-test mode and uses `GetAsyncKeyState` in the GUI.

A control is clickable only while its `HWND` exists, is `WS_VISIBLE` and enabled;
`test_ui_click_button()` returns false otherwise (window closed, hidden by the
visibility rule, dropped from a too-narrow band, disabled) without firing its command.
`test_ui_bar_control_shown()`/`test_ui_bar_control_enabled()` report those states.

A click vs. a drag is decided by whether the pointer moved between press and release
(`test_input_click_count(win)` / `test_input_drag_count(win)`); a press ending because the
window lost capture counts as a drag, and a release with no press is not a click.
`GetCapture()` reports which window owns the pointer.

## Configuration

Every setter validates its input; a setter plus `ui_invalidate()` changes the next
capture (`doc/config.md`). Self-test mode uses `build\selftest\config.ini`, never the
`.ini` named after the exe.

## Frame pacing

`window_loop(window)` (`src/app/window.c`) is the UI thread's message loop. With no
playing media it pumps messages with `GetMessageW`. With playing media it waits on
`MsgWaitForMultipleObjects(0, NULL, FALSE, ms, QS_ALLINPUT)` until the frame on screen has
run out of its hold (`QueryPerformanceCounter` timing), dispatches whatever messages
arrived meanwhile, and only then calls `render_poll` to take the next frame. The next
boundary is the display time `media_next_frame_ms` reports for the frame the item has
queued, measured from the item's position; with nothing queued it is the frame
interval. A wait wakes on the system clock's tick, so the loop raises the timer
resolution to 1 ms with `timeBeginPeriod` when it starts and calls `timeEndPeriod` when
it ends. The ticks elapsed since the previous boundary go to
`anim_tick`/`video_tick`. Tests
advance playback by calling `anim_tick`/`video_tick` with an explicit number of
milliseconds.

## Threads

The UI thread never waits for a decode; each media item has its own loader thread
(`doc/loaderthread.md`) and the view-order enumeration runs on its own STA thread, which
exits when the order is complete (`doc/vieworder.md`). Tests run on half the logical
processor count by default (`--threads`, see the report section above); every thread that runs a test
carries its own `TestContext`. Nothing polls: every wait is a
blocked `WaitForSingleObject` on an event the producer sets, so an idle app uses no CPU.
Tests state an async expectation as a wait (`test_media_wait_loaded`, `test_loader_wait_idle`,
`test_loader_wait_terminal`, `test_loader_wait_thumbnail`, `test_loader_wait_overlay`,
`test_loader_wait_sitting`) —
the timeout is a safety net, not a delay. A decode that must still be in flight while the
UI is looked at is stopped at its unit of work instead of made large:
`test_loader_hold_upcoming(true)` marks every loader created afterwards as held,
`test_loader_step(loader)` lets exactly one unit of work through and returns when the
decode is sitting at the next boundary (false when it came to rest), and
`test_loader_release(loader)` lets one run to its end (the hold is cleared before each
test attempt). The held decode is in `LOADER_RUNNING` and its overlay arms exactly
`loading-overlay-ms` after it started. `test_budget_tripped()` and
`test_budget_would_trip(ms)` report a test past `TEST_BUDGET_MS` (1000 ms). A test
that runs past the budget is re-run with a fresh state, up to `TEST_BUDGET_ATTEMPTS`
(3) attempts in total; the assertions of a discarded attempt are rolled back. Only
when every attempt is slow the test gets a `TIME` line and is counted separately, not
as an assertion failure. A test that passed on a later attempt
prints a `WARN` line. `test_budget_pause()` / `test_budget_resume()` freeze the clock
for the running test: wall-clock time between the two calls is not charged to it.
`fixture_once()` — the body of every `DEFINE_REQUIRE_FIXTURE` — wraps its
`InitOnceExecuteOnce` in them, so generating a fixture, and waiting for another thread
that is generating it, costs the test nothing.

## Heap discipline

`util.c` provides `Buf` (self-growing) plus `heap_strdup`, `heap_dup_n`, `heap_format`,
`heap_read_file`, … — no fixed-size string buffers. Debug builds track every allocation,
including plain `malloc`/`calloc`/`realloc`: `doc/leak-detection.md`.

## Last error (one per thread)

`util_set_error()` / `util_last_error()` use the **calling thread's** slot
(`__declspec(thread)`), so a loader thread's failure cannot overwrite what the UI is
about to show; every thread that sets an error calls `util_thread_shutdown()` before
exiting. A media item's own error lives in its `char*` slot
(`error_set`/`error_clear`/`error_get`). File names in a message are basenames:
`path_basename()` returns the tail after the last `\` or `/` — a pointer, not a copy.
A Win32 code quoted in a message goes through `win_error_text(code)`, which renders it as
`0x<hex> (<decimal>): <FormatMessageW message>` (codes without a system message as
`... : (no message)`); the string is heap-allocated and freed by the caller.

## Message dialogs

`show_messagebox(fmt, ...)` formats a message printf-style, widens it and shows it in a
modal "Media viewer" dialog, freeing both buffers in the call. GUI only: the harness
never raises a dialog.
