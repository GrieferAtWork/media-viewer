# Self-test catalogue

Every test ID, grouped by phase. IDs are never removed; the notes at
the bottom state what each one asserts.

Run the whole suite with `test.bat` (debug binary by default; `test.bat --release`
tests the optimized build).

| Phase | IDs | What they cover |
|---|---|---|
| 0 | T0.1 – T0.9, T0.26 | the harness itself: negative probe, window/capture, config seam, fixtures, determinism, time budget, input injection, clock and stubs, clocks that count separately, dynamic buffers |
| 0 | T0.10 – T0.25 | the utility layer (`src/app/util.c`): buffers, raw heap blocks, string duplication and UTF-8/wide conversion, formatted allocation, path helpers, module directory, absolute paths, the temp path, file write/read, `file_open_read`, error slots, `dpi_scale`, the wide command line |
| 1 | T1.1 – T1.18 | config defaults, `.ini` parsing, clamping, warnings, bindings, derived rules over a whole file, remembered geometry, window recreation without leaks, config locking |
| 2 | T2.1 – T2.18 | window shell: client size, background, flicker-free commit, fullscreen, DPI scaling, bar visibility, status text, title bar (including across view-order steps), closed-window controls |
| 3 | T3.1 – T3.12 | format detection from headers and extensions (Netpbm, icons, cursors), view-order pattern filtering, loader routing, file names with non-ASCII characters |
| 4 | T4.1 – T4.30 | still-image decoders (bmp/jpeg/png/tga/ppm/pgm/psd), alpha and 16-bit, error reporting, decode lifecycle, cancellation, frame-0 ownership, overlays |
| 4.5 | T4.16 – T4.28 | the loader interface: open/load/first/next/seek/raster lifecycle, the thumbnail sink |
| 5 | T5.1 – T5.18 | asynchronous loading: previews, the "Loading..." overlay and its shadow ink, a pane keeping the media it replaced while its own file decodes, decodes abandoned by navigation, the title naming the shown item, fifty navigations, two `LoaderThread` objects decoding independently, a parked worker retiring when no claim arrives within `loader-thread-worker-timeout-ms` and being claimed by the next load inside it |
| 6 | T6.1 – T6.43 | zoom/pan as exact rationals, the resampling kernels, per-kind scale configs, checkerboard, refinement passes, capture/pan behaviour, one view object per caller |
| 7 | T7.1 – T7.66 | the control bar, keyboard/mouse dispatch, the right-click menu, its command glyphs, the pad gestures, the configurable trigger bindings and the direction the pan commands move the media with `pan-invert` |
| 8 | T8.1 – T8.77 | GIF, APNG and icon parsing and playback: geometry, frame and loop counts, frame order and delays, compositing, disposal, blending, transparency, interlacing, local palettes, GIF87a, malformed chunks, cancellation, streaming, the clock, seek bar, residency, non-seekable handles, forever-delay icon frames |
| 9 | T9.1 – T9.9 | SVG: nanosvg parsing, the raster a paint asks for, zoom geometry of the raster, one scratch buffer per item, viewBox scaling, malformed files, wheel zoom, a window with no media area, the zoom cap the rasterizer imposes |
| 10 | T10.1 – T10.20 | the Explorer view-order: pattern filtering, lazy growth and resolved flags, the closed order, deleted siblings, loop boundaries, "Show in Explorer", the enumeration thread's exit, neighbours while the order grows, a closed window stopping the enumeration, two orders being independent objects; and the seed files: reading, writing, the file name, the `--vo-seed` and `--verbose` arguments, the session-end restart and the config saved with it |
| 11 | T11.1 – T11.35 | the text pane: it appears for a `.txt` media and covers the media area, line endings and encodings decode into one document, a focused pane keeps the keystrokes it consumes, the pane is unloaded when the media stops being text, navigation across a text item, a `.txt` that is not text, empty text and a resize, documents that contain NUL bytes, keys the pane does not consume reach the bindings, mouse buttons over the pane run the gestures; the split-screen unit: pairing, the five layouts plus `none`, the draggable separator, one navigation step per pair, wrapping, scrolling, the growing number margin, the caret line, invalid UTF-8, zoom inside the media pane, a media press that frees the pane's focus, the separator's resize cursor, the description decoded before the media, `split-text-pattern`, a `.md` read as text; pane objects: two panes coexist with their own windows, documents, positions and notifications, and Scintilla's window class exists exactly while a pane is alive; backdrops: a decoding side keeps the pane it replaced, its "Loading..." text survives a pan and ends with the decode, and a unit without side B has no text pane |
| 12 | T12.1 – T12.28 | the change watch: a rewritten file reloading the unit on screen, one live watch per watched directory holding the media file and its directory, navigation arming the watch of the new file's directory, a directory keeping its watch and its thread when only the file changes while a new directory gets its own, a watch ending with its last registration, `watch-changes` off arming nothing, a deleted file moving the cursor to the next live entry, zoom and pan surviving the automatic reload, a named pipe engaging no watch; the clipboard reference: a still image as a quoted path, animated media with the frame's time (`:45s`, `:1m10s`), a text file's caret line only while its pane is focused, a selection as `:line:column-line:column`, a split pair as `"<media>, <text>"`, the menu entry with its own glyph and its `ctrl+shift+c` trigger; "Move to trash": the yes/no popup, a refused answer changing nothing, a single file and a media pair handed to the Bin, entries marked deleted being skipped by navigation, the empty order showing the placeholder, the menu entry, its glyph and the `delete` trigger; "Reload": the "Retry" control on the row beside "Open Externally", a click re-reading the file that failed, media that decoded reloading to the same pixels, a file replaced on disk being picked up, the menu entry with its own glyph greyed when nothing is on screen, `f5` and `ctrl+r`, and a split unit reloading as a whole |

## Assertion notes

- **T2.5** measures the geometry of the *leftmost* control of the band: the band
  holds Prev, Next and Fullscreen, and the test window is 1200x600, wide enough for
  every control to keep its configured width.
- **T2.5 / T7.17** both rely on the layout rule in `doc/rendering.md`: buttons are
  shrunk to fit a narrow band, never below 24 logical px, and controls are dropped
  from the end of the band only when even the minimum width cannot hold them.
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

- **T12.1 – T12.9** wait for the watch with `watch_manager_wait_reload()`, an event
  wait with a timeout, never a delay; the negative case (T12.4) waits 300 ms for a
  notification that must not arrive. A notification reaches the window as
  `WM_CHANGE_WATCH`, so it takes effect when the test pumps messages
  (`test_input_pump`).

## Known flaky tests

If I see one of these fail, I must IMMEDIATELY edit this file to document any
sporadic failure. The ONLY reason a test can be flaky, is due to something
happening asynchronously at the wrong time. Debug this by figuring out the
asynchronous paths triggered, and adding debug printf-s as well as sleep()s at
strategic positions until the test starts failing consistently. Then fix it.
NEVER try to brute-force a flaky test into failing by running it in a loop.
If encountered, fix in a separate commit once all other work is finished.

Every documented failure should look like this:

```md
### T<id>

\```
  FAIL  T<id>    <the assertion, as the test states it>
\```

<which asynchronous step(s) might still be running at the moment the test looks>
```

When writing one such report, I should NOT overanalyse the issue or get distraced.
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
