# Self-test catalogue

Every test ID, grouped by phase. IDs are never removed; the notes at
the bottom state what each one asserts.

Run the whole suite with `test.bat` (debug binary by default; `test.bat --release`
tests the optimized build).

| Phase | IDs | Covers |
|---|---|---|
| 0 | T0.1 – T0.9 | harness |
| 0 | T0.10 – T0.32 | util, command-line parsing, name comparison |
| 0 | T0.33 – T0.34 | the `pixel_bgra` type: byte order, packing, channel edits |
| 0 | T0.35 | pixel assertions: a tolerance failure writes a review image |
| 0 | T0.36 | every test id names exactly one test |
| 1 | T1.1 – T1.21 | config, window geometry |
| 2 | T2.1 – T2.26 | window shell, dropped files |
| 3 | T3.1 – T3.13 | format detection |
| 4 | T4.1 – T4.30 | still-image decoders, decode lifecycle |
| 4.5 | T4.16 – T4.28 | loader interface |
| 5 | T5.1 – T5.20 | async loading, loader threads |
| 6 | T6.1 – T6.47 | zoom/pan, resampling |
| 7 | T7.1 – T7.109 | control bar, input dispatch, menu, zoom rules, glyphs/labels |
| 8 | T8.1 – T8.81 | animation decoding, streaming, on-screen playback |
| 9 | T9.1 – T9.9 | SVG |
| 10 | T10.1 – T10.16 | view-order loading, Explorer integration, seed files |
| 11 | T11.1 – T11.41 | text pane, split unit, panes, backdrops |
| 12 | T12.1 – T12.30 | change watch, clipboard reference, trash, reload |
| 13 | T13.1 – T13.26, T13.30 – T13.37 | FFmpeg video, position store |
| 14 | T14.1 – T14.13 | rename popup, pair rename, Explorer stub |
| 15 | T15.1 – T15.67 | settings window, widgets, scrolling |
| 16 | T16.1 – T16.46 | preload cache slots, thread cap, cached decodes |
| 17 | T17.1 – T17.25 | cursors, animated cursors |
| 18 | T18.1 – T18.13 | fallback view order, sorting modes |
| 19 | T19.1 – T19.13 | WebP decoding, canvas compositing, seeking, playback |
| 20 | T20.1 – T20.9 | camera raw via LibRaw |
| 21 | T21.1 – T21.17 | PCX/DCX pages, palettes, RLE, page walking, cancellation |
| 22 | T22.1 – T22.21 | TIFF via libtiff |
| 23 | T23.1 – T23.13 | JBIG via libjbig |
| 24 | T24.1 – T24.16 | Lerc via liblerc |
| 25 | T25.1 – T25.16 | JPEG 2000 via libopenjpeg |
| 26 | T26.1 – T26.18 | JPEG XL via libjxl |
| 27 | T27.1 – T27.14 | farbfeld |
| 29 | T29.1 – T29.19 | AVIF via libavif |
| 30 | T30.1 – T30.15 | WBMP |
| 31 | T31.1 – T31.22 | Sun Raster |
| 32 | T32.1 – T32.22 | SGI |
| 33 | T33.1 – T33.18 | DDS |
| 34 | T34.1 – T34.20 | Paint.NET |
| 35 | T35.1 – T35.15 | Layer visibility |
| 36 | T36.1 – T36.16 | The layer list on the band |
| 37 | T37.1 – T37.10 | Layers in JPEG XL |
| 38 | T38.1 – T38.16 | PSD/PSB |
| 39 | T39.1 – T39.14 | Remembered layer visibility |
| 40 | T40.1 – T40.10 | Session restore after a reboot |
| 41 | T41.1 – T41.18 | PSD/PSB layer kinds |
| 42 | T42.1 – T42.51 | GPU media rendering |
| 43 | T43.1 – T43.22 | Touchscreen contacts, pan, pinch and taps |
| 44 | T44.1 – T44.48 | Pan navigation: neighbour previews, device gates, snap-back, the area comparison, the speed a pan ends with, the coast a pan that steps nowhere leaves, a pan held while the media under it changes |
| 45 | T45.1 – T45.7 | Pan previews drawn by the media pane's device |

## Waiting for asynchronous work

A test that looks at what a loader produced waits for the loader to come to rest on
its state event (`test_loader_wait_idle`, `test_render_wait_idle`, `test_split_wait_cached`)
and then harvests the published stages on the UI thread (`render_apply_stages` or
`render_poll`) before asserting: a stage sitting in the loader's ring is not yet on
the pipeline. `settle_unit(win, ms)` (`src/app/tests/test_phase16_helpers.h`) does
both for a navigation.

## Files a test writes

A test never writes into a fixture: files it creates, rewrites or deletes
live in `build\selftest\media\private-<test id>-<thread id>` (`test_private_*` and
`test_write_*`, `src/app/tests/test_utils.h`). `test_private_clean()` deletes every
`private-*` directory left by an earlier run before the first test starts. Watch tests keep the watched files
there as well, since a watch covers one directory. A test that saves the config (`config_save()`, or a session end) aims it at
its own directory with `test_config_here("<name>.ini")`, so the `.ini` beside the exe is
untouched. Failure images (`build\selftest\fail-T<id>.png`) are review artifacts and
stay in `build\selftest`: before the run starts every `fail-*` file there is listed,
and each test deletes the images named after it (`fail-<id>.png`, `fail-<id>-2.png`,
...) before it runs. Every assertion that inspects pixels - tolerance-based ones
included - writes one: the captured frame with the compared region outlined in red and
the offending pixel marked yellow (`doc/harness.md`, "Assertions").

## Fixture media

Every fixture has a `require_fixture_<name>()` function, declared in
`src/app/tests/fixtures.h` and defined in the family file that writes it
(`seed8.png` -> `require_fixture_seed8_png()`). A test calls it before touching the
file; `InitOnceExecuteOnce` runs the writer exactly once, so tests on different
threads never race on it. Writers of different fixtures run side by side, so a writer
keeps its scratch in local storage: a `static` buffer it fills is shared with the
other writers. Nothing is read from disk to know what a fixture
contains: expected pixels come from the same seed function the writer used. Fixture
files stay read-only; a test that has to modify one copies it into its private
directory first. The fixtures of a format are documented with its decoder
(`doc/decoders/`).

```c
fixture_expected_pixel(seed, x, y)   // -> pixel_bgra
    r = (x*31 + y*17 + seed)      & 0xFF
    g = (x*7  + y*11 + seed*3)    & 0xFF
    b = (x*13 + y*5  + seed*5)    & 0xFF
    a = 255
```

Values below 16 are pushed up, so no fixture is near-black.
`fixture_alpha_at(seed,x,y) = (x*5 + y*3 + seed*11) & 0xFF` and
`fixture_gray_at(seed,x,y)` is the luminance `(r*299 + g*587 + b*114)/1000` of the
seeded pixel. `fixture_decode_rgba(path, &w, &h)` decodes any fixture back to RGBA
through stb (caller frees) for tests that need the bytes rather than the media
engine.

Files that exist only to feed the type probe: `clip.mp4/mkv/avi/flv` and
`png_named_as_txt.txt` (header-only containers), `extension_only.mov` (4 bytes, no
container magic: the extension alone identifies it), `empty.png` (0 B),
`truncated_bmp.bmp` ("BMx"), `mystery.dat`.

## Solo tests

`test_app()` is thread-local (`test_context.c`: `static __declspec(thread)
TestContext g_test_context`), so every running test has its own `Application`.
`test_image_live_buffers()`, `test_image_live_bytes()`, `test_failure_count()` and the
thread's last error belong to that app: they are per-test and safe to read while other
tests run in parallel. Such a test is registered normally (`UNIT_TEST`/`INTEGRATION_TEST`).

Solo registration (`SOLO_UNIT_TEST`/`SOLO_INTEGRATION_TEST`) is only for tests that count
a genuinely process-wide resource: the process's GDI object total, the window classes
registered in the process, the number of live objects of a subsystem that no test owns.
Such a test is handed out only when no other test is running, and no other test starts
while it runs (`doc/harness.md`). Every `SOLO_*` registration needs a rationale in this
table; anything else is registered normally.

| Test | Why it needs SOLO |
|---|---|
| T1.16 | `GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS)` counts the GDI objects of the whole process, not just this test's windows: a window created or destroyed by a test running beside it moves the baseline. |
| T7.36 | The same process-wide GDI total is read before and after five glyph-drawing passes; a concurrent test's controls would show up as a leak. |
| T11.31 | `test_textview_instance_count()` is the process-wide `g_pane_count`; "two panes alive" and "none left" are only decidable while no other pane exists. |
| T11.32 | Scintilla's window class is registered with the first pane and unregistered with the last one, process-wide: probing the class proves nothing while another test's pane keeps it alive. |

A process-wide GDI total is read only with no window of the test alive, and after one
window has been built and destroyed. The first window of a run takes objects that stay
for the whole run: the icon handles `LoadImage` hands out with `LR_SHARED` are cached by
the system, and the first window that must be redrawn gets the paint surface the system
builds for it. Both are released with the process.


## Known flaky tests

Document any sporadic failure here immediately. Flakiness always comes from
asynchronous work happening at the wrong time: identify the async paths, add debug
prints/sleeps at strategic points until the failure reproduces consistently, then fix
it. Never brute-force a flaky test by looping it; fix it in a separate commit once all
other work is done.

Report format:

```md
### T<id>

\```
  FAIL  T<id>    <the assertion, as the test states it>
\```

<guess on asynchronous step(s) that might still be running when the test looks>
```

When writing one such report, I should NOT overanalyse the issue or get distracted.
Actually figuring out the issue will require a process as stated above, so an overly
verbose analysis wouldn't even be that useful once the process of actually fixing
the issue starts.

---

*Flaky tests go here*

### T13.27

```
  FAIL  T13.27   the audio head fed no sample to the sink
```

Seen once in a release run of the whole suite (the debug run and a solo release run
of the test pass); the audio pump's decoded sample reaches the sink after the test
looks at it.

### T16.9

```
  FAIL  T16.9    the freed worker did not start the next slot
```

Seen once in a full debug run of the suite; a solo run and a run of the phase pass.
The slot whose worker was freed is handed to the next decode on the loader thread,
which the test reads before that hand-over lands.

### T35.9

```
  FAIL  T35.9    navigation kept the media object
```

Seen once in a release run of the whole suite (debug and the runs around it pass);
the media object handed to the render after a navigation step is still the one the
previous item owned.

### T9.5

```
  FAIL  T9.5     the error text is "failed to read "broken.svg": the decoder produced no pixels"
```

Seen once in a `--phase 9` debug run (the test alone and the run right after it pass):
the parse of the unterminated tag reaches the "no pixels" path before the error string
from the parser is written to the stage.

### T18.13

```
  FAIL  T18.13   the times of 'walk-a.png' could not be opened
```

Seen once in a release run of the whole suite (a run of the test alone passes): the
private file `test_write_png` just wrote is not openable by `CreateFileW` yet when the
times are set on it.

### T42.18

```
  FAIL  T42.18   the pane went aside without waiting for its decode (0 recorded)
```

Seen once in a release run of the whole suite (a run of the test alone passes): the
`hold_upcoming` decode reaches its boundary before the window is destroyed, so the
pane is put aside without a wait.

### T28.2

```
  FAIL  T28.2    jxr_cmyk.jxr could not be probed: could not read "jxr_cmyk.jxr": 0x20 (32): The process cannot access the file because it is being used by another process.
```

Seen once in a release run of the whole suite (`--phase 28` alone passes): another
worker's `require_fixture` is still writing that fixture while the probe opens it. The
same flake can end in an access violation instead: the probe's `head` buffer is NULL
when the file could not be read, and the following `p.head[0]` assertion is reached
because `expect()` records a failure and keeps going.

### T17.21

```
  FAIL  T17.21   a full load of three steps holds 2 pixel buffers
  FAIL  T17.21   a second pass holds 2 pixel buffers
```

Seen once in a release run of the whole suite (`--only T17.21` and the run right after
it pass): the frame the loader hands the unit keeps a buffer alive while the count is
read.

### T4.2, T4.16, T4.17, T4.28

```
  FAIL  T4.2     blocks32.jpg did not decode: could not read "blocks32.jpg": 0x20 (32): The process cannot access the file because it is being used by another process.
```

Seen once in a release run of the whole suite (`--phase 4` alone passes): a worker is
still writing the shared `blocks32.jpg` fixture while these tests open it.

### T16.47

```
  FAIL  T16.47   the preloaded media file is still decoding
```

Seen once in a release run of the whole suite (the run right after it passes): the
preload decode is still running when the test looks at the slot.

### T16.45

```
  FAIL  T16.45   1 ended decodes still hold a worker
```

Seen once in a release run of the whole suite (`--phase 16` alone passes): a loader
thread that finished its decode has not released its worker when the count is read.

### T16.39

```
  FAIL  T16.39   the media pane holds no picture
```

Seen once in a release run of the whole suite (`--only T16.39` passes in both modes):
the description handed to the media side reaches the pane before the composite clears
it, so the pixels the test reads are still the ones the pane kept.

## Budget issues

These tests are often seen with the `TIME ... budget exceeded on all 3 attempts` line. Report here and move on.

The pump waits in T8.4, T8.5 and T8.79 (`the playback pump did not settle`, and the frame
counts read right after it) expire only inside an attempt that already ran past the
budget: the host is down-clocked, not the code.

Whole phase 42 (GPU media rendering) and T15.55 take this form in a release run
of the full suite at 16 threads; `--phase 42` alone passes every one of them.

T15.51 (`eight resizes of the All settings page took N ms`) and T42.11 (`the item
that left the screen kept 2 textures behind`) fail only in the same full-suite run:
both pass with `--only T15.51,T42.11`.

- T5.8
- T5.9
- T5.14
- T5.15
- T7.11
- T7.45
- T7.47
- T11.20
- T11.21
- T11.38
- T12.3
- T37.3
- T37.5
- T37.7
- T37.8
- T13.32
- T13.36
- T14.7
- T7.58
- T7.67
- T7.68
- T7.69
- T7.72
- T7.73
- T7.74
- T7.75
- T7.77
- T7.78
- T11.28
- T11.34
- T11.35
- T42.11
- T42.12
- T42.18
- T42.47
- T42.23
- T42.25
- T42.27
- T42.28
- T42.29
- T42.30
- T42.31
- T42.32
- T42.35
- T42.36
- T42.41
- T13.19
- T16.10
- T26.15, T26.16, T26.17, T37.1, T37.2, T37.4, T37.5, T37.6

The JPEG XL fixtures are encoded by libjxl, so the test that first writes one of
them spends the encoder's warm-up inside its own attempt.
