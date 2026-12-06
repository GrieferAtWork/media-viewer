# Self-test catalogue

Every test ID, grouped by phase. IDs are never removed; the notes at
the bottom state what each one asserts.

Run the whole suite with `test.bat` (debug build: `test.bat --debug`).

| Phase | IDs | What they cover |
|---|---|---|
| 0 | T0.1 – T0.9, T0.26 | the harness itself: negative probe, window/capture, config seam, fixtures, determinism, time budget, input injection, clock and stubs, clocks that count separately, dynamic buffers |
| 0 | T0.10 – T0.25 | the utility layer (`src/app/util.c`): buffers, raw heap blocks, string duplication and UTF-8/wide conversion, formatted allocation, path helpers, module directory, absolute paths, the temp path, file write/read, `file_open_read`, error slots, `dpi_scale`, the wide command line |
| 1 | T1.1 – T1.18 | config defaults, `.ini` parsing, clamping, warnings, bindings, derived rules over a whole file, remembered geometry, window recreation without leaks, config locking |
| 2 | T2.1 – T2.17 | window shell: client size, background, flicker-free commit, fullscreen, DPI scaling, bar visibility, status text, title bar, closed-window controls |
| 3 | T3.1 – T3.12 | format detection from headers and extensions (Netpbm, icons, cursors), view-order pattern filtering, loader routing, file names with non-ASCII characters |
| 4 | T4.1 – T4.30 | still-image decoders (bmp/jpeg/png/tga/ppm/pgm/psd), alpha and 16-bit, error reporting, decode lifecycle, cancellation, frame-0 ownership, overlays |
| 4.5 | T4.16 – T4.28 | the loader interface: open/load/first/next/seek/raster lifecycle, the thumbnail sink |
| 5 | T5.1 – T5.18 | asynchronous loading: previews, the "Loading..." overlay and its shadow ink, a pane keeping the media it replaced while its own file decodes, decodes abandoned by navigation, the title naming the shown item, fifty navigations, two `LoaderThread` objects decoding independently, a parked worker retiring when no claim arrives within `loader-thread-worker-timeout-ms` and being claimed by the next load inside it |
| 6 | T6.1 – T6.42 | zoom/pan as exact rationals, the resampling kernels, per-kind scale configs, checkerboard, refinement passes, capture/pan behaviour, one view object per caller |
| 7 | T7.1 – T7.66 | the control bar, keyboard/mouse dispatch, the right-click menu, its command glyphs, the pad gestures and the configurable trigger bindings |
| 8 | T8.1 – T8.77 | GIF, APNG and icon parsing and playback: geometry, frame and loop counts, frame order and delays, compositing, disposal, blending, transparency, interlacing, local palettes, GIF87a, malformed chunks, cancellation, streaming, the clock, seek bar, residency, non-seekable handles, forever-delay icon frames |
| 9 | T9.1 – T9.9 | SVG: nanosvg parsing, the raster a paint asks for, zoom geometry of the raster, one scratch buffer per item, viewBox scaling, malformed files, wheel zoom, a window with no media area, the zoom cap the rasterizer imposes |
| 10 | T10.1 – T10.20 | the Explorer view-order: pattern filtering, lazy growth and resolved flags, the closed order, deleted siblings, loop boundaries, "Show in Explorer", the enumeration thread's exit, neighbours while the order grows, a closed window stopping the enumeration, two orders being independent objects; and the seed files: reading, writing, the file name, the `--vo-seed` and `--verbose` arguments, the session-end restart and the config saved with it |
| 11 | T11.1 – T11.35 | the text pane: it appears for a `.txt` media and covers the media area, line endings and encodings decode into one document, a focused pane keeps the keystrokes it consumes, the pane is unloaded when the media stops being text, navigation across a text item, a `.txt` that is not text, empty text and a resize, documents that contain NUL bytes, keys the pane does not consume reach the bindings, mouse buttons over the pane run the gestures; the split-screen unit: pairing, the five layouts plus `none`, the draggable separator, one navigation step per pair, wrapping, scrolling, the growing number margin, the caret line, invalid UTF-8, zoom inside the media pane, a media press that frees the pane's focus, the separator's resize cursor, the description decoded before the media, `split-text-pattern`, a `.md` read as text; pane objects: two panes coexist with their own windows, documents, positions and notifications, and Scintilla's window class exists exactly while a pane is alive; backdrops: a decoding side keeps the pane it replaced, its "Loading..." text survives a pan and ends with the decode, and a unit without side B has no text pane |

## Phase 0 utility tests in detail

| ID | Proves |
|---|---|
| T0.10 | `buf_init` starts empty; `buf_reserve` grows to hold `len + 1` and never shrinks; appends keep the exact length, ignore a NULL string and preserve embedded NULs; `buf_take` hands over the contents and empties the buffer; `buf_free` is safe to call twice |
| T0.11 | `heap_alloc`/`heap_alloc_zero` return usable, zeroed memory; a request for 0 bytes yields one writable, zeroed byte; an impossible size returns NULL |
| T0.12 | `heap_strdup` copies whole strings and returns NULL for NULL; `heap_dup_n` cuts exactly n bytes including NULs; `heap_dup_w` converts wide strings to UTF-8 (multi-byte code points included) |
| T0.13 | `wide_from_utf8` widens ASCII and multi-byte UTF-8 correctly, and the wide result converts back to the same bytes |
| T0.14 | `heap_format` handles `%d`, `%lld`, `%s` and literal text, and allocates the full length for a 10 KB string |
| T0.15 | `heap_join_path` adds a separator only when the base does not end in one, and tolerates a missing base or part; `heap_parent_dir` strips trailing separators, returns the parent for files and directories, and NULL for a bare name or a drive root |
| T0.16 | `heap_module_dir` returns a non-empty path that exists as a directory, without a trailing separator, and its parent is the project root the self-test directory hangs off |
| T0.17 | `heap_write_file` + `heap_read_file` round-trip binary content byte for byte; a zero-length write truncates the file; writing into a missing directory fails and reports why, naming only the file name |
| T0.18 | `file_open_read` opens a fixture through `FILE*`, opens a UTF-8 file name whose bytes are non-ASCII, and returns NULL with a message for a missing file or a NULL path; the message names only the file name |
| T0.19 | each `char*` slot holds its own message, a second `error_set` replaces it, `error_clear` empties it (twice is safe), `error_get` on an empty slot reads as `""`, and long messages are not truncated |
| T0.20 | the last error is per thread: a helper thread's `util_set_error` does not change the main thread's, and `util_thread_shutdown` releases the slot of the thread that calls it |
| T0.21 | `dpi_scale` scales by `logical * dpi / 96` (integer truncation), handles 0 dpi, a negative logical size and a 100000000 x 300 product that would overflow 32 bits |
| T0.22 | `command_line_split` splits a wide command line into UTF-8 arguments: a quoted name made of non-ASCII code points survives intact and widens back to the same characters |
| T0.23 | `path_basename` returns the tail after the last `\` or `/` (empty for a trailing separator, `""` for NULL), and that tail is a pointer into the string passed in, not a copy |
| T0.24 | `heap_absolute_path` returns the path the OS resolves: separators normalised, `..` and `.` collapsed, a relative name anchored at the current directory, `""` for NULL/empty |
| T0.25 | `heap_temp_path` returns `GetTempPath` as a heap string ending in `\`, it names an existing directory, and two calls give the same text |

## Phase 7 in detail

| ID | Proves |
|---|---|
| T7.1 | Prev/Next are enabled exactly when the view-order has that neighbour, `loop-vieworder` changes the answer live, a disabled button cannot be clicked and dispatches nothing |
| T7.2 | the `fullscreen` bar button toggles fullscreen; with `fullscreen-hides-bar=true` it is unreachable inside fullscreen, with `false` it is the way back out |
| T7.3 | F11 and the button end in the identical state (fullscreen flag, client size, bar visibility, controls shown) |
| T7.4 | a double-click toggles fullscreen and restores the geometry on exit |
| T7.5 | ESC leaves fullscreen and never enters it |
| T7.6 | the zoom button cycles Fit → Fill → 100% and its label says the current mode; `O` does the same; `+`/`-` buttons step the zoom |
| T7.7 | W/A/S/D pan the media in the documented directions by the zoom-dependent step |
| T7.8 | `never` / `video+animation` / `always` decide the band, and fullscreen turns the master switch off |
| T7.9 | wheel up zooms in, wheel down zooms out, several notches in one message are several steps |
| T7.10 | a drag pans by exactly the distance the pointer moved, and dragging back restores the position |
| T7.11 | every labelled command has a menu entry (17 for a still image without audio, 23 with animation and audio), each entry has text, carries a real command and no command appears twice; removing a command's triggers keeps its entry |
| T7.12 | changing `bind-…` in the config takes effect immediately: the old trigger stops, the new one works |
| T7.13 | no zoom controls for a text file; an image in the same window has them |
| T7.14 | Play/Pause and Seek appear only for animated media, Volume only for media with audio |
| T7.15 | a single click dispatches play/pause - a no-op for a still image, a pause and resume for animated media - and a right click opens the menu |
| T7.16 | a menu item runs the same command its key runs; "Open in default program" reaches the stub with the current path |
| T7.17 | every control the band lays out is inside the band, left to right, without overlapping |
| T7.18 | a narrow window shrinks the buttons, drops what still cannot fit, and the keyboard still reaches the dropped commands - asserted in logical px, so it holds at any DPI |
| T7.19 | seek and volume are real track bars carrying their range and thumb, clamped to it; a reversed range is normalised; a press on either end of the track pulls the thumb there; End reaches the maximum |
| T7.20 | the Play/Pause button's label follows the playing state and clicking it flips that state |
| T7.21 | promoting an embedded preview to the full media of the *same* file keeps the play/pause state; a different file restarts it from `autoplay` |
| T7.22 | a disabled or dropped control carries no command: the `WM_COMMAND` its id carries dispatches nothing |
| T7.23 | the press/double-click/release sequence a real double-click sends toggles fullscreen once; the release is one left click and runs play/pause once |
| T7.24 | a click inside the control-bar band is not a click on the media; the same click above the band is |
| T7.25 | a `WM_LBUTTONUP` with no press before it is not counted as a click and dispatches nothing |
| T7.26 | a bar control click hands the keyboard focus back to the window, so the shortcuts still reach it |
| T7.27 | the menu's Volume entries step the thumb by 10% and stop at 100; Mute silences the media while the thumb keeps its level, a level change unmutes, and unmuting restores that level; the track bar's own thumb follows |
| T7.45 | Prev/Next are greyed where the view-order has no neighbour (loop config live), "Exit fullscreen" is greyed outside fullscreen and usable inside it, the zoom entries are greyed for a text file; invoking a greyed entry dispatches nothing |
| T7.47 | the pan/zoom menu entries are greyed and the band's zoom buttons disabled when nothing is displayed or the file failed to decode; "Open in default program", "Show in Explorer", "Rename file" and "Copy filename" are greyed only when there is no file |
| T7.28 | every menu entry has a glyph for its command; `CMD_NONE`, the rename popup's Confirm/Cancel and Settings-close have none; a glyph covers between 5% and 95% of its box, its average coverage per cell is the same at 16 and 96 px, and no two commands share a glyph |
| T7.29 | the glyph is the largest square fitting its box minus the DPI-scaled margin on each side, and 0 when nothing is left; masks exist at 1, 20 and 128 px, and size 0 yields nothing |
| T7.30 | every glyph cell is blended as `(face*(255-a) + ink*a)/255` with exactly the coverage `test_icon_mask` reports; pixels outside the glyph box and commands without a glyph change nothing |
| T7.31 | the ink is dark on a light face and light on a dark one; when the configured colour is within 64 luminance of the face, black or white is used; the dimmed ink of a disabled control is that ink mixed 60% towards the face |
| T7.32 | each bar button paints its command's glyph centred in the box its size allows (2 logical px clear of the frame): ink exactly where the mask has coverage, face untouched where it does not |
| T7.33 | a disabled button is painted with the disabled face, shows its glyph, and that ink stands closer to its face than the enabled button's does |
| T7.34 | the 20 logical px glyph of an entry sits in the left margin, vertically centred in its measured size, and the label is painted to its right; the widest entry has the longest label |
| T7.35 | `ui-font-size` 10 against 28 changes an entry's measured width; the glyph size stays the same |
| T7.36 | painting every button and menu entry five times and reading every mask leaves the process's GDI object count unchanged |
| T7.46 | a greyed menu entry is lettered and glyph'd in ink dimmed towards the menu face: less contrast than the same entry drawn enabled, and still visible |
| T7.54 | `media_play_pause`, `media_next`, `media_prev`, `volume_mute`, `volume_up`, `volume_down` run their commands; unbinding a key stops it running that command |
| T7.55 | the mouse back and forward buttons run prev/next on the media and inside the band, beside the arrow keys |
| T7.56 | a gesture written `_on_media` ignores a click inside the band and fires above it; without the suffix it fires everywhere |
| T7.57 | an unbound right click opens the menu; binding `right_click` to a command runs that command and suppresses the menu, and unbinding restores it |
| T7.58 | `ctrl+p` runs settings while a bare `p` runs nothing; `shift+plus` does not run the plain `plus` binding; two triggers on one command both run it; the injected modifier state is cleared after the combo |
| T7.59 | `,` and `.` step frames (with `test_anim_wait_quiet` settling each step), and `bind-next-frame = none` removes the trigger |
| T7.60 | a middle click bound `_on_media` fires only above the band, and the letter key bound to the same command keeps working |
| T7.61 | `ctrl+w` runs the close command and the window is gone (`window_handle() == NULL`); the harness reopens one for the tests that follow |
| T7.62 | a mixed key/gesture list serialises in canonical form, survives save + reload, and a list longer than 8 triggers is rejected with a warning |
| T7.63 | the exe carries the application icon: its centre is the dark panel, its rounded corners transparent, and the window class registers it at the system icon sizes |
| T7.64 | a `WM_DPICHANGED` hands the window icons sized to the new monitor's icon metrics |
| T7.37 | two fingers pan by the average of their pad deltas, scaled by `touchpad-scale-*` and DPI |
| T7.38 | sub-pixel pad motion accumulates and keeps moving the media |
| T7.39 | a spread and the matching pinch zoom by the exact distance ratio, not by `zoom-step` |
| T7.40 | one or three pressed contacts produce no motion |
| T7.41 | the wheel is ignored while exactly two contacts are pressed |
| T7.42 | a pinch keeps the fingers' midpoint fixed on the media |
| T7.43 | the same spread anchored at the pad's left edge pans differently than at its right edge |
| T7.44 | a burst of packets moves the view several times and paints once |
| T7.66 | two gesture sessions seeded with different frames keep their own history: the frame that is no motion for one is a jump for the other |
| T7.48 | the touchpad hook is closed by `WM_MOUSELEAVE`, reopened by a pointer move on the window, and closed again by the next leave |
| T7.49 | with `default-zoom=auto-fit` the zoom button reads "Auto-fit"; pressing it lands on Fit and the cycle never returns to auto-fit |
| T7.50 | press/release/double-click/release on a bar button dispatches on each release and never on a press (Zoom-in: 1/1 → 121/100); a control dropped from a narrow band answers nothing, double-click included |
| T7.51 | "Previous frame"/"Next frame" are on the menu only for animated media, carry their own glyphs, are clickable, and dispatch `CMD_PREV_FRAME`/`CMD_NEXT_FRAME` |
| T7.52 | "Copy filename" is on the menu with a glyph, is clickable while a file is on screen, and puts that file's absolute path on the clipboard; with no media it is greyed and dispatches nothing |
| T7.53 | mute is a soft override: the slider keeps its level while the effective volume is 0, a level change clears the override, and unmuting restores the level |
| T7.65 | two menus created at once are separate objects: separate `HMENU`s, separate open counts, the same entries for the same media, and destroying one leaves the window's own menu untouched |

## Phase 8 in detail

| ID | Proves |
|---|---|
| T8.1 | playback takes the frame count from the handler: a six-frame APNG reports 6 to `test_anim_frame_count()` and `test_media_frame_count(render_media())`, starts at frame 0 with the seek thumb at 0; a streamed GIF's count comes from the header walk |
| T8.2 | each frame's delay is what the clock ticks at (`test_clock_interval_ms()`), `clock_advance(delay)` moves to the next frame, the captured media rect is that frame's colour, and ticks shorter than the hold time accumulate before moving |
| T8.3 | clicking Play/Pause stops the clock (`test_clock_exists()` false, interval 0), the frame index and the capture stop changing, and clicking it again prepares the clock again from the current frame |
| T8.4 | with `loop-animations=false` a two-frame file ends on its last frame, stops playing and stops the clock; pressing Play restarts at frame 0; a file declaring 3 loops plays exactly 3 passes and stops; a 0-loop file runs forever |
| T8.5 | 100 clock advances of a streamed GIF leave 3 live pixel buffers (frame 0, canvas, display) and `test_anim_playback_buffers()` = 2; with `stream-animations=false` a four-frame file holds exactly 4 buffers and 100 more advances change nothing |
| T8.6 | `test_loader_wait_first_frame` succeeds for a file whose second frame is unreadable, and the decode afterwards fails with the frame-data error |
| T8.7 | the seek control spans 0..3; setting its thumb and posting `WM_HSCROLL` selects exactly that frame index and its pixels; the arrow requests step one frame and stop at the ends |
| T8.8 | transparent GIF rows show the solid media background, and with `checker-tile=4` each transparent pixel shows the checkerboard tile its screen position falls in |
| T8.9 | an `anim4.gif` fed through a named pipe decodes, is animated, is not streamed, preloads all 4 frames and plays them |
| T8.10 | `autoplay=false` opens paused with no clock on frame 0 and the seek at 0; Play starts the clock from frame 0; the default starts playing and the band reads "Pause" |
| T8.11a | `apng4.png` plays (animated, 4 frames, clock running); a PNG without `acTL` has no playback, no clock and no Play/Pause or seek control |
| T8.11b | `anim4.gif` plays; `interlaced.gif` (one frame) is a still: no playback, no clock, no Play/Pause or seek control |
| T8.12 | with the bar forced visible, a still image and a `.txt` have no Play/Pause and no seek bar (a hidden control answers no click), while an APNG has both |
| T8.13 | a pipe-fed decode reports `can_seek = false`, leaves no streaming context and caches 4 frames; the same file from a regular file reports `can_seek = true`, keeps its context open and caches nothing |
| T8.14 | the seek track bar spans every frame of an animation with a thumb short enough to reach each of them; a thumb drag pauses the animation, keeps it paused while the thumb moves, and `TB_ENDTRACK` restores the play state that was in effect before the grab; a press on the track jumps the thumb to that spot; Home/End reach the ends |
| T8.15 | `seed8.bmp`, `seed8.tga` and `seed8.pgm` fed through a named pipe decode with `can_seek = false`, and their pixels match the file decode byte for byte |
| T8.20 | `open` reports the screen size, the frame count and the loop count from the header alone: 4 frames/0 loops (`anim4.gif`), 2 frames/1 loop with no Netscape extension (`anim_once.gif`), 3 frames/3 loops (`anim_loop3.gif`), one interlaced frame, a two-frame delta file, a GIF87a file |
| T8.21 | `first` then `next` deliver frames 0..3 in file order with delays 100/200/300/400 ms and the fixture's colours; the call after the last frame returns `LOAD_END` and leaves both the pixels and the `FrameInfo` untouched |
| T8.22 | running to the end and calling `first` again restarts the sequence; two full replays give identical frames and both end with `LOAD_END` |
| T8.23 | `seek` delivers the right frame in any order (3,0,2,1), and a `next` after `seek(1)` continues from index 2 |
| T8.24 | `seek` with 4, -1 and 100 returns `LOAD_ERROR` naming the file's 4 frames, and the context still works afterwards |
| T8.25 | frame 1 of `delta.gif` paints only its left half; the right half still shows frame 0 |
| T8.26 | a dispose-2 frame is cleared before the next one is painted: after it the patch is blank, the rest of the canvas is intact, and walking to the frame gives the same pixels as seeking it |
| T8.27 | a dispose-3 frame's region is restored to the canvas as it was before that frame was painted |
| T8.28 | a frame whose transparent index is 0 paints nothing on those rows, leaves the delivered image with `has_alpha` set |
| T8.29 | an interlaced frame's stream rows 0,4,2,6,1,3,5,7 land on the actual rows they belong to |
| T8.30 | a frame carrying its own four-entry palette uses it instead of the global one |
| T8.31 | a GIF87a file (no Graphic Control Extension) reports one frame, one loop and a 0 ms delay |
| T8.32 | a 6-byte gif fails to open with "the screen descriptor ... is truncated" and a gif whose frame data is cut off fails with "truncated"; neither leaves a context behind |
| T8.33 | a frame whose LZW data holds only 16 of its 64 pixels decodes to `LOAD_ERROR` reporting "16 of 64 pixels" |
| T8.34 | an image descriptor with a 0x5 size is an error at `open`, not a frame |
| T8.35 | the cancel predicate stops `open` (before the header walk), and `first`, `next` and `seek` mid-frame, each with `LOAD_CANCELLED` and no error text; the context decodes normally again afterwards |
| T8.36 | streaming: after `first` the context holds the canvas, frame 0 and the caller's buffer (3 buffers), every `next` refills the caller's buffer in place, and `close` leaves exactly the caller's |
| T8.37 | non-streaming: `first` moves frame 0 to the caller (2 buffers alive), frames still reuse the caller's buffer, `close` releases the canvas |
| T8.38 | a frame with neither a global nor a local colour table fails at `open` with "has no color table" and leaves no context |
| T8.40 | `open` reports size, frame count and plays from the header: 4 frames/0 plays, 2/1, 3/3, an `acTL` counting one frame, a hidden first frame, an Adam7 still with no `acTL` |
| T8.41 | APNG frames arrive in file order with delays 100/200/300/400 ms and the fixture colours; the call after the last frame returns `LOAD_END` and changes neither the pixels nor the `FrameInfo` |
| T8.42 | still PNGs (`seed64`, `gray8`, `sample16`, `alpha8`, `clear8`, `png_interlaced`) report one frame, `next` answers `LOAD_END`, `seek(0)` reproduces the pixels and `seek(1)` is an error |
| T8.43 | an interlaced still is decoded through all seven passes: every pixel holds the fixture's colour |
| T8.44 | a frame covering only part of the canvas leaves the rest of the picture intact, and walking to a frame gives the same pixels as seeking it |
| T8.45 | dispose 1 clears that frame's rectangle before the next one: inside it the pixels are 0, outside it they are intact |
| T8.46 | dispose 2 restores the canvas to what it was before that frame was painted |
| T8.47 | blend 1 composites the frame's alpha onto the canvas: `out_a = a + b*(255-a)/255`, each channel weighted by it |
| T8.48 | blend 0 writes the frame's alpha through: a 4x4 alpha-0 patch is transparent, the pixels around it are not |
| T8.49 | an interlaced APNG reports 2 frames; each one is complete after its seven passes |
| T8.50 | a hidden first frame - the leading IDAT has no fcTL - is painted as background and never delivered: the count, `first`, `next` and `seek` cover the visible frames only |
| T8.51 | `first` after a walk restarts at frame 0 and replays the same frames |
| T8.52 | `seek` with 4 and -1 returns `LOAD_ERROR` naming the file's 4 frames, and the context decodes normally afterwards |
| T8.53 | an fcTL with a 0-wide rectangle, one shifted off the canvas and one with dispose op 5 opens fine and fails at frame 1 with libpng's own reason |
| T8.54 | a file whose last frame's data is cut off reports 4 frames, decodes 0..2 and fails at frame 3 with a message |
| T8.55 | the cancel predicate stops `open`, `first`, `next` and `seek` with `LOAD_CANCELLED` and no error text; a fresh context decodes the same file normally |
| T8.56 | streaming: after `first` the context holds the canvas, frame 0 and the caller's buffer, every `next` refills the caller's buffer in place, and `close` leaves exactly the caller's |
| T8.57 | non-streaming: `first` moves frame 0 to the caller, frames keep reusing that buffer, `close` releases the canvas |
| T8.58 | an `acTL` whose single frame carries a disposal op needs no canvas: it opens, delivers, ends on `next` and `seek(0)` reproduces it |
| T8.60 | `open` reports the largest entry's size, the entry count, 1 loop and a seekable handle: 32x32/3, 24x24/1, 20x20/2, 256x256/1 |
| T8.61 | `first`/`next` deliver entries 0..2 in directory order, each with delay `FRAME_DELAY_FOREVER`; the call after the last entry is `LOAD_END` and leaves the `FrameInfo` untouched |
| T8.62 | entries decode at their own sizes (16x16, 8x8, 32x32) whether reached by `next` or by `seek` |
| T8.63 | every pixel of a 32-bit entry matches the fixture, alpha taken from its fourth channel |
| T8.64 | a 24-bit entry with an AND mask is transparent exactly where the mask bit is set; a 16-bit entry with no mask reports no alpha |
| T8.65 | the two PNG entries of `iconpng.ico` decode as frames at 10x10 and 20x20 with the fixture's pixels |
| T8.66 | a directory size of 0 is read as 256, and that entry decodes to 256x256 pixels |
| T8.67 | `seek` lands on any entry in any order (2, 0, 1) with the right pixels, `next` continues from where it landed, and 3, -1 and 50 return `LOAD_ERROR` naming the file's 3 entries without breaking the context |
| T8.68 | `first` after the end rewinds to entry 0; two replays deliver identical pixels |
| T8.70 | a type-0 header, a directory with no entries and a directory cut short of its records fail to `open` with the reason and leave no context |
| T8.71 | a run-length-compressed entry reports "compressed", an entry starting past the end reports "truncated", and a header declaring 18 rows for a 6-row entry reports both counts |
| T8.72 | the cancel predicate stops `open`, `first`, `next` and `seek` with `LOAD_CANCELLED` and no error text; the context decodes normally again |
| T8.73 | streaming: after `first` the context holds its copy of entry 0 and the caller one frame (2 buffers); each `next` refills the caller's buffer in place and `close` leaves only the caller's |
| T8.74 | non-streaming: the last `first` hands entry 0 to the caller (1 buffer) and `close` leaves exactly that one |
| T8.75 | a three-entry icon is animated and counted (3 frames) but has no play state: no clock, delay `FRAME_DELAY_FOREVER`, no Play/Pause in the band or the menu, "Previous frame"/"Next frame" present, `CMD_PLAY_PAUSE` three times does nothing, Next frame walks 1, 2, 0, 1 and Previous frame lands on 0 |
| T8.76 | the seek bar spans 0..2, each thumb position lands on that entry's pixels, and a thumb drag cannot start playback |
| T8.77 | a single-entry icon is a still: no playback, no clock, no Play/Pause, no seek bar, no frame entries on the menu |

## Phase 9 in detail

| ID | Proves |
|---|---|
| T9.1 | `open` reports the fixture's 100x100 size, one frame, no frame path; every one of the 10,000 zoom-1 raster pixels is the shape's exact colour where the shape fully covers it, alpha 0 where nothing does, and the shape's colour where coverage is partial |
| T9.2 | at zoom 1 the rect ends at raster column 70 and row 50; at zoom 4 the raster is 400x400 and the same boundaries land at columns 280 and rows 200, the circle centre at (320,320); a raster with `sub_x = 30` starts at that vector point; rasterizing again into the same Image holds only the new region and allocates no buffer |
| T9.3 | the raster size equals the media area; 25 zoom-ins and 25 zoom-outs (exact rationals, back to 100%) repaint 51 times and allocate exactly one raster buffer; `test_image_live_buffers()` is 1, `media_has_pixels(render_media())` is false, and the captured screen shows the rect, the circle and the solid media background between them |
| T9.4 | an `<svg>` with only a `viewBox="0 0 64 32"` reports 64x32 and, at Fit, spans the whole 300 px window width in green |
| T9.5 | an svg whose `<rect>` never closes fails to load with nanosvg's "unterminated tag" message, leaves no vector context and no pixels |
| T9.6 | a loaded svg has no decoded bitmap; zoomed to 2000x2000 on screen, the resident pixel bytes stay within the window's media area and are far smaller than the displayed size |
| T9.7 | a wheel notch doubles the zoom of an svg, the drawing's boundary lands at the scaled position, the media under the cursor stays under it, and the raster matches the client width |
| T9.8 | with `control-bar-visibility=always` and a window as short as the band, an svg composite paints the band over the whole client area, leaves no error text and keeps the zoom controls enabled |
| T9.9 | zooming a 64x32 svg by 16777216% stops at 16384x, the displayed size is 1048576x524288, and at that limit the raster covers every pixel of the clipped rect (the whole 400x300 window is the drawing) |

## Phase 10 in detail

| ID | Proves |
|---|---|
| T10.1 | `vo_name_matches` accepts `Order.PNG` and `order.txt` under `*.png;*.txt`, rejects `order.exe` and `order.mp4`, and `Seed?.png` matches `seed8.png` but not `seed88.png` |
| T10.2 | after `vo_rebuild_start` the order is empty and has no neighbours; appending one entry gives neither prev nor next and leaves the bar's Next disabled; appending a second makes Next available while Prev stays disabled (the order is not complete, so the ends do not wrap yet), marks entry 1 resolved and leaves index 2 unresolved (`test_vo_wait_resolved(2, 0)` is false), and `vo_freeze()` then gives the first entry its wrapped neighbour |
| T10.3 | the enumeration is started with a `<dir>\.\order.png` spelling, the thread finishes within the budget, the order holds exactly the two admitted files with the launched file first, the filtered `.exe` is absent, and `vo_append` on the closed order returns -1 while the count stays the same |
| T10.4 | a fixture deleted from the list is not a neighbour: `vo_move(+1)` lands on the next file that exists, the deleted entry's resolved flag is cleared, and the cursor ends on the live entry |
| T10.5 | with `loop-vieworder=false` the last entry has a previous one and no next one (the bar's Next is disabled) and `vo_move(+1)` returns NULL; the first entry behaves the mirror way; with the loop on, stepping past the last entry lands on the first |
| T10.6 | pressing `L` records the current file's path as the item to select in Explorer, and no view window is remembered in the self-test |
| T10.7 | the thread has not exited before the order is built, `test_vo_wait_complete` returns once the order is closed, the thread handle is then signalled, and with no Explorer context the file stands alone in the order |
| T10.8 | under the pattern `*.png` the launched `order.txt` is still in the order and is the cursor's entry, `order.png` joins it, `order.mp4` does not |
| T10.9 | with the cursor on the launched file (second entry of a still-growing order) Prev is enabled and Next is not; appending the third entry enables Next; the first entry gets its wrapped neighbour only after `vo_freeze()`, and with looping off neither end wraps |
| T10.10 | with the window destroyed, a 64-entry injected source fills nothing: the walk runs on an order of its own, which stays empty, its thread exits and it is finished; the window is opened again for the rest of the suite |
| T10.11 | `vo_seed_from_file` takes every line as an entry verbatim - a name with a space and `C:\a\..\b.png` stay exactly as written, a blank line yields no entry - the order is closed (`vo_append` returns -1), the cursor lands on the launched file, an initial file absent from the file starts the cursor at index 0, and a missing or NULL path reports failure |
| T10.12 | CRLF endings and a last line without a terminator are read; with `delete_after` the seed file is gone once read, and reading it again fails |
| T10.13 | `vo_write_seed_file` writes one line per entry the order holds at that moment and does not close it: the order keeps growing, a second write contains the new entry, an empty order writes an empty file, and a NULL path writes nothing |
| T10.14 | `heap_temp_path()` is a directory ending in `\`, and `heap_vo_seed_filename()` is that directory plus `image-viewer-seed-<pid>.txt` |
| T10.15 | `cli_parse` accepts `--vo-seed=<file>` and `--vo-seed-and-delete=<file>` (the second sets the delete flag), keeps the file argument, and rejects `--vo-seed` without `=` and an empty operand; `--verbose` sets the flag, `--only <ID>` and `--phase N` set it without being asked for, and a plain `--selftest` run leaves it off |
| T10.16 | `WM_QUERYENDSESSION` registers `"--vo-seed-and-delete=<seed>" "<current file>"` and writes the order to the seed file; reading that file back with `delete_after` restores the same order, closes it and deletes the file; with `reopen-after-restart=false` nothing is registered |
| T10.17 | with an empty view-order no seed file is written: the registered command is only the quoted path of the media on screen |
| T10.18 | a changed configuration is written to its file by the session-end query; a clean one is not touched |
| T10.19 | every item of the default `split-text-pattern` matches the default `view-order-pattern` |

## Phase 11 in detail

| ID | Proves |
|---|---|
| T11.1 | a `.txt` media creates the pane: its handle exists, `WS_VISIBLE` is set, `textview_is_showing()` is true, `SCI_GETLINECOUNT` counts four lines for `notes.txt` (its `\r\n` is normalized), the number margin has a width, and the pane is not focused |
| T11.2 | the pane's window rect is the client rect: its screen origin equals the client origin and its width and height equal the client's (the control bar is hidden for a text media) |
| T11.3 | `text_lf.txt`, `text_crlf.txt` and `text_cr.txt` all read as `one\ntwo\nthree\n` |
| T11.4 | the UTF-8, UTF-8-with-BOM, UTF-16 LE/BE and UTF-32 LE/BE fixtures decode to the same document; the CP1252 fixture (bytes `E9 93 94 80 92`) decodes to the UTF-8 bytes of "é", the curly quotes, the euro sign and the right single quote |
| T11.5 | with focus in the pane `VK_RIGHT` runs no command (the `CMD_NEXT` exec count does not move); after focus returns to the window the same key advances the view |
| T11.6 | the pane shows for a text media, its window is gone once an image is loaded (`textview_handle(tv)` is NULL), and a new pane is created when a text media is loaded again |
| T11.7 | with `seed8.png`, `text_lf.txt`, `seed8.bmp` seeded as the view order, `VK_RIGHT` executes Next, the cursor lands on the text entry, the loader comes to rest, the pane is showing with four lines and never took focus |
| T11.8 | a PNG header under a `.txt` name is not displayed as text, no pane is showing, and the media carries an error text |
| T11.9 | an empty `.txt` displays as a one-line document and the pane survives a resize to 300x240 and back to 640x400 |
| T11.10 | `text_utf8_nul.txt` and `text_utf16le_nul.txt` both yield the 4-byte document `a` NUL `b` LF: the pane's length, not a terminator, bounds it |
| T11.11 | with focus in the pane, `WM_KEYDOWN VK_RIGHT` sent to the pane window runs no command (Scintilla consumes it for the caret), while `WM_KEYDOWN 'D'` sent to it runs the pan binding through the pane's `SCN_KEY` notification |
| T11.12 | `WM_XBUTTONDOWN` and `WM_XBUTTONDBLCLK` sent to the pane window run the back/forward gesture bindings - Prev and Next each execute once; the matching `WM_XBUTTONUP` runs nothing |
| T11.13 | `pair.png` beside `pair.txt` is one unit: `split_active(render_split())` is true, the media and text sides are the two files, `split_item_in_unit(render_split(), path)` answers true for them and false for the third entry; at separator 0.5 the media pane is the left half, the pane window sits in the right half, that half reads as the display background and the media's four corners are the fixture's corner pixels |
| T11.14 | `lonely.png` beside `other.txt` does not pair; a `.txt` with the right name but one entry in between does not pair; with `split-layout` `none` a real pair produces no unit and no pane; `PairCaps.PNG` and `paircaps.txt` do pair |
| T11.15 | an order of one entry splits nothing; appending the `.txt` neighbour and composite again turns the split on and the pane appears |
| T11.16 | each of the five layouts: the media and text pane sizes, the pane window sitting exactly on the text rect, the media's display rect inside the media pane, the text pane's area painted the display background, the media corners still the fixture's; `none` yields no panes and no pane window |
| T11.17 | a press 100 px off the boundary is not a separator grab, a press on it is; dragging to `boundary + 200` writes 0.75 into `split-separator`, moves the text pane to (600, 200x600) and moves the pane window with it; the release ends the drag |
| T11.18 | Next from the entry before the pair lands on the pair's media, Next again steps over both entries to the file after them, Prev lands back inside the pair with the media side on screen |
| T11.19 | `wrappair.txt` is two logical lines; in a 600 px pane the long line occupies more display rows than it has lines, and narrowing the pane to 80 px raises the row count while the line count stays the same |
| T11.20 | a 201-line document scrolls: `SCI_SETFIRSTVISIBLELINE(80)` reports line 80 as first visible, 0 returns to the top, and a three-line document stays at line 0 when asked to scroll past its end |
| T11.21 | the number margin of a 2-line document is narrower than that of a 200-line one |
| T11.22 | the caret line is highlighted, its colour differs from the document's own back colour, and `VK_HOME`, `VK_UP`, `VK_DOWN`, `VK_RIGHT` and `VK_END` move the caret to the expected line and column |
| T11.23 | `mixed_utf8.txt` (a valid `é` in UTF-8 followed by `E9 FF`) is invalid UTF-8 as a whole, so it reads as CP1252: 13 bytes, `cafÃ© éÿ` plus the newline, and the pane holds them |
| T11.24 | a wheel notch delivered over the description pane zooms the media, and the zoomed media's display rect stays inside the media pane |
| T11.25 | with the pane focused, a click at the centre of the media pane clears that focus (`textview_is_focused(render_textview())` is false) and `VK_RIGHT` afterwards executes Next |
| T11.26 | `input_cursor_at` on a left-right boundary is `IDC_SIZEWE`, on a top-bottom boundary `IDC_SIZENS`, and `IDC_ARROW` over either pane; a `WM_SETCURSOR` posted for the same point sets that cursor |
| T11.27 | with `split-layout` `none` a `pair.png`/`pair.txt` neighbour pair produces no unit, `split_rects` returns false with the media pane equal to the whole media area, the media corners are still the fixture's, and Next steps to the `.txt` as an ordinary item whose pane covers the whole area |
| T11.28 | `huge.ppm` (8000x2000) with `huge.txt` beside it: the description's decode is terminal and loaded while the media's loader is still running, and both end `LOADER_LOADED` |
| T11.29 | `mdpair.png`/`mdpair.md` pair under the default pattern; `*.txt` leaves the `.md` unpaired; `" *.md ;  *.text "` pairs it and `?.md` does not match the nine-character name |
| T11.30 | a `.md` loaded on its own opens the text pane covering the media area and holds its 15 bytes |
| T11.31 | two `TextView` objects created at once: different objects, different windows, a document each, each laid out where its own `textview_layout` says, focus in one only, and `textview_handle_notify` answers a key only for the pane whose window sent it |
| T11.32 | `textview_instance_count()` counts the live panes; with none alive the `"Scintilla"` window class is not registered, the first pane registers it, the last one releases it, and the next pane registers it again and holds a document |
| T11.33 | navigating from `pair.png`/`pair.txt` to `huge.ppm`/`huge.txt`: the media pane still holds `pair.png` while `huge.ppm` decodes, the text pane already holds `huge.txt`, and its pane carries the "Loading..." ink |
| T11.34 | panning a pane painted by a backdrop keeps its "Loading..." text; once the media's own decode is terminal and its stages harvested, `media_overlay_wanted` is false and the text ink spans the width of the loading box |
| T11.35 | a unit whose side B is absent (`huge.ppm` with no `huge.txt` beside it): `split_side_b` and `split_shown_b` are NULL, `render_textview()` is NULL, the media pane keeps the picture the cursor left, `split_rects` returns false with the media pane as the whole area, and after the decode finishes `test_split_has_no_backdrop` is true |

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
