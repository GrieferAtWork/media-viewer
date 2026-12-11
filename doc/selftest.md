# Self-test catalogue

Every test ID, grouped by phase. IDs are never removed; the notes at
the bottom state what each one asserts.

Run the whole suite with `test.bat` (debug binary by default; `test.bat --release`
tests the optimized build).

| Phase | IDs | Covers |
|---|---|---|
| 0 | T0.1 – T0.9 | harness |
| 0 | T0.10 – T0.28 | util, command-line parsing |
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
| 16 | T16.1 – T16.30 | preload cache: the slots around the cursor, the thread cap, cached decodes staying silent |
| 17 | T17.1 – T17.25 | cursors, animated cursors |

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

### T11.35

```
  FAIL  T11.35   the decode never armed the overlay
```

The test waits for the "Loading..." overlay of an 8000x2000 `huge.ppm` decode.
The overlay arms once the decode is still in flight past `LOADER_OVERLAY_MS` (10
ms); the decode is only checked for that at the decode loop's cancel callbacks,
so a release build that walks the pixels fast enough can reach the end of the
file before the first check after the 10 ms mark, and the wait times out.

### T11.28

```
  FAIL  T11.28   the media finished before its description was read
```

The test asks for a media whose loader is still running when the description text
is expected. In a release build the media decode and the description read both run
on helper threads, so the decode can finish before the description thread has been
scheduled, and the loader check finds nothing running.

### T15.55, T15.56

```
  FAIL  T15.55   budget exceeded on all 3 attempts: 1504 ms, 1160 ms, 1071 ms (limit 1000 ms)
```

These three walk every control of the page and type into it; each keystroke runs a
layout pass. A busy machine pushes the whole pass past the 1000 ms budget even after
the retries. Re-running the phase on an idle machine passes them.

### T13.19, T15.1 – T15.4, T15.19, T15.20, T15.21, T15.66, T15.74, T15.75

```
  FAIL  T15.19   budget exceeded on all 3 attempts: 2152 ms, 2077 ms, 2071 ms (limit 1000 ms)
```

Same cause as above: the whole suite runs back-to-back, so the settings window's
layout/repaint work — or the video decode of T13.19 — overlaps with the tail of
the previous test and the pass runs past the budget. Each of these passes in
isolation (under 400 ms).

### T15.67

```
  FAIL  T15.67   the settings window is still open after Save
```

Over the same budget overrun: the test clicks Save and immediately looks for the
closed window, so a slow repaint/close pass leaves the window alive when the check
runs. Passing alone, it closes normally.
