# Self-test catalogue

Every registered test ID, by the phase that added it. IDs never disappear: a
later phase may change what an older ID asserts, and that is recorded at the
bottom of this file.

Run the whole suite with `test.bat` (debug build: `test.bat --debug`).

| Phase | IDs | What they cover |
|---|---|---|
| 0 | T0.1 – T0.9 | the harness itself: negative probe, window/capture, config seam, fixtures, determinism, time budget, input injection, clock and stubs, dynamic buffers |
| 1 | T1.1 – T1.17 | config defaults, `.ini` parsing, clamping, warnings, bindings, remembered geometry, window recreation without leaks, config locking |
| 2 | T2.1 – T2.16 | window shell: client size, background, flicker-free commit, fullscreen, DPI scaling, bar visibility, status text, closed-window controls |
| 3 | T3.1 – T3.11 | format detection from headers and extensions, category filtering, loader routing |
| 4 | T4.1 – T4.28 | still-image decoders (bmp/jpeg/png/tga/ppm/pgm/psd), alpha and 16-bit, error reporting, decode lifecycle, cancellation, frame-0 ownership |
| 4.5 | T4.16 – T4.28 | the loader interface: open/load/first/next/seek/raster lifecycle, the thumbnail sink |
| 5 | T5.1 – T5.13 | asynchronous loading: previews, the "Loading..." overlay, keeping the previous media, cancellation on navigation, reentrancy |
| 6 | T6.1 – T6.33 | zoom/pan as exact rationals, the resampling kernels, checkerboard, refinement passes, capture/pan behaviour |
| 7 | T7.1 – T7.36 | the control bar, keyboard/mouse dispatch, the right-click menu and its command glyphs |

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
| T7.11 | one menu entry per bound command plus the key-less actions the media allows (Play/Pause, Volume up/down/Mute, Settings, "Open in default program"); every entry has text, carries a real command, and no command appears twice |
| T7.12 | changing `key-…` in the config takes effect immediately: the old key stops, the new one works |
| T7.13 | no zoom controls for a text file; an image in the same window has them |
| T7.14 | Play/Pause and Seek appear only for animated media, Volume only for media with audio |
| T7.15 | a single click dispatches play/pause - a no-op for a still image, a pause and resume for animated media - and a right click opens the menu |
| T7.16 | a menu item runs the same command its key runs; "Open in default program" reaches the stub with the current path |
| T7.17 | every control the band lays out is inside the band, left to right, without overlapping |
| T7.18 | a narrow window shrinks the buttons, drops what still cannot fit, and the keyboard still reaches the dropped commands - asserted in logical px, so it holds at any DPI |
| T7.19 | seek and volume are real scrollbars carrying their range and thumb, clamped to it; a reversed range is normalised |
| T7.20 | the Play/Pause button's label follows the playing state and clicking it flips that state |
| T7.21 | promoting an embedded preview to the full media of the *same* file keeps the play/pause state; a different file restarts it from `autoplay` |
| T7.22 | a disabled or dropped control is registered with `CMD_NONE`: the `WM_COMMAND` its id carries dispatches nothing |
| T7.23 | the press/double-click/release sequence a real double-click sends toggles fullscreen and leaves the playing state unchanged (its two play/pause clicks cancel) |
| T7.24 | a click inside the control-bar band is not a click on the media; the same click above the band is |
| T7.25 | a `WM_LBUTTONUP` with no press before it is not counted as a click and dispatches nothing |
| T7.26 | a bar control click hands the keyboard focus back to the window, so the shortcuts still reach it |
| T7.27 | the menu's Volume entries step the thumb by 10% and stop at 100; Mute sets 0, a second Mute restores 100; the scroll bar's own thumb follows |
| T7.28 | every menu entry has a glyph for its command; `CMD_NONE`, the rename popup's Confirm/Cancel and Settings-close have none; a glyph covers between 5% and 95% of its box, its average coverage per cell is the same at 16 and 96 px, and no two commands share a glyph |
| T7.29 | the glyph is the largest square fitting its box minus the DPI-scaled margin on each side, and 0 when nothing is left; masks exist at 1, 20 and 128 px, and size 0 yields nothing |
| T7.30 | every glyph cell is blended as `(face*(255-a) + ink*a)/255` with exactly the coverage `icon_mask` reports; pixels outside the glyph box and commands without a glyph change nothing |
| T7.31 | the ink is dark on a light face and light on a dark one; when the configured colour is within 64 luminance of the face, black or white is used |
| T7.32 | each bar button paints its command's glyph centred in the box its size allows (2 logical px clear of the frame): ink exactly where the mask has coverage, face untouched where it does not |
| T7.33 | a disabled button is painted with the disabled face and still shows its glyph |
| T7.34 | an entry's measured size equals its drawn size; the 20 logical px glyph sits in the left margin, vertically centred, and the label is painted to its right; the widest entry has the longest label |
| T7.35 | `ui-font-size` 10 against 28 changes an entry's measured width; the glyph size stays the same |
| T7.36 | rendering every button and menu entry five times and reading every mask leaves the process's GDI object count unchanged |

## Legitimate plan changes

- **T2.5** measures the geometry of the *leftmost* control of the band rather of
  the fullscreen button specifically: since Phase 7 the band holds Prev, Next and
  Fullscreen, so the fullscreen button no longer sits at the padding. The window
  is also 1200x600 there, wide enough for every control to keep its configured
  width.
- **T2.5 / T7.17** both rely on the layout rule in `doc/rendering.md`: buttons are
  shrunk to fit a narrow band, never below 24 logical px, and controls are dropped
  from the end of the band only when even the minimum width cannot hold them.
