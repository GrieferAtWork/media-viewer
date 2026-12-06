# Window shell & rendering pipeline

`window.c`, `render.c`, `ui_bar.c`, `input.c`, `ui_menu.c`.

## Window

`Window` is an opaque object: `window_create(title)` allocates it, creates the
`HWND`, records the pointer in the window's `GWLP_USERDATA` and then builds the
bar, menu, pipeline, view order and pad session inside it - each sub-component
is constructed with the `Window*` and reads the `HWND` through
`window_handle(win)` when it needs it. `window_destroy(win)` releases those
components and the `HWND`. Any number of windows can exist in one process; every
other window call (`window_set_size`, `window_menu`, `window_touchpad`, ...)
takes the instance.


- `SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)` is
  called before the window is created, so every measurement is in device pixels.
- `window_dpi(win)` = `GetDpiForWindow(hwnd)`; it is read at use time, never cached.
  All config sizes are **logical** (96 dpi) and converted with
  `dpi_scale(logical, dpi) = logical * dpi / 96`.
- `window_set_size(w, h)` makes the **client** area exactly `w x h` device px: it
  measures the non-client border and adds it, retrying up to 3 times. Values
  below 1 are clamped to 1. `test_window_set_size_logical()` scales first. The
  correction attempts are shielded from rendering, and a render pass is issued
  only when the client area actually changed. Windows clamps the geometry of a
  captioned window (a request for 1x1 ends up at the OS minimum, e.g. 176x1 on
  this machine); the app never assumes the request was honoured, it re-measures.
- The window is created with `WS_CLIPCHILDREN`, so the composite blit (which
  covers the whole client area) cannot paint over the control-bar buttons.
- The title bar names the media the pipeline is on by its basename: the file the
  media pane holds, whether or not its decode is finished. The pipeline writes it
  - `render_show()` when a unit is put on it, `render_clear_display()` when the
  pipeline is gone; media objects never touch it, so a backdrop retired during a
  step cannot blank it. With no item it carries `NO_MEDIA_MESSAGE` ("no media
  loaded"), the same text an empty media area shows. `window_create(title)` takes
  the startup title (the file the app was opened with, or that message);
  `window_set_title()` updates it.
- Fullscreen is a **toggle** (`window_toggle_fullscreen(win)`, bound to F11 and the
  "fullscreen" bar button; a double-click on the window toggles it too, ESC always
  leaves). The style switches to `WS_POPUP` (no caption/borders) and the window
  covers the monitor. The previous position, size, style and the bar's **master
  switch** (`ui_bar_master_visible(bar)`, not the effective visibility) are restored
  on exit: a bar that was hidden by the media rule before entering fullscreen is
  still available afterwards. The intermediate `WM_SIZE`/`WM_MOVE` messages of the
  transition are shielded from rendering, so one toggle equals one render pass.
  Fullscreen geometry is not recorded in the config.
- `WM_SIZE` → `render_resize()` + `ui_invalidate()` (one render pass).
  `WM_DPICHANGED` re-fits the window to the rect the system suggests
  (`SetWindowPos` with that rect), which then delivers `WM_SIZE`.
  `WM_ERASEBKGND` returns 1: the system never erases, the composite covers
  everything. `WM_PAINT` blits the composite buffer.
- `WM_MOUSEWHEEL` is the one mouse message whose `lParam` is in **screen**
  coordinates; the handler converts it with `ScreenToClient` before use.
- A left press takes mouse capture (`SetCapture`): the drag keeps panning while
  the pointer is outside the window, and the release ends it wherever it happens.
  `WM_CAPTURECHANGED` ends the drag only when the capture really went to another
  window, so the media never keeps following a pointer no button is held.
- `WM_CHANGE_WATCH` (`WM_APP + 1`) comes from the window's change watch: `wParam`
  is the `WatchAction`, and the handler reloads the unit or steps the cursor off
  a file that is no longer there (`doc/watch.md`).

## The composite buffer

The pipeline is an instance (`Render`, `src/app/render.h`): `render_init()` builds
its buffers in the window that owns it, `window_render(win)` hands that instance out
and every `render_*` call works on it. Each instance keeps a top-down 32-bit BGRA
DIB, the **world**: the client area plus `PAN_MARGIN` (256) device pixels of slack
on every side. A **viewport** exactly the size of the client area sits inside it at
`_viewport_x`/`_viewport_y`; that viewport is the scene.

```
render_stage()   harvest the pipeline's stages -> bar band -> the unit's panes
                 (display background around the media rect, the media composited
                 over the media background inside it, side B's pane placed over its
                 area, the "Loading..." text of every side still decoding) ->
                 display background where the pipeline painted nothing
render_commit()  one BitBlt of the viewport to the window
render_refine()  finish a linear downsample row by row, then commit
ui_invalidate()  render_resize(if needed) + render_stage + render_commit + render_refine + ui_bar_repaint
```

Every viewport pixel is written once per stage: the band takes the bar colour,
`split_composite()` or `media_composite()` paints everything above it
(`doc/media.md`, `doc/split.md`), and the status
text overwrites the band. Nothing is painted under the media - the blend of media
and media background happens in the same write.

Each instance owns one `MediaSplit`: the pipeline it composes, stored inside the
`Render` object and prepared by `render_init()` for the window that owns it and the
window's `ViewOrder`. Putting a unit on it - `render_show(path)` - writes the title
bar with the basename of the media pane's file; `render_clear_display()` empties it
with `split_clear()` and returns the title to the placeholder. Each
pane of the pipeline is painted by the unit's own side as soon as that side has
something to show - pixels, vector geometry or a pane - and by the media object of
the unit it replaced while it does not. `render_media()`, `render_split()` and
`render_textview()` hand out the media in the media pane, the pipeline and the
pane's text view. `render_reload()` reads the unit already on the pipeline from the
start again (`split_reload()`): each side gets a fresh media object and a fresh
loader thread. Every media object registers the file it decodes with its window's
change watch before its loader thread starts, and releases that registration when
the object goes (`doc/watch.md`).

A pan that only shifts the view slides the viewport inside the world instead of
repainting the whole client area: the media rect keeps its world position and only
the region the previous viewport does not already hold is painted — the rows and
columns it never covered, plus the rows the viewport-bottom-anchored band moves
across (`doc/media.md`). The viewport is re-centred whenever a composite starts from
scratch, and a pan that would push it past the margin is one full composite.

The UI message loop calls `render_refine()` after every dispatched message, so an
interrupted pass is never left unfinished.

The window's pixels change only inside `render_commit()`, so a half-composed
frame is never observable. The world is heap-allocated per client size
(`render_resize()` destroys and recreates it); there is no maximum size, and a
client area of 0 (minimised) leaves the last usable buffer in place. `test_render_buffer_size()`
reports the viewport, i.e. the client area. If the allocation fails, `_scene_pending`
is cleared so nothing can be committed. A status
text that cannot be converted to wide characters is dropped and reported through
`util_set_error()`; the rest of the scene is still composited and published, so
the window never freezes on the previous frame.

Counters exist so "exactly one render pass" is an assertion, not an inference:
`test_render_composite_count()`, `test_render_commit_count()`, `test_render_blit_count()`
(whole-window BitBlts only), `test_render_pending()`, `test_render_buffer_size()`. A resize
that actually changes the client area reallocates and produces exactly one
composite and one commit; a request for the size already in place produces none.
`WM_PAINT` blits add to the blit count without committing, so `blits >= commits`.

## Refining a linear downsample

A linear downsample averages many source pixels per screen pixel, which is far
slower than the user is willing to wait for. When `scale_method_for` selects
`KERNEL_LINEAR` for a shrinking media, `media_composite` paints the **nearest**
sample instead - the source pixel at the centre of the cell, the same point the
average covers (`doc/scale.md`) - and the exact averages are produced afterwards
by `render_refine()`
(`render.c`) walking the visible media rows of the item's `MediaRefine` object
(`src/app/media_refine.h`, one per `Media`):

- each row is computed into the **composite** buffer and marked in the destination
  cell cache (`doc/scale.md`); once the whole rect is exact a single
  `render_commit()` publishes it;
- before every row `render_input_pending()` looks for a UI message in the queue
  (`PM_QS_INPUT | PM_QS_PAINT | PM_QS_SENDMESSAGE | PM_QS_POSTMESSAGE`: keys,
  mouse moves, wheel, button presses, `WM_COMMAND`, `WM_APP`, a pending repaint);
- if input is waiting the pass stops where it is. The UI loop dispatches that
  input and calls `render_refine()` again - after every dispatched message - so
  the pass carries on from the row it stopped at; when the input moved the
  camera, the composite that follows records a fresh job starting at the first
  row;
- every `media_composite()` starts by discarding the outstanding job, so rows
  queued for a buffer that no longer has them are never written. A job that
   outlives its composite (a resize that does not repaint) is clipped to the
   buffer it is drawn into: `render_refine()` stops at its last row and
   `media_refine_row()` at its last column.

So a pan or zoom in progress always sees an immediate, slightly blockier picture,
and the exact one appears as soon as the user stops moving. The refinement does
not run for a nearest downsample, an upscale, or a media that is not resized.
`test_render_refine_rows()` counts the rows that sampled cells, `test_render_refine_cells()`
the cells sampled, `test_render_refine_aborts()` the passes stopped by pending input;
none of them is part of `test_render_blit_count()`.

`test_frame_capture()` (`src/app/tests/test_frame.c`) copies the **visible** buffer as BGRA (DIBs are opaque, so alpha
is 255). It reflects exactly what the BitBlt delivers, and works even though the
self-test never shows the window. GDI child controls are drawn by Windows, not by
the composite, so they are asserted through their `HWND`s.

## Control bar

Real GDI child controls - `BUTTON` for the actions, track bars
(`msctls_trackbar32`, `TBS_HORZ`) for seek and volume - so the accessibility layer
sees them and the harness can click them with `BM_CLICK`. A bar is an instance
(`UIBar`, `src/app/ui_bar.h`): `ui_bar_init()` builds it in the window that owns it,
`window_bar(win)` hands that instance out and every `ui_bar_*` call works on it. The
controls are created once with the window and laid out by the composite, so they
always match the band that was painted.

Buttons are `BS_OWNERDRAW`. Each one carries a **stamp** - shown bit, enabled bit,
hot bit and its width/height - and `ui_bar_repaint()` redraws only the controls
whose stamp changed, so an animation frame does not repaint the band. The face of a
button is painted into its own `CreateDIBSection` memory DC and copied to the
control with a single `BitBlt`; `WM_ERASEBKGND` is answered with 1, so the control
is never cleared before its face lands.

| slot | control | command |
|---|---|---|
| `SLOT_PREV` / `SLOT_NEXT` | buttons | `CMD_PREV` / `CMD_NEXT` |
| `SLOT_FULLSCREEN` | button | `CMD_TOGGLE_FULLSCREEN` |
| `SLOT_PLAYPAUSE` | button ("Play"/"Pause") | `CMD_PLAY_PAUSE` |
| `SLOT_SEEK` | horizontal track bar | seek position |
| `SLOT_ZOOMFIT` | button, labelled "Auto-fit", "Fit", "Fill", "100%" or the current percentage | `CMD_ZOOM_CYCLE` |
| `SLOT_ZOOMIN` / `SLOT_ZOOMOUT` | buttons "+"/"-" | `CMD_ZOOM_IN` / `CMD_ZOOM_OUT` |
| `SLOT_VOLUME` | horizontal track bar | the volume level; `CMD_VOLUME_UP` / `CMD_VOLUME_DOWN` step it, `CMD_VOLUME_MUTE` silences it without moving it |

The `WM_COMMAND` id of a control is `UI_BAR_CONTROL_ID(slot)`, i.e. `slot + 1`.

Bar visibility = master switch **and** config rule **and** media kind:

| `control-bar-visibility` | bar shown when |
|---|---|
| `never` | never |
| `video+animation` (default) | no media loaded yet, or the loaded media is animated |
| `always` | always (unless fullscreen turns the master switch off) |

Which of the controls the band *contains* is decided per composite by the media:
Prev/Next/Fullscreen are always there when the bar is; Play/Pause only for media
that can actually play (`ui_bar_playable()` = `media_is_animated(render_media())` and the frame
on screen has a finite delay), Seek for any animated media
(`media_is_animated(render_media())`, i.e. an animation opened by `anim.c`); the three zoom
controls for anything that is not pure text; Volume only for media
with audio (`test_ui_bar_media_has_audio()`).

Prev/Next are **enabled** only when a neighbour exists in the view-order
(`vo_has_prev()`/`vo_has_next()`, which honour `loop-vieworder`); the zoom
controls only when the item on screen is viewable media (`media_can_display(render_media())`).
A disabled
button is `EnableWindow(hwnd, FALSE)`, and `ui_bar_command_for_id()` answers
`CMD_NONE` for a hidden or disabled slot, so a `WM_COMMAND` carrying its id does
nothing.

Geometry is `ui_bar_height() = dpi_scale(config bar-height, window_dpi(win))`, or 0
when hidden. `ui_bar_band_height(client_h)` clamps that to the client area, so a
window shorter than the bar still paints (a 1-row client gets a 1-row band). The
band occupies rows `client_h - band .. client_h - 1`; `ui_bar_band_top()` returns
-1 when there is no band. Controls sit at `x = dpi_scale(bar-pad)`, spaced by the
same pad, vertically centred in the band (`y = band_top + (band_h - button_h) / 2`).
A control taller than the band is not drawn at all. A window too narrow for the
band **shrinks the buttons** (down to `BUTTON_MIN_LOGICAL` = 24 logical px) and,
when even that does not fit, drops the controls at the end of the band - Volume,
then Zoom-, Zoom+, Zoom, then Seek, Play/Pause, Fullscreen, Next, Prev - keeping
navigation. `test_ui_bar_control_geometry(id, ...)` reports the box the last layout
gave a control, false when the control is not in the band. Track bars share whatever
width is left after the buttons.
`normalize()` guarantees
`bar-height >= button-height + 2*bar-pad`, so a band can only be clamped by the
window itself, never by the config.

The bar also holds the play state: `ui_bar_restart_play_state()` - called by the
media model when the file on screen changes - sets it from the `autoplay` config,
`ui_bar_toggle_play_pause()` flips it (a single click on the media does the same)
and the Play/Pause button's label follows it. Only media whose frames have a
finite delay has a playing state - `ui_bar_playable()` is false for a still image,
text, or media whose frames are held `FRAME_DELAY_FOREVER` (icons), and the toggle then
changes nothing. A preview of the same file promoted to the full media is not a
new file, so what the user chose for it survives that promotion - and the seek
thumb returns to 0. Seek and volume
are kept both in the bar and on the track bar (`TBM_SETRANGE`/`TBM_SETPOS`),
clamped to their range; a reversed range is normalised to min..max. The seek range
is `0..frames-1`, set when an animated item is opened,
and `ui_bar_set_seek()` mirrors a frame change made by clock or keys. Volume has
discrete actions too: `ui_bar_volume_step(delta)` moves the thumb by
`UI_BAR_VOLUME_STEP` (10) percent and `ui_bar_toggle_mute()` flips the mute flag.
Mute is an override, not a level: while it is on, `ui_bar_volume()` and the thumb
still show the level and `ui_bar_effective_volume()` is 0; setting a level
(`ui_bar_set_volume`, a thumb drag, a step) clears the override.

Whether a control is shown is its `WS_VISIBLE` **style bit** - `IsWindowVisible()`
reports false for every child of a window that has never been `ShowWindow`'d, so
the style bit is what both the app and the tests check. `ui_bar_fini()` (on
`window_destroy()`) ends the instance, so `test_ui_click_button()` on a
control of a closed window returns false.

## Right-click menu and input dispatch

`input.c` is the single place input becomes a `Command`. `WM_KEYDOWN` walks the
whole config binding table (`bind-prev`, `bind-zoom-in`, ...) and runs every
command whose trigger matches; `WM_KEYUP` clears the modifier bits tracked from
`VK_CONTROL`/`VK_SHIFT`/`VK_MENU` (in the GUI `GetAsyncKeyState` supplies them
instead). Neither reaches `input_handle_key*` while the text pane holds focus -
`textview_is_focused(render_textview())` (`doc/textview.md`) - so the caret keeps the arrow keys. Mouse gestures go through the same table: a left release, a
double-click, and the press - or double-click - of the right, middle or X button
(`WM_XBUTTONDOWN`, `HIWORD(wParam)` = `XBUTTON1` for back, `XBUTTON2` for
forward) each map to a gesture; `gesture_is_on_media()` compares the pointer's y
against `ui_bar_band_top` to decide whether the gesture counts as "on the media"
or "anywhere". A bar button or a menu item arrives as `WM_COMMAND` and is resolved by
its control id; all paths end in `input_execute_command()`, so a menu entry, a key
and a gesture are the same action. A bar button dispatches on release: the second
press of a double-click is handed to the
control as a plain press, so each release of it is a `BN_CLICKED`. A track bar
control reports `WM_HSCROLL` to its parent instead of `WM_COMMAND`: `LOWORD(wParam)`
is the request (`TB_THUMBPOSITION`, `TB_THUMBTRACK`, `TB_LINEUP`, `TB_LINEDOWN`,
`TB_PAGEUP`, `TB_PAGEDOWN`, `TB_TOP`, `TB_BOTTOM`, `TB_ENDTRACK`),
`HIWORD(wParam)` the thumb position and `lParam` the control's `HWND`;
`input_handle_scroll()` matches that `HWND` against the seek and volume controls and
routes the move to `anim_seek` or to the volume state. A press on the bare track is
turned into a drag of the thumb (`slider_start_drag`), so a click anywhere on the
bar jumps the thumb to that spot. While a thumb drag is in progress the animation
is paused and every `TB_THUMBTRACK` seeks; `TB_ENDTRACK` restores the play state
that was in effect before the grab and hands the focus back to the window, where the
keyboard shortcuts live. A control click gives that
control the keyboard focus, so `WM_COMMAND` handling hands the focus back to the
window: the shortcuts keep working after any bar interaction.
`WM_LBUTTONDOWN`/`WM_LBUTTONUP` distinguish a click (no movement → play/pause)
from a drag (movement → `transform_pan` by the distance the pointer travelled); a
release with no press is ignored, and a click inside the band is not a click on
the media. A press within 4 logical px of a split-screen separator starts a
separator drag instead (`doc/split.md`): the moves that follow call
`split_separator_drag(render_split(), x, y)`, the release or a lost capture ends it, and no pan or
click happens. `WM_LBUTTONDBLCLK` runs the double-click gesture (fullscreen by
default); its release is a left click of its own, so a double-click on the media
also runs play/pause once. A middle click (`WM_MBUTTONDOWN`, `WM_MBUTTONDBLCLK`)
and an X-button press (`WM_XBUTTONDOWN`, `WM_XBUTTONDBLCLK`) are gestures too -
the X buttons are the mouse back (`XBUTTON1`) and forward (`XBUTTON2`) buttons.
`WM_MOUSEWHEEL` zooms about the cursor, one `zoom-step` per notch - in a split
unit about the position inside the media pane, a pointer over the description
clamped to the pane's edge - and is ignored while two fingers are on the touchpad; `WM_RBUTTONDOWN` and `WM_RBUTTONDBLCLK` run
the right-click gesture, which opens the menu only when no command is bound to it.
`WM_CLOSE` (the "Close app" command posts it) takes the window and every control
it owns with it, and `WM_DESTROY` ends the message loop. `WM_QUERYENDSESSION`
(the session is ending) saves a dirty config, writes the view-order to a seed
file and registers a restart command line when `reopen-after-restart` is on, then
answers `TRUE`; see `doc/vieworder.md`.
`WM_MOUSEMOVE`/`WM_MOUSELEAVE` open and close the touchpad raw-input hook: it is
registered while the pointer is on the window and removed when the pointer leaves
(`doc/touchpad.md`). `WM_INPUT` passes the raw report to `touchpad.c`, which pans and zooms with two
fingers on a precision touchpad; its repaint waits until no
further `WM_INPUT` is queued.

A menu is an object: the caller owns its storage, `ui_menu_init(menu, owner_window)`
fills it and `ui_menu_fini(menu)` releases the popup and the font, and every call -
`ui_menu_show`, `ui_menu_measure_item`, `ui_menu_draw_item`, the observables - works
on that instance, so several menus can live in one process. `window.c` keeps the
instance of its window as a static object and builds it with the window;
`window_menu(win)` is that instance and `window_menu_show(win, x, y)` is how the right-click
gesture opens it. The shortcut menu the instance holds is
rebuilt whenever it is shown or inspected, so its entries match the media on
screen; the instance also holds the font its entries are lettered in and the
count of times it has been opened.

`ui_menu.c` builds the popup in `Command` order: every command with a label,
whether or not it has a trigger. Entries the current media cannot carry - no
view-order neighbour, no fullscreen to leave, nothing on screen to pan or zoom
(`media_can_display(render_media())`, false for a load that failed as well), pure text where
zooming means nothing - are `MF_GRAYED`; "Open in default program", "Reload",
"Show in
Explorer", "Rename file", "Copy filename", "Copy reference" and "Move to trash"
are greyed only when there is no
file. A command that belongs to a dialog that is not open (the rename popup's
Confirm/Cancel) has no label and never appears. A greyed entry gets no click from
the system, is painted with ink dimmed towards the menu background, and
`test_ui_menu_item_enabled(menu, index)` reports it. Menu item ids
are `MENU_COMMAND_BASE + Command`, as are the ids of the error view's "Open
Externally" and "Retry" buttons; a bar control's id is its band slot + 1. "Copy filename"
writes `heap_absolute_path(media_current_path(render_media()))` to the clipboard as
`CF_UNICODETEXT` through `copy_to_clipboard()` (`src/app/stubs.c`), which the
self-test records instead of performing. "Copy reference" (`src/app/reference.c`)
writes the same path in double quotes plus the position inside the file - the
frame time of an animation, the selection or the caret line of a text pane - and
for a split-screen unit both sides, `"<media>, <text>"`. "Move to trash"
(`src/app/trash.c`, `delete`) asks `confirm_yes_no()` and then hands every file of
the unit on screen - side A and, when the unit has one, side B - to
`move_to_trash()`, which puts them in the Recycle Bin (`FOF_ALLOWUNDO`). Both
files leave the view order as unresolved entries and the display steps to the
next live unit, backwards if nothing is live ahead; when the order holds nothing
live, `render_clear_display()` leaves the media area empty with `NO_MEDIA_MESSAGE`.
In self-test mode neither the popup nor the move happens: the question lands in
`test_last_confirm_text()`, the paths in `test_trash_path(i)`, and
`test_stubs_set_confirm_answer(bool)` decides the answer. Nothing is drawn - there
is nothing on screen - but the menu is still built, and
`test_ui_menu_invoke(menu, index)` posts exactly the `WM_COMMAND` a real click would send,
for a greyed entry nothing at all.
