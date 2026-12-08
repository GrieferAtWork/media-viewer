# Self-test catalogue

Every test ID, grouped by phase. IDs are never removed; the notes at
the bottom state what each one asserts.

Run the whole suite with `test.bat` (debug binary by default; `test.bat --release`
tests the optimized build).

| Phase | IDs | What they cover |
|---|---|---|
| 0 | T0.1 – T0.9 | the harness: negative probe, window/capture, config seam, fixtures, determinism, time budget, input injection, stubbed side effects, dynamic buffers |
| 0 | T0.10 – T0.27 | `src/app/util.c`: buffers, raw heap blocks, string duplication, UTF-8/wide conversion, formatted allocation, path helpers, module directory, exe name and its sidecar path, absolute paths, temp path, file write/read, `file_open_read`, error slots, `dpi_scale`, wide command line, `win_error_text` |
| 1 | T1.1 – T1.21 | config defaults, `.ini` parsing, clamping, warnings, bindings, derived rules over a whole file, remembered geometry (origin, size, maximized state, the restored rectangle behind a maximized/minimized window), window recreation without leaks, config locking, the exe-named default `.ini` |
| 2 | T2.1 – T2.18 | window shell: client size, background, flicker-free commit, fullscreen, DPI scaling, bar visibility, status text, title bar, closed-window controls |
| 3 | T3.1 – T3.12 | header/extension detection, view-order pattern filtering, loader routing, non-ASCII file names |
| 4 | T4.1 – T4.30 | still-image decoders (bmp/jpeg/png/tga/ppm/pgm/psd), alpha and 16-bit, error reporting, lifecycle, cancellation, frame-0 ownership, overlays |
| 4.5 | T4.16 – T4.28 | the loader interface: open/load/first/next/seek/raster lifecycle, the thumbnail sink |
| 5 | T5.1 – T5.20 | async loading: previews, the "Loading..." overlay (centred on a preview of the item still decoding) and its shadow ink, a pane keeping the media it replaced, decodes abandoned by navigation, title naming the shown item, fifty navigations, two independent `LoaderThread` objects, a parked worker retiring after `loader-thread-worker-timeout-ms` and being claimed by the next load, a preview displayed at the resolution of the media it previews, the overlay's glyph and shadow ink sitting on that preview until the picture arrives |
| 6 | T6.1 – T6.45 | zoom/pan rationals, resampling kernels, per-kind scale configs, checkerboard, refinement passes, capture/pan, one view object per caller, the default zoom of each media class, the four-way pointer of a media drag |
| 7 | T7.1 – T7.97 | control bar, keyboard/mouse dispatch, right-click menu (the `menu-items` layout: order, separators, sub-menus - a header with a sub-menu runs nothing itself and repeats its command as the first entry inside - , label-only entries, `?` entries left out, bad layouts refused), command glyphs (the seek pair points the way the run jumps), the lettering of the time label, pad gestures, trigger bindings, the About window, `pan-invert`, the middle-button zoom hold (vertical pointer movement, its pointer shape, a press inside the band), the time label beside the seek bar (which media carry it, what it reads, and the click that flips current/remaining), the volume bar's `volume-slider-max-width` ceiling and its absence for media without audio, the `j`/`l` seek keys stepping an animation by `seek-step-seconds` and Explorer answering `u`, the four zoom-rule commands and the glyph the zoom button shows for the rule in effect (a custom level letters its number beside the custom glyph), the menu's zoom-rule entries (each sets its rule, the one in effect carries the tinted square behind its glyph), the menu's fullscreen pair (only the one the window can use is offered) and the binding column its entries carry (its width grows with the triggers and with the room a sub-menu entry keeps for its arrow), the `apps` key opening the menu |
| 8 | T8.1 – T8.79 | GIF, APNG and icons: geometry, frame/loop counts, order and delays, compositing, disposal, blending, transparency, interlacing, local palettes, GIF87a, malformed chunks, cancellation, streaming, frame boundaries, seek bar, residency, non-seekable handles, forever-delay icon frames, a frame composite painting nothing beside the media rect, a pan painting it again, a frame step of a paused animation reaching the screen and a frame step pausing a playing animation |
| 9 | T9.1 – T9.9 | SVG: nanosvg parsing, the per-paint raster and its geometry, one scratch buffer per item, viewBox scaling, malformed files, wheel zoom, a window with no media area, the rasterizer zoom cap |
| 10 | T10.1 – T10.21 | Explorer view-order: pattern filtering, lazy growth and resolved flags, the closed order, deleted siblings, loop boundaries, "Show in Explorer", restoring a minimized view, the enumeration thread's exit, neighbours while the order grows, a closed window stopping enumeration, two independent orders; seed files: reading, writing, naming, `--vo-seed`/`--verbose`, the session-end restart and the config saved with it |
| 11 | T11.1 – T11.39 | text pane: appears for `.txt` and covers the media area, line endings/encodings decode to one document, a focused pane keeps the keystrokes it consumes, unloading when media stops being text, navigation across a text item, a `.txt` that isn't text, empty text and resize, NUL bytes, unconsumed keys reaching bindings, mouse buttons over the pane; split unit: pairing, five layouts plus `none`, separator drag, the double-click that sets the separator to the media's shape in every layout, the two separator limits and the one-pixel grab guard, one navigation step per pair, wrapping, scrolling, growing number margin, caret line, invalid UTF-8, zoom inside the media pane, a media press freeing pane focus, separator resize cursor (held over the whole drag), description decoded before media, `split-text-pattern`, `.md` as text; pane objects: two panes coexist with own windows/documents/positions/notifications, Scintilla's window class exists exactly while a pane is alive; backdrops: a decoding side keeps the pane it replaced, its "Loading..." text survives a pan and ends with the decode, a unit without side B has no text pane, a video with no cached picture plays behind the backdrop holding its pane - the frame boundary belongs to the video, and its first harvested frame takes the pane |
| 12 | T12.1 – T12.30 | change watch: a rewritten file reloading the unit, one live watch per directory holding the media file and the directory, navigation arming the new file's watch, a directory keeping its watch/thread when only the file changes, a watch ending with its last registration, `watch-changes` off, a deleted file moving the cursor to the next live entry, zoom and pan surviving a reload, a named pipe engaging nothing; clipboard reference: still image as quoted path, animated media with frame time (`:45s`, `:1m10s`), a video's playback position (`:0s`, `:45s`, `:1m0s`, and after a tick), a video whose decoder failed carrying no position, a text file's caret line only while focused, selection as `:line:column-line:column`, a split pair as `"<media>, <text>"`, the menu entry with its glyph and `ctrl+shift+c`; trash: the yes/no popup, a refused answer changing nothing, a single file and a pair handed to the Bin, deleted entries skipped by navigation, the empty order's placeholder, the menu entry, its glyph and the `delete` trigger; reload: the "Retry" control beside "Open Externally", a click re-reading a failed file, decoded media reloading to the same pixels, a file replaced on disk being picked up, the menu entry greyed when nothing is on screen, `f5` and `ctrl+r`, a split unit reloading as a whole |
| 13 | T13.1 – T13.26, T13.30 – T13.37 | video through FFmpeg: the dlls are bound only when a video is opened, decoded frames carry the fixture's colours, seeking lands on the expected frame, the PCM matches the fixture and the volume scales it exactly, looping returns to frame 0 (and without it playback stops), the looped run is decoded before the wrap and its sound carries through it without a gap, the frame and PCM buffers stay inside the lookahead, an undecodable container reports FFmpeg's own error, a video without audio takes no audio path and has no volume control, pausing stops the frames, the band and the area around a video rect keep their paint until the view, the area or one of the two colours changes, a frame panned above the top edge scales only the rows still behind the area, a hand-marked backdrop survives a frame and is painted away by a pan, a seek bar clicked past the 16-bit thumb field of its notification seeks to the position the control holds, the comma and period keys step a paused video one frame at a time and each stepped picture lands on the screen, a frame step of a playing video pauses it and the picture it landed on is the one painted, the volume control leaves the band when a sound-carrying video is replaced by media without audio and returns when one comes back, every container the format table routes to FFmpeg (webm, m4v, wmv, mpg, m2ts, ts, ogv, webp) opens and publishes its geometry, a video still being decoded keeps the picture it replaced under its "Loading..." text until its first frame is harvested, the `j`/`l` keys jump a paused video by `seek-step-seconds` clamped to the ends of the run, a video whose FFmpeg module has been moved aside reports the module `LoadLibrary` could not find under the file's name, and the position is pulled to the sink's audio clock when it is more than half a frame away from it - inside half a frame nothing moves, and a seek restarts that clock at the target, a video paired with its description keeps its sound, its volume control and its loop, and the audio engine accepts a UI thread whose COM apartment a text pane opened; position store: a playback offset and a reading position round-trip, one row per file however it is spelled, every migration recorded exactly once, a file that is not a database and a database with a migration this build does not know are both rebuilt, the two switches gate what is written, a video resumes at the offset it stopped at, an animation resumes at the frame it stopped on, a text pane resumes at its caret line and top line |

| 15 | T15.1 – T15.53 | the settings window: the "All settings" page carries one control for every key in the config table and its sorted name list matches the table, every key sits on its own tab and nowhere else, Apply commits the staged copy and repaints the main window, Cancel discards it, a rejected value keeps the previous one and reports a warning, an out-of-range number clamps with a warning, the derived bar height follows the button height and padding, Apply + Save writes the .ini and reloading reproduces it, a changed window position is written, `remember-position = false` drops the remembered placement, binding triggers are chips a click removes, the All settings page scrolls and filters, and captured pixels show the tab labels inside the window, the row labels, framed colour swatches matching the staged colour, and the footer status line and button faces, and a click on a tab in the strip selects it and rebuilds the page. Widgets: each kind gets its widget, a checkbox click stages its value and a checkbox keeps showing the stage, a dropdown offers every enum value and stages the picked one and its dropped list is tall enough for all of them, number edits take digits and clamp, float and colour edits stage their text, layout edits are multiline, chips follow the triggers, revert and reset restore the opened value and the default, the footer buttons track the pending count, the filter box exists only on "All settings", and a checkbox is the system control: its face differs from the page and its checked and unchecked pictures differ. Scrolling: the scrollbar appears only when the page overflows and spans the panel, line/page/thumb requests move the rows and the thumb, a filtered page that fits has no scrollbar, and nothing is drawn between the tab strip and the page, and a height-only resize keeps the strip band tight around the tab rows, and after Apply every control and the tab strip still carry the dialog's own fonts, and controls scrolled out of the page keep the height the layout gave them and are clipped by the page window instead of being painted over the strip or the footer, and a control placed outside the page window is not drawn at all, and the page window's scroll range/page/position match the content height, page height and scroll offset so the thumb is as tall as the visible page and grows with it, and a thumb drag lands the page at every position the scroll bar reports while its thumb follows it, and the page window has a single vertical scroll bar flush with the window's right edge, painted over its whole height, and a section heading is lettered bold at the panel padding while the options under it start one `SET_INDENT` further in, and the mouse wheel moves the page by a row per notch in the direction of the rotation, clamped at the end of the page and inert on a page that fits, and a revert or reset glyph shows the lifted face while it can be used and the band face with half-strength ink while it cannot, and a key keeps only the warnings of its latest attempt so accepting a value clears the ones its key had, and a warning line is painted in the status band without moving the panel or its rows, and the page is a child window of the dialog that holds its controls and owns the standard vertical scroll bar, and a layout with nothing changed leaves every control at the rectangle it already had, and eight resizes of the "All settings" page together stay well inside the test budget, and a height-only resize leaves every page control at the rectangle it already had |

## Assertion notes

- **T2.5** measures the geometry of the *leftmost* control of the band: the band
  holds Prev, Next and Fullscreen, and the test window is 1200x600, wide enough for
  every control to keep its configured width.
- **T2.5 / T7.17** both rely on the layout rule in `doc/rendering.md`: buttons are
  shrunk to fit a narrow band, never below 24 logical px, and controls are dropped
  from the end of the band only when even the minimum width cannot hold them. The
  Time label is not shrunk: it takes the width of its text plus 6 logical px on each
  side. The volume bar never exceeds `volume-slider-max-width` logical px (T7.83);
  the seek bar absorbs the width that frees up, and a media without audio brings no
  volume bar at all (T7.84).
- **T7.88 – T7.91** read the zoom button's face through `test_ui_bar_zoom_boxes`: the
  glyph is the one of the rule the media on screen is under, a custom level letters
  its number to the right of the custom glyph - without a percent sign, the glyph
  already is one - and a button too narrow for both drops the text. Auto-fit is Fit
  capped at `1/1`.
- **T11.1 – T11.32** assert the pane through its window and through Scintilla
  messages. The main window carries `WS_CLIPCHILDREN`, so a frame captured by
  `test_frame_capture` never contains the pane's pixels: a layout test reads the
  pane's geometry from its `HWND` (`GetWindowRect` converted to client
  coordinates) and checks that the pane's area of the frame is the display
  background. Wrap counts (`test_textview_display_lines`) are only valid after
  `test_textview_paint()`, because Scintilla computes them while drawing. The
  pane's key map reads the modifier state of a physical keyboard (`GetKeyState`),
  so caret navigation is driven with the pane's own commands
  (`test_textview_send_command`) instead of injected keystrokes.

- **T6.44** reads the mode a freshly loaded item's view holds: it waits for the
  decode to come to rest with `test_media_wait_loaded`, so the class the loader
  settled (kind plus frame count) is already recorded when the mode is read. The
  video case opens `video10.mkv` through FFmpeg.

- **T12.1 – T12.9** wait for the watch with `watch_manager_wait_reload()`, an event
  wait with a timeout, never a delay; the negative case (T12.4) waits 300 ms for a
  notification that must not arrive. A notification reaches the window as
  `WM_CHANGE_WATCH`, so it takes effect when the test pumps messages
  (`test_input_pump`).

- **T12.30** opens `broken.mkv`, whose cut-off MKV header makes FFmpeg report
  damage. `test_ffmpeg_capture_logs` holds those messages so the test compares them
  line by line instead of letting them reach the console:
  `Truncating packet of size 13 to 7`, `Duplicate element`,
  `Truncating packet of size 74 to 38`, in that order, and nothing else.

- **T13.1 – T13.12, T13.14, T13.15, T13.19, T13.20** drive the decoder with event waits only: `test_video_wait_terminal`
  waits for the item's loader thread to come to rest (`loader_wait_idle`),
  `test_video_wait_seek` on `_frames_ready` until the frame a seek queued is either in
  the ring or the picture the screen holds (`_shown_ms`).
  Playback advances frame by frame through `video_tick`, so no test depends on wall-clock
  time; `test_video_wait_lookahead` blocks until the lookahead around the position is full.
  The audio assertions read the stub sink, which records every submitted sample
  (`test_audio_sample_at`); the loader's first harvest already opens that sink, so a
  volume test sets the volume and then seeks to 0, which flushes it. The stub sink has no
  device, so its clock is the playback time: it starts at 0 when the sink opens or is
  flushed and is stepped by every `video_tick`; `test_video_audio_clock_ms` sets it to a
  value of the test's own, which is how the frame/audio sync is exercised. The control band
  needs a wide window (900x400) before the volume slot can appear.
  `test_ffmpeg_capture_logs` redirects FFmpeg's log callback into a buffer so a test can
  assert its error text; outside the capture the log goes to stdout as usual.
  `ffmpeg_shutdown()` is only called after the test's media item is destroyed: unloading
  the modules while a decoder is still open would leave FFmpeg's own objects pointing
  into freed code.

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
  FAIL  T11.35   budget exceeded: 2170 ms > 1000 ms
```

The test waits for the "Loading..." overlay of an 8000x2000 `huge.ppm` decode.
The overlay arms once the decode is still in flight past `LOADER_OVERLAY_MS` (10
ms); the decode is only checked for that at the decode loop's cancel callbacks,
so a release build that walks the pixels fast enough can reach the end of the
file before the first check after the 10 ms mark, and the wait times out.

### T7.74

```
  FAIL  T7.74    budget exceeded: 1322 ms > 1000 ms
```

Two About windows opened and closed in sequence: the wall-clock of the GDI window
creation and the message pumping around it. Alone, or in phase 7, it runs in ~100
ms; in a full suite run the surrounding UI tests and the machine's load push it
past the 1 s budget. T7.11 and T7.77 have tripped the same way.

### T7.47

```
  FAIL  T7.47    budget exceeded: 1009 ms > 1000 ms
```

Menu entries are opened and read for several media kinds in one pass; the menu
windows and their font setup take the time. Barely over the budget in a full suite
run, comfortably under it in a phase-7-only run.

### T13.19

```
  FAIL  T13.19   budget exceeded: 2488 ms > 1000 ms
```

The test waits for a decoding video's first frame after the picture it replaced.
The FFmpeg decode and the loader-thread handoff are both inside the budget; a cold
decode of the fixture in a full run takes longer than the 1 s allowance.

### T15.42

```
  FAIL  T15.42   budget exceeded: 1331 ms > 1000 ms
```

The drag test reads the scroll bar's range and thumb geometry at every step. Under a
full suite run the surrounding UI tests and the machine's load push it past the 1 s
budget; a phase-15-only run finishes in well under half a second.

### T15.32, T15.33, T15.36, T15.38, T15.43, T15.45

```
  FAIL  T15.32   budget exceeded: 1026 ms > 1000 ms
  FAIL  T15.33   budget exceeded: 3103 ms > 1000 ms
  FAIL  T15.36   budget exceeded: 1128 ms > 1000 ms
  FAIL  T15.38   budget exceeded: 1088 ms > 1000 ms
  FAIL  T15.43   budget exceeded: 1035 ms > 1000 ms
  FAIL  T15.45   budget exceeded: 1222 ms > 1000 ms
```

Each of these opens the settings dialog, rebuilds the page and captures the window.
A full suite run carries the load of the preceding phases, so the same tests pass in
well under the budget when phase 15 runs on its own (T15.32 162 ms, T15.33 399 ms).
