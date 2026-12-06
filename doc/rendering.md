# Window shell & rendering pipeline

`window.c`, `render.c`, `ui_bar.c`.

## Window

- `SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)` is
  called before the window is created, so every measurement is in device pixels.
- `window_dpi()` = `GetDpiForWindow(hwnd)`; it is read at use time, never cached.
  All config sizes are **logical** (96 dpi) and converted with
  `dpi_scale(logical, dpi) = logical * dpi / 96`.
- `window_set_size(w, h)` makes the **client** area exactly `w x h` device px: it
  measures the non-client border and adds it, retrying up to 3 times. Values
  below 1 are clamped to 1. `window_set_size_logical()` scales first. The
  correction attempts are shielded from rendering, and a render pass is issued
  only when the client area actually changed. Windows clamps the geometry of a
  captioned window (a request for 1x1 ends up at the OS minimum, e.g. 176x1 on
  this machine); the app never assumes the request was honoured, it re-measures.
- The window is created with `WS_CLIPCHILDREN`, so the composite blit (which
  covers the whole client area) cannot paint over the control-bar buttons.
- Fullscreen is a **toggle** (`window_toggle_fullscreen()`, bound to F11 and the
  "fullscreen" bar button; a double-click on the window toggles it too, ESC always
  leaves). The style switches to `WS_POPUP` (no caption/borders) and the window
  covers the monitor. The previous position, size, style and the bar's **master
  switch** (`ui_bar_master_visible()`, not the effective visibility) are restored
  on exit: a bar that was hidden by the media rule before entering fullscreen is
  still available afterwards. The intermediate `WM_SIZE`/`WM_MOVE` messages of the
  transition are shielded from rendering, so one toggle equals one render pass.
  Fullscreen geometry is not recorded in the config.
- `WM_SIZE` → `render_resize()` + `ui_invalidate()` (one render pass).
  `WM_DPICHANGED` re-fits the window to the rect the system suggests
  (`SetWindowPos` with that rect), which then delivers `WM_SIZE`.
  `WM_ERASEBKGND` returns 1: the system never erases, the composite covers
  everything. `WM_PAINT` blits the already-composited visible buffer.
- `WM_MOUSEWHEEL` is the one mouse message whose `lParam` is in **screen**
  coordinates; the handler converts it with `ScreenToClient` before use.
- A left press takes mouse capture (`SetCapture`): the drag keeps panning while
  the pointer is outside the window, and the release ends it wherever it happens.
  `WM_CAPTURECHANGED` ends the drag only when the capture really went to another
  window, so the media never keeps following a pointer no button is held.

## Two buffers

`render.c` keeps two top-down 32-bit BGRA DIBs, both the size of the client area:

| buffer | role |
|---|---|
| stage | the scene being composed |
| visible | the scene currently on screen |

```
render_stage()   fill display background -> bar band -> media area -> status text   (stage only)
render_commit()  memcpy(stage -> visible) then one BitBlt to the window
render_refine()  finish a linear downsample row by row (stage buffer, one commit)
ui_invalidate()  render_resize(if needed) + render_stage + render_commit + render_refine + ui_bar_repaint
```

The UI message loop calls `render_refine()` after every dispatched message, so an
interrupted pass is never left unfinished.

`render_stage()` never touches the visible buffer, and `render_commit()` publishes
it in one `memcpy`. A half-composed frame is therefore never observable: the
visible content changes atomically. Buffers are heap-allocated per client size
(`render_resize()` destroys and recreates them); there is no maximum size, and a
client area of 0 (minimised) leaves the last usable buffers in place. If the stage
allocation fails, `g_pending` is cleared so no partial frame can be committed. A
status text that cannot be converted to wide characters is dropped and reported
through `util_set_error()`; the rest of the scene is still composited and
published, so the window never freezes on the previous frame.

Counters exist so "exactly one render pass" is an assertion, not an inference:
`render_composite_count()`, `render_commit_count()`, `render_blit_count()`
(whole-window BitBlts only), `render_pending()`, `render_buffer_size()`. A resize
that actually changes the client area reallocates and produces exactly one
composite and one commit; a request for the size already in place produces none.
`WM_PAINT` blits add to the blit count without committing, so `blits >= commits`.

## Refining a linear downsample

A linear downsample averages many source pixels per screen pixel, which is far
slower than the user is willing to wait for. When `scale_method_for` selects
`KERNEL_LINEAR` for a shrinking media, `media_composite` paints the **nearest**
sample instead, and the exact averages are produced afterwards by `render_refine()`
(`render.c`) walking the visible media rows:

- each row is computed into the **stage** buffer and marked in the destination cell
  cache (`doc/scale.md`); the picture is published by a single `render_commit()`
  once the whole rect is exact, so a partially refined frame is never blitted;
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
`render_refine_rows()` counts the rows that sampled cells, `render_refine_cells()`
the cells sampled, `render_refine_aborts()` the passes stopped by pending input;
none of them is part of `render_blit_count()`.

`frame_capture()` copies the **visible** buffer as RGBA (DIBs are opaque, so alpha
is 255). It reflects exactly what the BitBlt delivers, and works even though the
self-test never shows the window. GDI child controls are drawn by Windows, not by
the composite, so they are asserted through their `HWND`s.

## Control bar

Real GDI `BUTTON` child windows (accessibility + clickable by the harness),
laid out by the composite so they always match the band that was painted.

Visibility = master switch **and** config rule **and** media kind:

| `control-bar-visibility` | bar shown when |
|---|---|
| `never` | never |
| `video+animation` (default) | no media loaded yet, or the loaded media is animated |
| `always` | always (unless fullscreen turns the master switch off) |

`ui_bar_set_visible(0)` is set on entering fullscreen when
`fullscreen-hides-bar` is true; it changes only the **master switch**, and the
master switch saved before entering is restored on leaving (the effective
visibility is not, so a bar hidden by the media rule before fullscreen does not
stay hidden afterwards). `ui_bar_master_visible()` reads that switch alone.

The composite paints the media area as everything above the band - the whole
client area when there is no band (`never`, or fullscreen). The media area belongs
to `media.c` (`doc/media.md`): decoded pixels, centred and clipped to it, or the
error view when a load failed. The placeholder status text is drawn there only
when the media item contributes nothing. The text is clipped to the area (a window
barely taller than the band shows a truncated line instead of text running over
the band). When the band fills the whole client area there is no media area and
nothing is drawn there.

Geometry is `ui_bar_height() = dpi_scale(config bar-height, window_dpi())`, or 0
when hidden. `ui_bar_band_height(client_h)` clamps that to the client area, so a
window shorter than the bar still paints (a 1-row client gets a 1-row band). The
band occupies rows `client_h - band .. client_h - 1`; `ui_bar_band_top()` returns
-1 when there is no band. Controls are placed at
`x = dpi_scale(bar-pad)`, `y = band_top + (band_h - button_h) / 2`, sized to the
DPI-scaled `button-width`/`button-height`, and hidden when the band is smaller
than the control. `normalize()` guarantees `bar-height >= button-height + 2*bar-pad`,
so a band can only be clamped by the window itself, never by the config.

Whether a control is shown is its `WS_VISIBLE` **style bit** - `IsWindowVisible()`
reports false for every child of a window that has never been `ShowWindow`'d, so
the style bit is what both the app and the tests check. `ui_bar_shutdown()` (on
`window_close()`) destroys the controls and clears their registry entries with
`ui_forget_control()`: the id survives, the `HWND` becomes `NULL`, and
`ui_click_button()` on a closed window's control returns 0.
