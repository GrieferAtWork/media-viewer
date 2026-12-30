# Window shell & rendering pipeline

`window.c`, `render.c`, `ui_bar.c`, `input.c`, `ui_menu.c`.

## Areas

- **client area** — the whole window client rectangle.
- **band** — the control bar's box, on the edge `bar-position` names; empty when the bar
  is hidden.
- **display area** — the client area minus the band: `BarAreas.display`, the region the
  display background, the status text, the panes and the media-pane window fill.
- **pane** — the part of the display area one side of the split paints into; with no unit
  the display area is a single pane.
- **media area** — the rectangle the current media occupies, inside its pane; it moves with
  pan and zoom. The **virtual** media area is the rect the view reports, which can stick out
  past the pane and past the display area; the **physical** one is that rect clipped to the
  pane — the part actually on screen (`Media._rect_*`, the pane's draw rect).

## Window

`Window` is opaque: `window_create(title)` allocates it, creates the `HWND`, stores
the pointer in `GWLP_USERDATA`, and builds the bar, menu, pipeline, view order and
pad session inside it. Sub-components take the `Window*` and read the `HWND` through
`window_handle(win)`. `window_destroy(win)` releases them and the `HWND`. Any number
of windows can exist.

- `SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)` runs in
  `main` before anything is created, so every measurement is in device pixels.
  `window_dpi(win)` = `GetDpiForWindow(hwnd)`, read at use time, never cached. Config
  sizes are **logical** (96 dpi) and converted with
  `dpi_scale(logical, dpi) = logical * dpi / 96`.
- `window_set_size(w, h)` makes the **client** area exactly `w x h` device px: it
  measures the non-client border and adds it, retrying up to 3 times, clamping values
  below 1. `test_window_set_size_logical()` scales first. Resize attempts are shielded
  from rendering and a render pass happens only when the client area actually changed.
  Windows clamps a captioned window's geometry (1x1 becomes the OS minimum), so the
  app never assumes the request was honoured — it re-measures.
- `window_create` hands `CreateWindowExW` the outer rect `AdjustWindowRectExForDpi`
  works out for a client area of `window-width`/`window-height` logical px scaled by
  `GetDpiForSystem()`, so the window starts at that size without a resize.
- The window is created with `WS_CLIPCHILDREN`, so the composite blit can't paint over
  the control-bar buttons.
- The title bar names the media the pipeline is on as `window-title` says — basename
  (default), whole path, or the app name `Media Viewer` — whether or not its
  decode finished. The pipeline writes it (`render_show()` when a unit is put on it,
  `render_clear_display()` when the pipeline is gone); media objects never touch it, so
  a backdrop retired during a step cannot blank it. With no item it shows
  `NO_MEDIA_MESSAGE` ("no media loaded"), the same text an empty display area shows,
  except under `fixed`, which keeps the app name.
- Fullscreen is a toggle (`window_toggle_fullscreen(win)`, F11, the bar button, or a
  double-click; ESC always leaves). The style becomes `WS_POPUP` and the window covers
  the monitor. On exit, the previous position, size and style are restored. The bar's
  visibility comes from the config rule in effect for the current mode, so entering or
  leaving fullscreen changes it without latching anything. The transition's
  intermediate `WM_SIZE`/`WM_MOVE` messages are shielded from rendering: one toggle =
  one render pass. Fullscreen geometry is not recorded in the config. The toggle
  moves the client origin: `input_reanchor_press(win, dx, dy)` shifts the press
  anchors by that shift, so the `WM_MOUSEMOVE` the system delivers for the window
  moving under a held pointer is neither a drag nor a pan.
- The placement the window is left in is remembered: `WM_MOVE`/`WM_SIZE` note
  `GetWindowPlacement`'s `rcNormalPosition` and the `SW_SHOWMAXIMIZED` show state, so a
  maximized, snapped or minimized window records its restored rectangle rather than the
  one it borrows from the monitor. A recreated window is shown with `SW_SHOWMAXIMIZED`
  when the stored show state says maximized. `IsWindowArranged` (snapping) has no SDK
  header declaration, so it is taken from `user32.dll` by name. `doc/config.md`.
- `WM_SIZE` → `render_resize()` + `ui_invalidate()`. `WM_DPICHANGED` re-fits the window
  to the rect the system suggests, which then delivers `WM_SIZE`. `WM_ERASEBKGND`
  returns 1 (the composite covers everything). `WM_PAINT` blits the composite buffer.
- `WM_MOUSEWHEEL` is the only mouse message whose `lParam` is in **screen**
  coordinates; it is converted with `ScreenToClient` before use.
- A left press takes mouse capture (`SetCapture`), so a drag keeps panning while the
  pointer is outside the window. `WM_CAPTURECHANGED` ends the drag only when capture
  really went to another window.
- `WM_CHANGE_WATCH` (`WM_APP + 1`) comes from the change watch: `wParam` is the
  `WatchAction`; the handler reloads the unit or steps off a file that is gone
  (`doc/watch.md`).
- `WM_CLOSE` takes the window and its controls with it; `WM_DESTROY` ends the loop.
  `WM_QUERYENDSESSION` writes the session file (geometry, shown media, view order) when
  `reopen-after-restart` is on, saves the config only when a key other than the window
  geometry changed, and returns `TRUE` (`doc/session.md`).
- `WM_MOUSEMOVE`/`WM_MOUSELEAVE` open/close the touchpad raw-input hook; `WM_INPUT`
  passes the raw report to `touchpad.c`. Leave tracking is armed on the window the
  pointer is on - the media pane when it covers it (`doc/touchpad.md`, `doc/gpu.md`).
- `WM_DROPFILES` hands the shell's file list to `drop_shell_files()`; the window is
  also registered as an OLE drop target. A drop re-initializes the content exactly
  as a command-line file does (`doc/drop.md`).

## The composite buffer

`Render` is an instance: `render_init()` builds its buffers in the owning window,
`window_render(win)` hands it out. Each instance keeps a top-down 32-bit BGRA DIB, the
**world** — client area plus `PAN_MARGIN` (256) device px of slack on every side. A
**viewport** the size of the client area sits inside it at `_viewport_x`/`_viewport_y`;
that viewport is the scene.

```
render_stage()   apply pipeline stages -> pane overlay text -> bar band -> the unit's panes
                 (display background around the media rect, media composited over the
                 media background inside it, side B's pane over its area, the
                 "Loading..." text of every side still decoding; on a pane the device draws,
                  that text is the pane's overlay, set before the composite) ->
                 display background where nothing was painted
render_commit()  one BitBlt of the viewport to the window; with the media's own
                 type set to `d3d11` and a picture queued, the media pane's swap chain is presented too
render_refine()  finish a linear downsample row by row, then commit
ui_invalidate()  render_resize(if needed) + stage + commit + refine + ui_bar_repaint
render_poll()    apply stages + harvest the frames the items produced
```

`window_loop` (`src/app/window.c`) calls `render_poll` at the frame boundary, reached
when the frame on screen has run out of its hold, and on a `WM_APP` frame nudge from a
loader thread (`doc/loaderthread.md`): a paused item has no boundary, so the frame its
seek queued is taken by that nudge. A repaint for any other reason applies stages only
(`render_apply_stages`) and never takes a frame. A `WM_APP` carrying
`LOADER_NUDGE_PRELOAD` repaints nothing: it only runs `split_preload_sync()` on the
pipeline, which starts the nearest empty preload slot (`doc/split.md`). The item the boundary belongs to is
`render_paced_media()`: the unit's own side while its playback runs, the backdrop
painting its pane when it does not — a video decoding behind a backdrop is paced by
its own clock, so its frames come off the decoder before the pane takes them. It is
read from the pipeline again after the pending messages are dispatched and before the
tick: a dispatched message can retire the item, and a boundary for the item that
replaced it is armed by the next pass. The
boundaries are counted from one anchor QPC reading plus the exact holds; the QPC ticks
elapsed between two of them are fed to that item as elapsed time, and the part of them
shorter than a millisecond is carried to the next boundary in ticks (`doc/anim.md`,
`doc/video.md`).

A stage writes the viewport pixels it needs: the band is painted whole by every
composite, the display area around the media rect keeps what the item last painted unless the
rect, the display area, the viewport or the display colour changed (`doc/media.md`),
`split_composite()` or `media_composite()` paints the media above it (`doc/split.md`),
and the status text overwrites the band. Nothing is painted under the media — media and
media background blend in the same write.

With the media's type set to `d3d11` and a device available, `media_composite()` leaves the media
rect alone: it is a child window of the main window drawn by a Direct3D 11 swap chain,
and the window's `WS_CLIPCHILDREN` keeps the composite blit from covering it. The
renderer is built once per `Render` and kept even while the switch is off, so the
texture ids it handed out stay valid; while the switch is off the pane is hidden and
the media rect is composited as usual (`doc/gpu.md`).

Each instance owns one `MediaSplit`, prepared by `render_init()` for its window and that
window's `ViewOrder`. `render_show(path)` puts a unit on it and writes the title bar and
the status text: the basename of the file the pipeline is on — the title bar follows
`window-title` (`doc/config.md`) — or `no media loaded` when it holds none;
`render_clear_display()` empties it with `split_clear()` and restores the
placeholder.
Each pane is painted by the unit's own side as soon as that side has something to show
(pixels, vector geometry or a pane), and by the media object of the unit it replaced
while it does not. `render_media()`, `render_split()` and `render_textview()` hand out
the media in the media pane, the pipeline, and the pane's text view. `render_reload()`
reads the unit on the pipeline from the start again (`split_reload()`): each side gets a
fresh media object and loader thread. `render_recompose()` composes the layered sides of
the unit again with the visibility their media now carries (`split_recompose()`), without
reading a file. Every media object registers the file it decodes
with its window's change watch before its loader thread starts and releases the
registration when the object goes (`doc/watch.md`).

A pan that only shifts the view slides the viewport inside the world instead of
repainting the client area: the media rect keeps its world position and only the rows
and columns the previous viewport never covered are painted; the band is painted whole.
The viewport is re-centred whenever a composite
starts from scratch, and a pan that would push it past the margin is a full composite.

The UI loop calls `render_refine()` after every dispatched message, so an interrupted
pass is never left unfinished. Pixels change only inside `render_commit()`, so a
half-composed frame is never observable. The world is heap-allocated per client size
(`render_resize()` destroys and recreates it); there is no maximum size, and a client
area of 0 (minimised) keeps the last usable buffer. `test_render_buffer_size()` reports
the viewport. If the allocation fails, `_scene_pending` is cleared so nothing can be
committed. A status text that cannot be converted to wide characters is dropped and
reported through `util_set_error()`; the rest of the scene is still composited.

Counters make "exactly one render pass" an assertion: they exist only in builds
that carry the self-test suite.
`test_render_composite_count()`, `test_render_commit_count()`,
`test_render_blit_count()` (whole-window BitBlts only), `test_render_pending()`,
`test_render_buffer_size()`, `test_render_status_text()`. A resize that changes the client area reallocates and
produces exactly one composite and one commit; a request for the size already in place
produces none. `WM_PAINT` blits add to the blit count without committing, so
`blits >= commits`.

## Refining a linear downsample

A linear downsample averages many source pixels per screen pixel — too slow to wait
for. When `scale_method_for` selects `KERNEL_LINEAR` for shrinking media,
`media_composite` paints the **nearest** sample instead (the source pixel at the cell
centre, the same point the average covers — `doc/scale.md`), and `render_refine()`
produces the exact averages afterwards, walking the visible media rows of the item's
`MediaRefine` object (one per `Media`):

- each row is computed into the composite buffer and marked in the destination-cell
  cache; once the whole rect is exact, one `render_commit()` publishes it;
- with the pane on (`doc/gpu.md`) the composite draws the rect into a texture the
  device owns: every cell starts at its nearest source texel, and
  `render_refine()` averages one row at a time with the shader's `area` mode,
  presenting the frame again with `gpu_refresh()` as rows become exact. Nothing
  is copied back to the CPU. A pass for the same picture at the same zoom carries
  the cells its old rect and the new one share, so a pan keeps the rows already
  averaged and only the newly exposed cells come from the source;
- rows are issued in bands of `REFINE_DEVICE_BAND` and the band is fenced with
  `gpu_wait()` (`doc/gpu.md`): a queued draw costs the UI thread microseconds, so
  without the fence the pass runs to the end before any input is seen;
- before every row (a band on the device) `render_input_pending()` looks for a UI
  message in the queue (keys, mouse moves, wheel, button presses, `WM_COMMAND`,
  `WM_APP`, a pending repaint); if input is waiting the pass stops where it is,
  leaving the rows already drawn as they are. The UI loop dispatches it and calls
  `render_refine()` again, so the pass continues from the row it stopped at; if the
  input moved the camera, the following composite records a fresh job from the first row.
- every `media_composite()` starts by discarding the outstanding job, so rows queued for
  a buffer that no longer has them are never written. A job outliving its composite is
  clipped to the buffer it is drawn into.

So a pan or zoom shows an immediate, slightly blockier picture that becomes exact when
the user stops moving. Refinement does not run for a nearest downsample, an upscale, or
media that is not resized. `test_render_refine_rows()`, `test_render_refine_cells()` and
`test_render_refine_aborts()` count sampled rows/cells and aborted passes; none of them
counts toward `test_render_blit_count()`.

`test_frame_capture()` (`src/app/tests/test_frame.c`) copies the visible buffer as BGRA
(DIBs are opaque, alpha 255): exactly what the BitBlt delivers, even though the self-test
never shows the window. `test_frame_paint()` writes an opaque block into that buffer at
viewport coordinates. GDI child controls are drawn by Windows, not the composite, so
they are asserted through their `HWND`s.

## Control bar

Real GDI child controls — `BUTTON` for actions, `msctls_trackbar32` (`TBS_HORZ`) for
seek and volume — so accessibility sees them and the harness can click them with
`BM_CLICK`. `UIBar` is an instance: `ui_bar_init()` builds it in the owning window,
`window_bar(win)` hands it out. Controls are created once with the window and laid out
by the composite, so they always match the painted band. The module is two files:
`ui_bar.c` (the controls and their layout) and `ui_bar_paint.c` (their faces).

Buttons are `BS_OWNERDRAW`. Each carries a **stamp** (shown, enabled, hot, width,
height, label text) and `ui_bar_repaint()` redraws only controls whose stamp changed, so an
animation frame does not repaint the band. A button face is painted into its own
`CreateDIBSection` memory DC and copied with one `BitBlt`; `WM_ERASEBKGND` is answered
with 1 so the control is never cleared before its face lands.

The face itself is the system theme's `Button` class: `OpenThemeData` on the window,
`DrawThemeBackground` per state, `CloseThemeData` at `ui_bar_fini()`. Those three are
not linked — `uxtheme_require()` (`src/app/dynlib/uxtheme.c`) `LoadLibrary`s
`uxtheme.dll` on the first face painted. Without the binding the theme handle stays
NULL and the face is a flat `COLOR_3DFACE` fill framed in `COLOR_3DSHADOW`
(`COLOR_3DSHADOW` pressed, `COLOR_3DLIGHT` disabled).

| slot | control | command |
|---|---|---|
| `SLOT_PREV` / `SLOT_NEXT` | buttons | `CMD_PREV` / `CMD_NEXT` |
| `SLOT_FULLSCREEN` | button | `CMD_TOGGLE_FULLSCREEN` |
| `SLOT_PLAYPAUSE` | button ("Play"/"Pause") | `CMD_PLAY_PAUSE` |
| `SLOT_SEEK` | horizontal track bar | seek position |
| `SLOT_TIME` | lettered button, no glyph: `mm:ss / mm:ss` | `CMD_TIME_LABEL_MODE` |
| `SLOT_ZOOMFIT` | button, labelled "Auto-fit", "Fit", "Fill", "100%" or the current percentage; its glyph is the zoom rule in effect (`cmd-zoom-auto`, `-fit`, `-fill`, `-hundred`), and a custom level adds that level's number lettered to the right of the custom glyph | `CMD_ZOOM_CYCLE` |
| `SLOT_ZOOMIN` / `SLOT_ZOOMOUT` | buttons "+"/"-" | `CMD_ZOOM_IN` / `CMD_ZOOM_OUT` |
| `SLOT_VOLUME` | horizontal track bar | volume; `CMD_VOLUME_UP`/`CMD_VOLUME_DOWN` step it, `CMD_VOLUME_MUTE` silences it without moving it |
| `SLOT_LAYERS` | button, glyph `cmd-layers`, labelled "Layers" | `CMD_LAYERS` |

A control's `WM_COMMAND` id is `UI_BAR_CONTROL_ID(slot)` = `slot + 1`.

The zoom button paints the glyph of the rule its media is under: `cmd-zoom-auto`,
`cmd-zoom-fit`, `cmd-zoom-fill`, `cmd-zoom-hundred`, or `cmd-zoom-custom` for a level of
its own, whose number is lettered to the right of the glyph in half `ui-font-size` (never
below 8 logical px), inked against the face like a glyph. `ui_bar_zoom_mode_boxes()`
returns the glyph and text boxes; when both cannot fit, the glyph shrinks to 10 logical
px before the number is dropped.

Visibility = config rule **and** media kind. Fullscreen uses `fullscreen-bar-visibility`,
outside it `control-bar-visibility`; both take the same three modes:

| mode | bar shown when |
|---|---|
| `never` | never |
| `video+animation` | no media loaded yet, or the loaded media is animated |
| `always` (default for `control-bar-visibility`) | always |

`fullscreen-bar-visibility` defaults to `never`.

Which controls the band contains is decided per composite: Prev/Next/Fullscreen always;
Play/Pause only for media that can actually play (`ui_bar_playable()` = animated media
whose current frame has a finite delay); Seek for any animated media; the Time label for
playable media only (a multi-resolution icon has a seek bar for its entries but no run);
the three zoom controls for anything not pure text; Volume only when the item on screen is
a video with a sound stream — `ui_bar_has_audio()` asks that item's decoder, so the
control follows the media rather than outliving it. The layer button appears only when
the item on screen has layers (`media_layer_count(item) > 0`), the same rule that puts
the `layers` entry in the right-click menu. When that item's visibility differs from the
file's own (`media_layers_differ_from_file()`), the button's glyph carries the
`cmd-layer-mark` disc in its top-right corner; `ui_bar_layer_marked(bar)` reports it.

The Time label of an animation reads `frame / total frames` — 1-based frame numbers,
`anim_current_frame() + 1` and `anim_frame_count()`, the frame zero-padded to the width
of the total — everything else reads `mm:ss / mm:ss`
(whole seconds, truncated) with the length of the run after the slash
(`video_duration_ms()`) and, before it, either the position reached (`video_position_ms()`)
or, marked with a leading `-`, what the run still has, as `time-label-mode` says. A click on it flips the mode and re-renders. It is lettered in
`ui-font`/`ui-font-size` at the window's DPI (`ui_bar_label_font()`), inked against the
face like a glyph.

Prev/Next are enabled only when a view-order neighbour exists (`vo_has_prev()` /
`vo_has_next()`, honouring `loop-vieworder`); zoom controls only when the item on screen
is viewable media (`media_can_display()`). A disabled button is `EnableWindow(hwnd, FALSE)`,
and `ui_bar_command_for_id()` answers `CMD_NONE` for a hidden or disabled slot.

`ui_bar_thickness() = dpi_scale(bar-thickness, window_dpi(win))`, 0 when hidden.
`ui_bar_band_rect(bar, client_w, client_h, &band, &media)` puts the band on the edge
`bar-position` names and returns the rest of the client area as the display area; the
thickness is measured across the edge, so it is a width for a left or right band.
`ui_bar_band_contains(x, y, ...)` tests a client point against it. Controls sit at
`x = dpi_scale(bar-pad)` along the edge, spaced by the same pad, centred across the
band. `bar-align` decides which end the controls fill from: `start` fills from the
top/left end, `end` from the bottom/right one, and for sliders `end` puts the zero
position at that far end. A control thicker than the band is kept: it is clamped to
the client edge and hangs into the display area. The Time label takes the width of its
text plus `LABEL_PAD_LOGICAL` = 6 logical px on each side (never less than
`BUTTON_MIN_LOGICAL`); a bar too short **shrinks the buttons** (down to
`BUTTON_MIN_LOGICAL` = 24 logical px) and, when even that doesn't fit, drops controls
from the end of the band — Layers, Volume, Zoom-, Zoom+, Zoom, Time, Seek, Play/Pause,
Fullscreen, Next, Prev — keeping navigation. The layer button is not part of that
fill: it is placed at the far end of the band, `UI_BAR_LAYER_GAP_LOGICAL` = 24 logical
px clear of the controls that fill it. Track bars share the length left after
the buttons; the volume bar is capped at `volume-slider-max-width` logical px and the
seek bar takes the length that frees up. `button-width`/`button-height` stay width and
height whatever the orientation; a vertical band gives the sliders a vertical track
(`TBS_VERT`). Only the Time label is turned: counter-clockwise on a left band,
clockwise on a right one, so its baseline faces the display area; glyphs and the zoom
number stay upright. `test_ui_bar_control_geometry(id, ...)` reports the box
the last layout gave a control, false when it isn't in the band.

The bar also holds the play state: `ui_bar_restart_play_state()` (called when the file
on screen changes) sets it from `autoplay`, `ui_bar_toggle_play_pause()` flips it (a
single click on the media does the same), `ui_bar_set_playing(bar, want)` sets it, and
the button's label and glyph follow: the button draws `CMD_ICON_PAUSE` while the run is
going and `CMD_ICON_PLAY` when it is stopped. Only media with
finite frame delays have a playing state: `ui_bar_playable()` is false for a still,
text, or frames held at `FRAME_DELAY_FOREVER` (icons, PCX pages), and the toggle then does nothing.
A preview of the same file promoted to full media is not a new file, so the user's choice
survives the promotion; the seek thumb returns to 0. Seek and volume are kept in the bar
and on the track bar (`TBM_SETRANGE`/`TBM_SETPOS`), clamped to range; a reversed range is
normalised. The seek range is `0..frames-1` for an animation and `0..duration_ms` for a
video, and `ui_bar_set_seek()` mirrors a frame change made by the seek bar or the keys.
`ui_bar_volume_step(delta)` moves the thumb by `UI_BAR_VOLUME_STEP` (10) percent and
`ui_bar_toggle_mute()` flips the mute flag. Mute is an override, not a level: while on,
`ui_bar_volume()` and the thumb still show the level and `ui_bar_effective_volume()` is 0;
setting a level clears the override.

Whether a control is shown is its `WS_VISIBLE` style bit — `IsWindowVisible()` reports
false for every child of a window never `ShowWindow`'d, so the style bit is what both
the app and the tests check. `ui_bar_fini()` (on `window_destroy()`) ends the instance,
so `test_ui_click_button()` on a control of a closed window returns false.

## The layer list

`ui_layer_menu.c` builds the list the layer button opens: a `LayerMenu` inlined in the
window, reached through `window_layer_menu(win)`, shown as a pop-up window owned by the
main window. It is created from its own class, `MediaViewerLayerMenu`, registered the
first time the list opens. Its entries are the `layers` sub-menu of the right-click menu
(`ui_menu_layer_entries()`), painted like menu items: a `COLOR_MENU` face, the entry
the pointer stands on tinted 40% towards `COLOR_HIGHLIGHT` (`ui_menu_mix()`), the layer
glyph in `COLOR_MENUTEXT` and its name lettered in `ui_menu_entry_font()`. An entry
whose visibility differs from the one the file gives carries the layer mark: the
`cmd-layer-mark` disc blended over the glyph's top-right corner.

The box is placed by the band. Along the band its edge lines up with the edge of the
button that faces away from the other controls — the right edge for a bottom band
filled from the start, the left one when the band fills from the end. Across the band
it starts at the pointer and grows towards the window centre. The position is kept
inside the client area when the client area is big enough for the list; otherwise the
list hangs out of the window.

`WM_LBUTTONDOWN` on the layer button is answered by the bar's own proc, which does not
call the stock one, so no `BN_CLICKED` arrives. The press toggles the list: a closed one
is built, given the focus and takes the mouse capture — a press the rest of the window
never sees; a standing one is closed. The popup's proc owns the pointer for that press:
its `WM_LBUTTONUP` arrives wherever the cursor is. Over an entry it flips that layer —
the same `MENU_LAYER_ID_BASE + index` dispatch the menu uses — and the list closes only
when that release is the one that opened it; a release anywhere else does nothing. The
release hands the capture back, so afterwards the list only hears the pointer while it
sits on the list, and it comes down on a press of the layer button, on `ESC`
handled by the popup itself, on `CMD_CLOSE_LAYER_MENU` (`bind-close-layer-menu`,
default `esc`) reaching the main window, on `WM_CLOSE`, or when the media on screen
has no layers. The popup's `ESC` handling is not configurable. A pointer message on the
popup arms leave tracking (`TrackMouseEvent`, `TME_LEAVE`); `WM_MOUSELEAVE` clears
the highlighted entry and cancels the request, so the next move arms it again.
A flip leaves the focus where it is — on the list, so its keys keep working; the
focus returns to the window only when the list comes down. While the list has the focus
`Up`/`Down` walk the entries, `Enter`/`Space` flip the one the cursor stands on and leave
the list open. When the media on screen changes the entries are rebuilt; a media with no
layers closes the list (`layer_menu_sync()`, run from `ui_invalidate()` and every stage
harvest).
`WM_MBUTTONDOWN` on the layer button closes the list and runs
`CMD_RESET_LAYERS`, which puts every layer back to the visibility the file gives; the
command has no binding by default (`bind-reset-layers`, `doc/config.md`).

## Input dispatch and the right-click menu

`input.c` is the single place input becomes a `Command`. Its state - press/drag
flags, separator and middle-zoom mode, and the mouse-drag gesture - is the `Input`
object inlined in the window, reached by every handler through `window_input(win)`. The tracked
modifier bits, pointer position, wheel accumulation, click/drag counts and
per-command counts are members of the same object, compiled only when the
self-test suite is (`WITHOUT_TESTS` drops them). `WM_KEYDOWN` walks the config
binding table and runs every command whose trigger matches (`doc/config.md`); `WM_KEYUP`
clears the modifier bits tracked from `VK_CONTROL`/`VK_SHIFT`/`VK_MENU` (the GUI uses
`GetAsyncKeyState`). Neither reaches `input_handle_key*` while the text pane has focus,
so the caret keeps the arrow keys (`doc/textview.md`). Pointer gestures go through the same
table: a left release, a double-click, the press or double-click of the right, middle
or X button (`XBUTTON1` = back, `XBUTTON2` = forward), and a finger lift that never
moved (tap, and double tap for a second tap of a pair - `doc/touchscreen.md`). `gesture_region()` classifies the
pointer as `AREA_SEPARATOR` (within grab distance of a split separator), one of the
two display quarters (`AREA_DISPLAY_LEFT_QUARTER`/`AREA_DISPLAY_RIGHT_QUARTER`), the
rest of the display area (`AREA_DISPLAY`, above `ui_bar_band_top` and not on the
separator) or `AREA_ANY` (the band). A binding's area suffix decides which of them it
matches; the areas are a ladder from specific to general, and a gesture runs the
bindings of the most specific area whose commands `input_command_is_possible()`
accepts - Prev needs a neighbour, zoom needs media that shows something - falling to
the area above it when none of them can run (`doc/config.md`). Bar buttons
and menu items arrive as `WM_COMMAND` and resolve by control id; every path ends in
`input_execute_command()`. The seek commands (`CMD_SEEK_BACK`/`CMD_SEEK_FORWARD`) move
along the run by `seek-step-seconds` - `video_seek` for a video, `anim_seek_ms` for an
animation - and leave the play state alone, unlike the frame-step keys.

A bar button dispatches on release; the second press of a double-click is handed to the
control as a plain press, so each release is a `BN_CLICKED`. A track bar reports
`WM_HSCROLL` instead: `LOWORD(wParam)` is the request (`TB_THUMBPOSITION`, `TB_THUMBTRACK`,
`TB_LINEUP`, ...), `HIWORD(wParam)` the thumb position, `lParam` the control's `HWND`;
`input_handle_scroll()` matches that `HWND` against the seek and volume controls and routes
the move to `anim_seek` or the volume state. The thumb position in `HIWORD` is 16 bits: a
video longer than 65535 ms puts the thumb past what the request can carry, so
`ui_bar_seek_scroll()` reads it from the control with `TBM_GETPOS` instead of the request.
A press on the bare track becomes a thumb drag
(`slider_start_drag`), so a click anywhere on the bar jumps the thumb there; the
`TB_THUMBTRACK` the grab press itself reports carries the thumb's unchanged
position and is ignored. While a thumb
drag is in progress the animation is paused and every `TB_THUMBTRACK` seeks;
`TB_ENDTRACK` restores the play state that was in effect before the grab and hands focus
back to the window, where the keyboard shortcuts live — as does every control click.

A `WM_*BUTTONDBLCLK` always falls through to its `WM_*BUTTONDOWN` handling: the double-click
message is the second press of a press-release-press pair. `WM_LBUTTONDOWN`/`WM_LBUTTONUP`
distinguish a click (no movement → play/pause) from a drag
(movement → `transform_pan` by the distance travelled); the held drag is a
one-contact `Gesture` tagged `PAN_DEVICE_MOUSE` (`src/app/gesture.c`), so its pan
steps feed pan navigation (`doc/pannav.md`). The press anchors are client
coordinates and follow the window when its client origin moves (`input_reanchor_press`),
so the `WM_MOUSEMOVE` the system injects for a window that moved under a held pointer is
no movement at all; a release with no press is ignored,
and a click inside the band is not a click on the media. A press within 4 logical px of a
split separator starts a separator drag instead (`doc/split.md`): following moves call
`split_separator_drag(render_split(), x, y)`, the release or a lost capture ends it, and no
pan or click happens. `WM_LBUTTONDBLCLK` shares the `WM_LBUTTONDOWN` case: the press
handling runs first, the double-click gesture (fullscreen by default; on a split
separator it runs the auto-positioning command instead, and never the media-only
trigger - `doc/split.md`) second, so the gesture sees the press it stands for as held:
a double-click on the media clicks twice and the
play state ends where it started. `WM_MOUSEWHEEL` zooms about the cursor, one `zoom-step` per notch — in a
split unit about the position inside the media pane, with a pointer over the description
clamped to the pane's edge — and is ignored while two fingers are on the touchpad.
`WM_MBUTTONDOWN`/`WM_MBUTTONDBLCLK` run the middle-click gesture and, above the band,
open the zoom mode: the press captures the mouse and installs the pointer itself
(`WM_SETCURSOR` is not sent while captured), every following `WM_MOUSEMOVE`
multiplies the zoom by `1 - dy * middle-zoom-step` held about the point the press
landed on — up zooms
in, down zooms out, a sideways move does nothing, and only media the composite can
draw (pixels or vector geometry) is affected. `WM_MBUTTONUP` closes the mode and
hands the capture back unless a left drag still needs it; `WM_CAPTURECHANGED` closes
it too.
`WM_RBUTTONDOWN`/`WM_RBUTTONDBLCLK` run the right-click gesture, which opens the menu only
when no command is bound to it.

`WM_SETCURSOR` over the client area sets the pointer to `input_cursor_at(win, x, y)`: the
resize cursor of the split axis on the separator, `IDC_SIZEALL` (the four-way pan arrow)
while a left press on the media is held, `IDC_SIZENS` (the up/down zoom arrow) while
the middle button is held on the media, the window's arrow everywhere else.
`WM_LBUTTONDOWN`, `WM_LBUTTONUP`, `WM_MBUTTONDOWN` and `WM_MBUTTONUP` call
`SetCursor()` with the same function: `WM_SETCURSOR` is not sent while
the mouse is captured, so the press is the only message that can install the drag pointer.

A menu is an object: `ui_menu_init(menu, owner_window)` fills it, `ui_menu_fini(menu)`
releases the popup and the font, and every call works on that instance, so several menus
can live in one process. `window.c` keeps one instance per window; `window_menu(win)` is
it and `window_menu_show(win, x, y)` is how it comes up: a right click at the pointer,
or the `bind-open-menu` key (`apps`) at the pointer when it lies inside the client
area and at the client's centre otherwise (`input.c`). The popup is rebuilt
whenever it is shown or inspected, so its entries match the media on screen.

`ui_menu.c` builds the popup from the `menu-items` layout (`doc/config.md`): each item
becomes one entry, in the order written, `-` a separator, `item:{...}` an `MF_POPUP`
header whose id is the sub-menu handle (nesting is unbounded): clicking it opens
the sub-menu and runs nothing. A command header is written again as the first
entry of its own sub-menu, where the id is `MENU_COMMAND_BASE +
Command`; the Play / pause header is the exception - its sub-menu lists `play`
and `pause` (`CMD_ICON_PLAY`/`CMD_ICON_PAUSE`), and the play state keeps only the
one of them an action is possible for. A command entry carries
`ui_menu_label(cmd)` and `icon_id_for_command(cmd)`; a quoted label carries no command
and clicking it does nothing. An entry is `MF_GRAYED` when `input_command_is_possible()`
(`input.c`, the one place that decides whether an action is available) says the state
cannot run it: no view-order neighbour, already in (or not in) fullscreen, nothing on
screen to pan or zoom (`media_can_display()`, false for a failed load), pure text where
zooming means nothing, nothing playable for Play / pause, no open rename popup or
settings window for their own commands, no file for "Open in default program"/"Reload"/"Show in Explorer"/"Rename
file"/"Copy filename"/"Copy reference"/"Move to trash". An item written with a trailing
`?` is left out entirely instead of greyed, together with its sub-menu. A greyed entry
gets no click from the system, is painted with ink dimmed towards the menu background,
and `test_ui_menu_item_enabled(menu, index)` reports it. Item ids are `MENU_COMMAND_BASE +
Command` for command entries, `MENU_LABEL_ID_BASE + n` for label-only ones and
`MENU_LAYER_ID_BASE + index` for a layer entry. A label-only entry and the error
view's "Open Externally" and "Retry" buttons dispatch nothing; a layer entry flips
that layer's visibility and recomposes the picture on the media's loader thread
(`render_recompose`, `doc/loaderthread.md`). Entries with key triggers letter the
triggers right-aligned in a second column, titlecased ("Ctrl+Shift+F11", underscores
shown as spaces); the Enter fullscreen, Exit fullscreen, Play and Pause entries also
letter the triggers of the combined command they are one half of (`bind-fullscreen`
and `bind-play-pause`); an entry that opens a sub-menu keeps
`MENU_ARROW_LOGICAL` (12) logical px free at its right edge for the arrow the system
paints there, so the column sits to the left of it. The glyph of the zoom-rule entry whose rule the
media is under sits on a tinted square (`doc/icons.md`).

The `layers` entry is the one whose sub-menu the layout does not write: it is built
from the media on screen, one entry per layer in file order, lettered with the layer's
name (or `Layer N` when the file gives none) and carrying `CMD_ICON_LAYER_ON` when the
layer is painted, no glyph when it is not. An entry - and the `layers` header itself -
whose visibility differs from the one the file gives carries the `cmd-layer-mark` disc
over its glyph (`doc/icons.md`). Its visibility is the media's own
(`media_layer_count`, `media_layer_name`, `media_layer_visible`, `media_toggle_layer`,
`doc/media.md`).

- "Copy filename" writes `heap_absolute_path(media_current_path(render_media()))` to the
  clipboard as `CF_UNICODETEXT` via `copy_to_clipboard()` (`stubs.c`).
- "Copy reference" (`reference.c`) writes the same path in double quotes plus the position
  inside the file — an animation's 1-based frame number (`:45`), a video's playback position
  (`:45s`, `:1m10s`; nothing when its decoder failed), a text pane's selection or caret line —
  and for a split unit both sides: `"<media>, <text>"`.
- "Move to trash" (`trash.c`) asks `confirm_yes_no()`, then hands every file of the unit on
  screen (side A and, when present, side B) to `move_to_trash()`, i.e. the Recycle Bin
  (`FOF_ALLOWUNDO`). Both files leave the view order as unresolved entries and the display
  steps to the next live unit, backwards if nothing is live ahead; when nothing is live,
  `render_clear_display()` leaves the display area empty with `NO_MEDIA_MESSAGE`.

In self-test mode neither the popup nor the move happens: the question lands in
`test_last_confirm_text()`, the paths in `test_trash_path(i)`, and
`test_stubs_set_confirm_answer(bool)` decides the answer. The menu is still built, and
`test_ui_menu_invoke(menu, index)` posts exactly the `WM_COMMAND` a real click would send —
for a greyed entry or a header, nothing, and the call returns false.

## The About window

`window_toggle_about()` (`window.c`) is the only way in: the About window has no menu
entry and no button. The app keeps its HWND (`Application::_about`), NULL while the
window is closed: `app_about_open(app, owner)` creates it and `app_about_close(app)`
destroys it, and a handle whose window is gone is dropped by `app_about_window()`.
`window_destroy()` and the owner's `WM_CLOSE` close it, so it never outlives its owner.

It is a top-level owned window of its own class, driven by the same message loop as the
main window (`WM_DESTROY` posts no quit). `WM_CREATE` allocates the `AboutWindow`
object, keeps it in the window's `GWLP_USERDATA` and builds the dialog once: the notice
control, the band's DC, the fonts and the first layout; `WM_DESTROY` frees the object.
Only the header band — the application icon at
the left, `APP_NAME` and `built __DATE__ __TIME__` lettered beside it — is composited,
into an off-screen DIB the size of the band, and blitted on `WM_PAINT`; the same
`WM_PAINT` fills the rest of the client area with the display background, and
`WM_ERASEBKGND` is answered with 1. The notices are a standard `EDIT` control
(`WS_VSCROLL | ES_MULTILINE | ES_READONLY`), a child of the window, so `WS_CLIPCHILDREN`
keeps the composite from painting over it; `WM_CTLCOLORSTATIC` gives it the window's own
background and text colour instead of the system's.

`WM_SIZE` re-runs the whole layout: the icon box is `min(64 logical px, client/3)`, the
header band is the taller of the icon and the wrapped name + stamp plus the padding, and
the notice area is the rest of the client area minus the padding — never smaller than 1x1.
The band is capped at `client_h - pad`, so the notice area never leaves the window. Both
header texts are drawn with `DrawText` (`DT_WORDBREAK`), so a narrow window wraps them and
the band grows with the wrapped height. Fonts are made with the window and only remade on
`WM_DPICHANGED`, which also repositions the window to the suggested rect. Colours come
from `display-background` and `text-color`, fonts from `ui-font`/`font-size`.

The notices are the TEXT resource `RID_ABOUT_NOTICES` (`res.rc`, from
`src/app/about_licenses.txt`), read with `FindResource`/`LoadResource`/`LockResource` and
widened to UTF-16. `ESC` and `F1` are handled by the window and by a subclass of the
notice control, so the key closes it even when the text area holds the focus.

## The settings window

`window_toggle_settings()` (`window.c`) opens it: `CMD_SETTINGS` (Ctrl+P) and the
menu entry "Settings..." run it, `CMD_SETTINGS_CLOSE` and ESC close it. There is one
settings window per app: the app keeps its HWND (`Application::_settings`), NULL while
the dialog is closed. `app_settings_open(app, parent)` creates a window owned by
`parent` (or a standalone one when `parent` is NULL) and returns its `SettingsWindow`
object, `app_settings_close(app)` destroys it; a handle whose window is gone is dropped
by `app_settings_window()`, so a dialog closed by its title bar is never reported as
open. `settings_window_current(app)` returns the object of the dialog `app` has open,
NULL while it is closed. Being an owned window, the system destroys the dialog together
with its owner.

It is a top-level owned window of its own class, driven by the same message loop as the
main window (`WM_DESTROY` posts no quit), and laid out in logical (96 dpi) pixels scaled
by `dpi_scale`: a tab strip, a page window and a footer with the status line, the
Apply/Save/Cancel buttons and, above them, up to `SET_MAX_WARN` warning lines that grow
the band upward. `WM_CREATE` allocates the `SettingsWindow` object, keeps it in the
window's `GWLP_USERDATA` and creates every window of the dialog once: the strip, the page,
the footer buttons and one control per config key; `WM_DESTROY` frees the object. Layout
never creates or destroys a control; it measures the bands and moves the existing windows.
Apply posts `WM_SETTINGS_CHANGED` to the owner window, which repaints. The strip is a `WC_TABCONTROL`
(`SysTabControl32`) common control with `TCS_MULTILINE`, initialized with
`InitCommonControlsEx` (`ICC_TAB_CLASSES`); `TCN_SELCHANGE` picks the page, the control's
item rectangles give the strip height. The page is a child window of class
`SETTINGS_PANEL_CLASS` (`MediaViewerSettingsPanel`, `ui_settings_panel.c`) with
`WS_CLIPCHILDREN | WS_VSCROLL`: every row control is its child, the labels and swatches
are painted by it, and its scroll bar is the window's own.
`ui_settings_page.c` measures and places the page rows, `ui_settings_paint.c` draws the
bands, the status text and the owner-drawn faces. `WM_ERASEBKGND` is answered
with 1 and `WM_PAINT` fills the client area.

Every page comes from the config key table: the tabs are its `tab` field, the headings its
`section` and `sub` fields. A heading is lettered in the bold heading font at the panel
padding; on a page with headings every option label starts `SET_INDENT` logical pixels
further in. "All settings" lists every key in the table sorted by name,
including keys with no tab of their own, with a filter edit that keeps the keys whose name
contains the given text. Control per kind: checkbox for bool, `CBS_DROPDOWNLIST` combobox
for enum, single-line `ES_AUTOHSCROLL` edit for int, float and colour, multiline
`ES_MULTILINE | ES_WANTRETURN | ES_AUTOVSCROLL` edit for the menu layout and the
view-order list - a multiline edit wraps at its own width and its row is `SET_TALL_H`
logical pixels tall, every other row `SET_ROW_H`,
an owner-drawn button lettered with its face name for a font key,
one owner-drawn chip per trigger of a binding key —
clicking a chip removes that trigger. An int edit also gets an `UPDOWN_CLASSW`
up-down control (`UDS_SETBUDDYINT | UDS_ARROWKEYS | UDS_NOTHOUSANDS`) as its buddy:
`UDM_SETRANGE32` gives it the key's range (`INT_MIN`/`INT_MAX` for a key with none)
and `UDM_SETPOS32` moves it to the staged value whenever the edit is written; every
position it takes it writes into the edit, which stages it like a typed value.
A control spans the row from its label to the edge of
the control column; a swatch, the arrows or the chips of a binding share that column and take their space
off the control, so the last of them ends at the glyph band - a trigger chip that does not fit
the column is not shown. Every page reserves the same band at its right edge for
the revert and reset icons. Every value control carries `WS_TABSTOP` and no edit
filters or drops a typed character. Booleans use a plain `BS_AUTOCHECKBOX`; the system
draws its face, and the page answers `WM_CTLCOLORBTN` with the page brush and the text
colour `text-color`, so the box sits on the page colour instead of the system gray.
A colour key has an owner-drawn preview button beside its edit; clicking it calls
`dialog_pick_color()` (`dialogs.c`, `ChooseColorW` from a lazily loaded `comdlg32.dll`)
and stages the returned colour. Clicking a font button calls `dialog_pick_font()`
(`ChooseFontW` from the same dll) and stages the face it returns.
A dropdown is created `item * (options + 2)` tall - one row per option plus one for
the selection field - so the dropped list holds every enum value without a scroll bar.
Every control of every key is created once, in `WM_CREATE`, and kept for the lifetime of
the dialog; the page layout is the only place that decides which of them are shown,
by tab and filter, and a page change resets the scroll offset to 0, so a new page starts
at its top. Every listed key always has a row, placed at its row position shifted by the
scroll offset and clipped by the page window when that row is scrolled out of it. Show, hide
and move of a control go through the same `BeginDeferWindowPos`/`DeferWindowPos` entry
(`SWP_SHOWWINDOW`/`SWP_HIDEWINDOW` with the geometry), so a whole page changes in one
screen-refreshing cycle; an entry is made only when the control's state or position or
width changed. A deferral that fails ends the batch and the rest go one by one.
A value is written to a control only when its current state differs
from the staged one.
The page window's scroll bar is the standard one: it exists only when the content is taller
than the page, its width is read with `GetScrollBarInfo(..., OBJID_VSCROLL, ...)` and reserved
from the content column (zero when the system draws no bar);
`SetScrollInfo(..., SB_VERT, ...)` gives it the content height as its range
(`nMax = content - 1`), the page height as its page and the scroll offset as its position, so
the thumb is as tall as the visible page. The page window handles `WM_VSCROLL`
(`SB_LINEUP`/`SB_LINEDOWN` one row, `SB_PAGEUP`/`SB_PAGEDOWN` one page, `SB_THUMBTRACK` and
`SB_THUMBPOSITION` the reported position) and `WM_MOUSEWHEEL`, which moves the page by one
row per notch in the direction of the rotation; the owner window answers `WM_MOUSEWHEEL` the
same way. A `WM_VSCROLL` whose `lParam` names a scroll-bar control — the up-down arrows of an
int key report their own movement to their owner — is ignored: only the standard scroll bar,
which sends `lParam` NULL, moves the page.

The layout runs only when something changed: tab, filter, size, dpi, any edit of a binding's
triggers, Apply, Save or Cancel set a dirty flag, and `settings_layout()` returns immediately
while it is clear.
The tab strip is re-measured only when its width or dpi changed; otherwise it is moved back to
the band it already has. Scrolling does not run it: `settings_set_scroll()` shifts the page with
`ScrollWindowEx(..., NULL, content_column, ..., SW_SCROLLCHILDREN | SW_INVALIDATE)`, which moves
the painted content and every control of the page at once; the controls are placed once and
touched again only when the tab, the filter, the dpi, the width of the content column or the
shown chips changed - a chip's count and its width, so renaming a trigger re-places it - so a
height change or a scroll leaves them where they are. Only the
bands whose geometry changed - the strip, the status band, the page - are invalidated, and the
page window paints only its update region.

Edits go to the staged copy. A rejected value is not stored and shows as a warning line
(3 at most) in the status band, above the status text; the status text is drawn from the
band's bottom minus `SET_FOOT_H` plus 6 down to the band's bottom edge, so descenders are not
clipped; the panel and its rows keep their places. A key keeps only the warnings of its latest attempt, so
a value that is accepted clears the ones its key had - a text identical to the staged one
counts as an attempt and clears them as well. Text the dialog writes into a control
itself (`_self_text`) is not an attempt: a clamped value keeps its warning. Apply commits the stage to the live
config and repaints the main window with
`ui_invalidate(window_render(owner))` and stays open; Save commits and closes
the dialog; the .ini is written when the app exits; Cancel throws the stage away and reloads it from the live config. Revert (↺)
returns one key to its applied value, reset (⊗) to its default; both sit at the right edge of
every listed row on every page - on the lifted face like the footer buttons while usable, on the band face
with half-strength ink when disabled - revert while that key's stage differs from the applied
value, reset while that key's stage differs from its default; `EnableWindow` alone does not repaint, so a
change of state invalidates the glyph. Apply, Save and Cancel are disabled while nothing is pending. Fonts follow
`ui-font`/`ui-font-size`/`font-size`, the background `display-background`, the bands
`bar-background`, the ink `text-color`; remaking the fonts hands the new handles to the
tab strip, every control and every chip. `WM_DPICHANGED` remakes the fonts and moves the
window to the suggested rect. Self-tests reach the dialog through the `test_settings_*()`
hooks in `ui_settings.h`.

The tab strip spans the whole client width; the control wraps the tabs into rows on its
own and the strip band is as tall as the rows it used. The strip is measured when its
width or dpi changes and otherwise moved back to the band height, so the band and the
control always end at the same pixel. The label column is the width of the
longest label on the page (minimum 120 logical pixels, at most three quarters of the panel),
so the controls sit right after the labels. Colour previews are framed with the band colour
so dark values stay distinguishable from the dark panel. Text is drawn with
`SetBkMode(dc, TRANSPARENT)`, and owner-drawn faces are painted into the control's own DC —
the owner's paint DC is clipped by `WS_CLIPCHILDREN`.

## The rename popup

`rename_dialog_open(win)` (`ui_rename.c`) is the only way in: `CMD_RENAME` (F2) and the menu
entry "Rename file" run it. Each window has its own popup: `rename_dialog_of(win)` returns
that window's `RenameDialog` object, NULL while it is closed, and `rename_dialog_close(popup)`
destroys its window. `RenameDialog` is built after the window exists — `WM_CREATE` is left to
`DefWindowProc`, the object is created and put in `GWLP_USERDATA` right after
`CreateWindowExW`, and `WM_DESTROY` frees it and clears the owner's `window_rename_popup`.

It is an owned window of class `MediaViewerRenameDialog`, `WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN`,
created `dpi_scale(420)` by `dpi_scale(170)` wide/tall — the size passed to `CreateWindowExW`
includes the title bar and borders, so the client area is smaller than those numbers. The
object holds the unit it renames: `_a` the media file, `_b` its description file or NULL. The
edit is prefilled with `path_basename(_a)`, gets the keyboard focus, and has everything up to
the last dot selected (`EM_SETSEL 0 .. stem length`).

Layout, in logical pixels (`pad` 14, heading 22, edit 22, buttons 92x26, error line 18, gaps
10) scaled by `dpi_scale`: heading at the padding, the `ES_AUTOHSCROLL` edit spanning the
client width minus the padding, the button row below it with Confirm at the left and Cancel
mirrored at the right edge, the error line under the buttons. `WM_SIZE` and `WM_DPICHANGED`
run it; nothing is created or destroyed there. `WM_ACTIVATE` re-focuses the edit.

Confirm is enabled while the typed name is non-empty and, for a paired unit, its extension
equals the media file's (`_stricmp`); the description file takes the typed stem with its own
extension, so a different extension means nothing. `EN_CHANGE` refreshes that state, and
`EnableWindow` alone does not repaint, so the button is invalidated with it. Confirm writes
both names with `MoveFileW`; when the second move fails the first is undone, so the unit is
exactly what it was. A refused name leaves the popup open and puts the reason in the error
line. A successful rename moves the files, re-points the view-order entries with
`vo_rename`, puts the unit back on the pipeline with `render_show` and invalidates the render.

`VK_RETURN` confirms and `VK_ESCAPE` closes, handled by the popup and by a subclass of the
edit control, so the keys work whichever control holds the focus. `WM_ERASEBKGND` returns 1
and `WM_PAINT` fills the client with `display-background`; the heading and error line use
`text-color`, the edit takes `text-color` ink on a `bar-background` brush through
`WM_CTLCOLOREDIT`, and the owner-drawn button faces are `bar-background` brightened by 40 per
channel, dimmed to plain `bar-background` with half-strength ink when disabled. In self-test
mode `ShowWindow` is skipped; the suite reaches the controls through the `test_rename_*()`
hooks in `ui_rename.h`.
