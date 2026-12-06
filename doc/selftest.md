# Self-test catalogue

Every test ID, grouped by phase. IDs are never removed; the notes at
the bottom state what each one asserts.

Run the whole suite with `test.bat` (debug build: `test.bat --debug`).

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
| 7 | T7.1 – T7.66 | the control bar, keyboard/mouse dispatch, the right-click menu, its command glyphs, the pad gestures and the configurable trigger bindings |
| 8 | T8.1 – T8.77 | GIF, APNG and icon parsing and playback: geometry, frame and loop counts, frame order and delays, compositing, disposal, blending, transparency, interlacing, local palettes, GIF87a, malformed chunks, cancellation, streaming, the clock, seek bar, residency, non-seekable handles, forever-delay icon frames |
| 9 | T9.1 – T9.9 | SVG: nanosvg parsing, the raster a paint asks for, zoom geometry of the raster, one scratch buffer per item, viewBox scaling, malformed files, wheel zoom, a window with no media area, the zoom cap the rasterizer imposes |
| 10 | T10.1 – T10.20 | the Explorer view-order: pattern filtering, lazy growth and resolved flags, the closed order, deleted siblings, loop boundaries, "Show in Explorer", the enumeration thread's exit, neighbours while the order grows, a closed window stopping the enumeration, two orders being independent objects; and the seed files: reading, writing, the file name, the `--vo-seed` and `--verbose` arguments, the session-end restart and the config saved with it |
| 11 | T11.1 – T11.35 | the text pane: it appears for a `.txt` media and covers the media area, line endings and encodings decode into one document, a focused pane keeps the keystrokes it consumes, the pane is unloaded when the media stops being text, navigation across a text item, a `.txt` that is not text, empty text and a resize, documents that contain NUL bytes, keys the pane does not consume reach the bindings, mouse buttons over the pane run the gestures; the split-screen unit: pairing, the five layouts plus `none`, the draggable separator, one navigation step per pair, wrapping, scrolling, the growing number margin, the caret line, invalid UTF-8, zoom inside the media pane, a media press that frees the pane's focus, the separator's resize cursor, the description decoded before the media, `split-text-pattern`, a `.md` read as text; pane objects: two panes coexist with their own windows, documents, positions and notifications, and Scintilla's window class exists exactly while a pane is alive; backdrops: a decoding side keeps the pane it replaced, its "Loading..." text survives a pan and ends with the decode, and a unit without side B has no text pane |

## Assertion notes

- **T2.5** measures the geometry of the *leftmost* control of the band: the band
  holds Prev, Next and Fullscreen, and the window is 1200x600, wide enough for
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
  `test_textview_paint()`, because Scintilla computes them while drawing.

## Known flaky tests (will be fixed once )

If I see one of these fail, I must IMMEDIATELY edit this file to document any
sporadic failure.  Every one of them reads a state an asynchronous step writes:
the decode thread, the view order or Scintilla. The assertion itself is sound;
the moment it is checked is the problem.

Every documented failure should look like this:

```md
### T5.12

\```
  FAIL  T5.12    the screen shows 
  FAIL  T5.12    ink spans 323..475, 268..331; the media on screen occupies 0..-1, 0..-1
  FAIL  T5.12    the nudged frame differs from a forced composite
\```

The capture runs while the navigation's pipeline is still being built: the shown
path is empty and the media rect is empty (`0..-1`), so the "Loading..." ink is
measured against nothing.
```

### T5.12

```
  FAIL  T5.12    the screen shows 
  FAIL  T5.12    ink spans 323..475, 268..331; the media on screen occupies 0..-1, 0..-1
  FAIL  T5.12    the nudged frame differs from a forced composite
```

The capture runs while the navigation's pipeline is still being built: the shown
path is empty and the media rect is empty (`0..-1`), so the "Loading..." ink is
measured against nothing.

### T7.21

```
  FAIL  T7.21    the animation did not open
  FAIL  T7.21    showing the same item again reset the playing state to playing
```

The playback object is created by the decode thread; the assertion asks for it
before that stage has been harvested.

### T11.11

```
  FAIL  T11.11   a key the pane did not consume never reached the application
```

The key is sent straight to the pane's window; the forwarding of a key Scintilla
does not consume reaches the bindings later than the assertion reads the counter.

### T11.22

```
  FAIL  T11.22   the caret moved up to line 0
  FAIL  T11.22   the caret is in column 4, not 1
  FAIL  T11.22   End left the caret in column 0
```

The caret keys are answered against the wrapped document, which Scintilla builds
while painting; the keys arrive before the layout that the assertion expects.
