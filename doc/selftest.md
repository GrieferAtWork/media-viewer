# Self-test catalogue

Every test ID, grouped by phase. IDs are never removed; the notes at
the bottom state what each one asserts.

Run the whole suite with `test.bat` (debug binary by default; `test.bat --release`
tests the optimized build).

| Phase | IDs | Covers |
|---|---|---|
| 0 | T0.1 – T0.9 | harness |
| 0 | T0.10 – T0.30 | util, command-line parsing |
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

### T8.4

```
  FAIL  T8.4     the playback pump did not settle
```

The pump thread gets no worker time while the rest of the suite runs, so the wait on
its quiet event expires. Seen in a full `--release` run; passing alone.

### T8.5

```
  FAIL  T8.5     the playback pump did not settle
  FAIL  T8.5     a full load accounts for 1 resident frames
  FAIL  T8.5     a full load of four frames holds 2 pixel buffers
  FAIL  T8.5     100 advances of a full load hold 2 pixel buffers
```

The frame cache is read straight after the tick loop: the pump on the loader thread
has not consumed every boundary the test posted. Seen in a full `--release` run.

### T12.8

```
  FAIL  T12.8    1 watches are live for two directories, expected 2
  FAIL  T12.8    1 files are registered in one directory, expected 2
```

The watch thread for the sub-directory registers after the test counts the manager's
watches. Passing alone.

### T13.36

```
  FAIL  T13.36   the reopened pane starts at line 0, not 120
  FAIL  T13.36   the caret came back on line 200, not 120
```

The reopened text pane is read before its decode and the stored position have been
applied. Seen in a full `--release` run; passing alone.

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
