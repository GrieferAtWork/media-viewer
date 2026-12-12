# Self-test catalogue

Every test ID, grouped by phase. IDs are never removed; the notes at
the bottom state what each one asserts.

Run the whole suite with `test.bat` (debug binary by default; `test.bat --release`
tests the optimized build).

| Phase | IDs | Covers |
|---|---|---|
| 0 | T0.1 – T0.9 | harness |
| 0 | T0.10 – T0.29 | util, command-line parsing |
| 1 | T1.1 – T1.21 | config, window geometry |
| 2 | T2.1 – T2.26 | window shell, dropped files |
| 3 | T3.1 – T3.12 | format detection |
| 4 | T4.1 – T4.30 | still-image decoders, decode lifecycle |
| 4.5 | T4.16 – T4.28 | loader interface |
| 5 | T5.1 – T5.20 | async loading, loader threads |
| 6 | T6.1 – T6.45 | zoom/pan, resampling |
| 7 | T7.1 – T7.97 | control bar, input dispatch, menu, zoom rules, glyphs/labels |
| 8 | T8.1 – T8.79 | animation decoding, streaming, on-screen playback |
| 9 | T9.1 – T9.9 | SVG |
| 10 | T10.1 – T10.21 | view-order loading, Explorer integration, seed files |
| 11 | T11.1 – T11.39 | text pane, split unit, panes, backdrops |
| 12 | T12.1 – T12.30 | change watch, clipboard reference, trash, reload |
| 13 | T13.1 – T13.26, T13.30 – T13.37 | FFmpeg video, position store |
| 14 | T14.1 – T14.13 | rename popup, pair rename, Explorer stub |
| 15 | T15.1 – T15.67 | settings window, widgets, scrolling |
| 16 | T16.1 – T16.41 | preload cache: the slots around the cursor, the thread cap, cached decodes staying silent |
| 17 | T17.1 – T17.25 | cursors, animated cursors |

## Waiting for asynchronous work

A test that looks at what a loader produced waits for the loader to come to rest on
its state event (`loader_wait_idle`, `test_render_wait_idle`, `test_split_wait_cached`)
and then harvests the published stages on the UI thread (`render_apply_stages` or
`render_poll`) before asserting: a stage sitting in the loader's ring is not yet on
the pipeline. `settle_unit(win, ms)` (`src/app/tests/test_phase16_helpers.h`) does
both for a navigation.

## Files a test writes

A test never writes into a prepared fixture: files it creates, rewrites or deletes
live in `build\selftest\media\private-<test id>-<thread id>` (`test_private_*` and
`test_write_*`, `src/app/tests/test_core.h`). `test_private_clean()` deletes every
`private-*` directory left by an earlier run before the first test starts. Watch tests keep the watched files
there as well, since a watch covers one directory. `doc/media-fixtures.md` lists the
helpers. Failure images (`build\selftest\fail-T<id>.png`) are review artifacts and
stay in `build\selftest`.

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

### T5.19

```
  FAIL  T5.19    479955 pixels are inked; the preview covers 800x600
```

The preview's displayed rect comes out a hair short of the media area on a loaded
machine, so a few background pixels stay uninked. Re-running the phase passes.

### T15.67

```
  FAIL  T15.67   the settings window is still open after Save
```

Over the same budget overrun: the test clicks Save and immediately looks for the
closed window, so a slow repaint/close pass leaves the window alive when the check
runs. Passing alone, it closes normally.

### T12.8

```
  FAIL  T12.8    1 watches are live for two directories, expected 2
  FAIL  T12.8    1 files are registered in one directory, expected 2
```

The watch threads start late under load, so one directory is not yet registered when
the count is read. Passing alone, both watches are live.

### T10.17

```
  FAIL  T10.17   the loaded media was not applied
```

The seed order is read on the view-order thread; under load the apply lands after
the test's wait. Passing alone, it applies immediately.

### T5.4

```
  FAIL  T5.4     the incoming media is pending before the screen is composited
```

The loader publishes its stage before the composited frame arrives, so the pending
state is already gone when the capture is read. Passing alone.

### T12.27

```
  FAIL  T12.27   f5 left the media at 0x0
  FAIL  T12.27   the unbound Reload entry could not be invoked
```

The reload re-decodes on a loader thread; under load the media object is not yet
back on the pipeline when the size is read. Passing alone, `f5` reloads normally.

### T5.2

```
  FAIL  T5.2     the decode never armed the overlay with a 0 ms delay
  FAIL  T5.2     the decode is loaded, so there is nothing in flight to overlay
  FAIL  T5.2     the overlay ink spans columns 0..799; the text box is 340..459
  FAIL  T5.2     the overlay ink spans rows 0..539; the text box is 258..281
```

The decode finishes inside the attempt's budget on a loaded machine, so the overlay is
already gone when the ink is read. Passing alone.

### T8.6

```
  FAIL  T8.6     the decode published no stage
```

The reader on the loader thread is ahead of the test's wait under load, so the stage
is past the "in flight" point when it is read. Passing alone.

## Budget issues

These tests are often seen with the `budget exceeded on all 3 attempts` failure. Report here and move on.

- T5.14
- T5.15
- T7.47
- T7.58
- T7.67
- T7.74
- T7.78
- T11.28
- T11.34
- T11.35
- T13.19
- T15.1
- T15.2
- T15.3
- T15.4
- T15.19
- T15.20
- T15.21
- T15.34
- T15.37
- T15.46
- T15.47
- T15.50
- T15.51
- T15.52
- T15.55
- T15.56
- T15.59
- T15.60
- T15.61
- T15.66
- T15.72
- T15.74
- T15.75
- T15.76
- T16.10
