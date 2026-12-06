# Media item (`src/app/media.c`, `src/app/media_paint.c`, `src/app/media_overlay.c`, `src/app/media_refine.c`)

One media item at a time: its decoded pixels, its vector geometry, or the reason
it has neither. The decode runs on the item's own loader thread
(`doc/loaderthread.md`); this module holds what the screen currently shows and
applies whatever the loader hands back. What this module fixes is the shape of
the result: full-resolution BGRA on the heap, a rasterized-per-paint vector, or a
technical error string that the composite renders where the media would have been.

A `Media` is an opaque object: `media_create(window, path)` makes one for one file -
its decode thread comes up with it and starts on that path at once - and
`media_destroy(media)` takes the thread, the pane and the buffers with it.
`test_media_create(window, path)` is the same constructor for the self-test suite:
it returns once the decode is terminal. `render.c` holds the window's one
`MediaSplit` (`doc/split.md`), which owns the `Media` objects of the unit on screen
and the ones still painting its panes. Each side of a unit is a `Media` of its own
with a loader thread of its own.

## State

```c
struct Media {                      /* members are private to media.c (_) */
    HWND                _window;    /* [1..1] the window the item is shown in   */
    LoaderThread        _loader;    /* the thread that decodes this item        */
    Image               _pixels;    /* w, h, the BGRA buffer and its alpha flag */
    char*               _error;     /* [0..1] why the item has no pixels        */
    char*               _path;      /* [0..1] the file the pixels came from     */
    MediaFormat         _format;    MediaKind _kind;
    const Loader*       _handler;   /* [0..1] the handler that served it        */
    bool                _preview;   /* _pixels came from an embedded preview    */
    int                 _frames;    /* 1 for a still, 0 when unknown            */
    int                 _loops;     /* 0 = forever, 1 = once, N = N passes      */
    int                 _rect_x0, _rect_y0, _rect_x1, _rect_y1;  /* on-screen rect */
    long long           _content_gen;  /* bumped whenever _pixels' pixels change */

    TextView            _textview;  /* [valid_if(_kind == KIND_TEXT)] the pane
                                     of a text item                       */
    Transform           _view;      /* the zoom/pan of the pane                 */
    bool                _inherited; /* _view came from the item this one replaces */
    MediaOverlay        _overlay;   /* loading text, error view, its buttons     */
    Anim*               _anim;      /* [0..1] [lock(_anim_lock)] the playback   */

    LoaderCtx*          _vec_ctx;   /* [0..1] the context of a raster-per-paint item */
    int                 _vec_w, _vec_h;    /* the drawing's natural size          */
    Image               _vec_raster;       /* the scratch one paint rasterizes into */
};
```

The loading overlay, the error view and its "Open Externally" and "Retry"
buttons live in `src/app/media_overlay.c` and are declared in
`src/app/media_overlay.h`. A
`MediaOverlay` is an object the caller keeps storage for: `media_overlay_init(overlay)`
prepares it and `media_overlay_fini()` destroys its buttons; the drawing and
hiding calls take that instance. Every `Media` owns its own overlay
(`media_overlay(m)`) and the two handles sit in that object's private
`_open_externally_button` and `_retry_button`.

Every observable takes the item, which its caller guarantees exists:
`media_current_path(m)` (NULL when nothing is
displayed), `test_media_image(m)`, `media_error_text(m)`, `media_has_pixels(m)`,
`media_is_vector(m)` (the item carries parsed vector geometry instead of pixels),
`media_can_display(m)`, `test_media_format(m)`, `media_kind(m)`,
`test_media_open_button(media_overlay(m))`, `test_media_retry_button(media_overlay(m))`,
`test_media_image_size(m, &w, &h)`,
`test_media_display_rect(m, &x0, &y0, &x1, &y1)`, `media_is_animated(m)` (the item
on screen has a playback object), `test_media_frame_count(m)`, `test_media_loops(m)`,
`test_media_displayed_is_preview(m)`. The error slot is written with `error_set()`,
read with `error_get()` - an empty slot reads as `""`, so a test for "no error"
checks the first character, not the pointer - and released by `media_clear(m)`
together with the pixels.

`media_view(m)`, `media_overlay(m)`, `media_loader(m)` and `media_textview(m)`
hand out the item's own transform, overlay, loader thread and text pane; the pane
is NULL whenever the item's kind is not `KIND_TEXT`.

`media_create` registers the file with the change watch of its directory in the
owner window's manager before the loader thread starts, and keeps the handle; with
`watch-changes` off there is no handle (`doc/watch.md`).

## Decode and poll

| entry point | what it does |
|---|---|
| `media_create(window, path)` / `media_destroy(media)` | the item for one file: its decode starts on its loader thread at once / the thread stops and everything the item holds is released |
| `test_media_create(window, path)` | the same item, with the decode waited for before the call returns |
| `media_poll(media)` | harvest published stages and delivered animation frames during the composite pass; true when the item changed |
| `test_media_wait_loaded(media, ms)` | block until this item's decode is loaded, failed or abandoned |
| `test_media_loading(media)` | true while its decode is pending or in flight |
| `test_media_clear(media)` | retire the item: pixels, error, playback object, vector context and pane. The clearing itself is `media_clear`, static to `media.c`; `media_destroy` and the stage harvest call it. |
| `media_inherit_view(media, replaced)` | take the zoom, the pan and the zoom rule of the item this one replaces, so its first stage does not reset them |

An item decodes exactly one file: `loader_thread_init(&loader, media, window, path)`
copies the path into the loader and its thread runs that decode to a terminal state
(`doc/loaderthread.md`). There is no second request - an item that must show a
different file is a different `Media`.

Which media objects a window holds is `render.c`'s decision: it keeps one
`MediaSplit` - the window's pipeline - and `render_show(path)` puts that entry's
unit on it. A side of the unit the cursor leaves keeps painting its pane until the
side that replaces it has something to show (`doc/split.md`).

A decode abandoned by navigation publishes nothing, so the item already on screen
stays. An embedded preview arrives as its own stage with `is_thumbnail = true` and
is displayed as the media item; the full decode of the same file is a second stage
that replaces it. `_preview` records which of the two is on screen.
`media_item_present(media)` is true when a path is displayed or an error is shown.
When a stage is applied, an animated item gets its seek range (`0..frames-1`) and
`anim_create(media, stage, display, window, start_playing)` makes the playback object that
takes the stage's context (`doc/anim.md`). A stage from a raster handler carries no
pixels: its context moves to `_vec_ctx` and its `info` size to `_vec_w`/`_vec_h`.
`media_clear` retires the playback object first: it owns the item's buffers
until the decode thread's reference goes, and the vector context is closed. The
title bar is the pipeline's business, not the media object's (`doc/rendering.md`).

`media_frame_changed(media)` - called by playback whenever the pixels on screen are
a different frame - bumps the content generation (which invalidates the cached
composite scene and the destination-cell cache) and posts a repaint.

`media_create` asserts the window and the path it is given; it returns NULL only
when the item cannot be built at all - out of memory, or a loader thread that
could not be started - and the reason lands in
the calling thread's last-error slot. A decode that fails puts the decoder's message
in the item's error slot; in the GUI a start-up failure also raises a dialog
(`show_messagebox`, `src/app/util.c`).

## The "Loading..." overlay

`media_overlay_wanted(m)` is true while the item's decode is in flight past
`LOADER_OVERLAY_MS` (10 ms) and the item itself has nothing on screen yet.
`media_composite(m, ...)` draws it centred in the pane it is given;
`media_draw_loading(m, dc, pane, view_x, view_y)` draws it for a pane that is
still held by the media of the unit this item replaced (`doc/split.md`). Both end
in `media_overlay_draw_loading()`, a text run in `render_text_font()` centred in
the pane; it never covers the control bar (`doc/rendering.md`).
The run is painted twice: first one device pixel down and right in the shadow
ink, then at its own position in `text-color`. The shadow ink is the extreme
that stands farthest from `text-color` - `media_overlay_shadow_rgb()`: black
when the text colour's luminance is 128 or more, white below it.
Arming it and clearing it both post a `WM_APP` nudge (`doc/loaderthread.md`), so
the text appears and disappears without any user input.

## The decode

The item's loader thread runs `decode_media` on the path it was built with
(`doc/loaderthread.md`): probe → registry route (`doc/loader.md`) → `open` (header
only) → `load` (frame 0) → frames either streamed through an open context or cached
frame by frame by the pump → stage published. An embedded preview is published on
the way through a `preview_sink`. `LoaderOptions.stream_frames` comes from the
**Stream animations** config, and the handler's `can_seek` decides whether streaming
is possible at all.

| situation | message |
|---|---|
| empty path | `a media item needs a window and a file` |
| probe failed | the probe's own error text |
| no handler for the format | `no media handler covers <format> ("<basename>")` |
| handler has no decoder entry points | `<format> has no decoder yet (handler <name>)` |
| `open`, `load`, `first` or the decode itself failed | the decoder's last-error message |
| the decode was abandoned | no message: the item stays empty on purpose |

On success `_frames` and `_loops` hold what `open` reported.
The control-bar rule (`doc/rendering.md`) reads the item directly through
`media_item_present(media)` and `media_is_animated(media)`. The first stage a
`Media` applies resets its view and restarts the bar's play state from `autoplay`;
a preview promoted to the full media of the same file keeps both.

## Composite

`media_composite(media, dc, dst, world_w, world_h, &view_x, &view_y, client_w,
client_h, media_bottom, &pane)` is called by `render_stage()`, with `pane` the part
of the media area this item fills. `dst` is the world buffer
(`doc/rendering.md`); the function chooses where the client-sized viewport sits in
it and reports that origin through `view_x`/`view_y`. The band and the display
background come from `paint_band()`, `paint_area_background()`, `paint_span()` and
`paint_exposed()` in `src/app/media_paint.c`.

`split_rects(split, client_w, media_bottom, &pane, &text)` (`doc/split.md`) divides
the media area: for a unit the media works inside `pane`, and `render_stage()`
composites the two sides of the split one after the other; without a unit `pane` is
the whole area. The transform is told the pane's size
(`transform_note_area(media_view(media), pane.w, pane.h)`), so the rect it returns
is pane-local and is translated by `pane.x`/`pane.y` before it is clipped to the
client area. The cached scene compares pane position and size too
(`scene_matches(..., &pane)`), so a separator move invalidates it.

**Vector (svg):** when the item carries a handler context with a `raster` entry,
the composite takes that path instead. The cached scene is dropped
(`media_scene_reset()`), the band and the area background are painted, and when
there is no pane left to draw in the raster is empty and the rect is recorded as
empty. Otherwise one `raster` call fills a scratch the size of the media pane
(`pane.w x pane.h`) with the vector region that pane
shows at the current zoom, whose zoom is capped by the handler's rasterizer range.
Only the clipped media rect is blended out of that raster; outside it is the
display background. The scratch is refilled with `image_reuse`, so repeated zoom
changes keep one buffer. `_rect_*` records the visible rect; a raster failure puts
the decoder's message in the error slot and draws the error view.

**Text:** a `KIND_TEXT` item has no pixels and no raster. The composite paints the
band and the display background, then calls `media_place_pane(media, &pane)`
so the Scintilla pane covers the media area; the pane's own pixels never enter the
buffer (the window has `WS_CLIPCHILDREN`). The media rect is recorded as empty and
the error-view controls stay hidden. In a split-screen unit the pane is
placed on the text pane instead (`doc/split.md`). See `doc/textview.md`.

**Pixels:** the view model (`doc/transform.md`) is asked for the media rect in the
area, the rect is clipped to it, and the viewport is painted in one pass: the
display background everywhere outside the rect, media sampled over the media
background inside it (`doc/scale.md`), BGRA, one write per buffer pixel. `_rect_*`
records the visible rect, or all-zero when nothing of the image fits. The
error-view controls are hidden.

**Sliding the viewport:** the media rect keeps its position in the world buffer, so
a pure pan moves only the viewport. When the last composite is still valid - same
pixels, same `dw x dh`, same client size and band, same media background and bar
colour, nothing queued for refinement - and the new viewport still fits in the
world, only the region the old viewport does not already hold is painted: the rows
and columns it never covered, and the rows its bottom-anchored band moved across.
An item that carries alpha over a checkerboard never slides: the tiles are anchored
to the client origin, so the media background would move with the media.

When the config kernel is a **linear downsample**, the composite fills a cached
grid of destination cells with nearest samples and leaves the exact averages to
the item's `MediaRefine` object: `media_refine_cells()` builds the grid for the
rect about to be painted, `media_refine_grid()`/`media_refine_cell()` expose it to
the nearest pass and `media_refine_start()` queues the row-by-row pass, which
`render.c` walks through `media_refine_range()` / `media_refine_row()`
(`doc/rendering.md`). The grid covers the visible rect - so its memory follows the
window, not the media - and cells the previous view already averaged are carried
over, so a pan samples only the cells that came into view and forgets the ones that
scrolled off it (`doc/scale.md`).

Each `Media` owns its view object: `media_view(m)` is the `Transform` every zoom,
pan and rect call works on. `transform_note_media()`/`transform_note_area()` keep
it aware of the media and the area before the rect is computed;
`transform_reset()` runs when a *different* file becomes the item (a preview
promoted to the full media keeps its view). An item that inherited its view with
`media_inherit_view()` keeps it through its first stage as well.

The view order belongs to the window (`window.c`, `doc/vieworder.md`), not to the
item: `window_view_order(win)` is the handle `render.c` steps through and
`MediaSplit` reads.

The decode thread is a `LoaderThread` the item owns: `media_create(window, path)`
starts it on that path and `media_destroy(m)` stops it and returns its worker to the
pool. `media_loader(m)` is the handle every stage and wait works on; its members are
private to `loaderthread.c` (`doc/loaderthread.md`). A `Media` whose thread cannot
come up is never created.

**Error text:** `render_text_font()` is selected on the DC before anything is
measured. Greedy word wrap at `pane.w - 2*bar_pad`: a whole word is kept on the
line while it fits, otherwise the line ends there and the word starts the next one;
a word alone wider than the pane is cut after the last glyph that still fits. Every
line is then at most `pane.w - 2*bar_pad` wide, so nothing spills into the
control-bar band or past the window edge. The block of lines plus the button row is
vertically centred in the pane, each line horizontally centred, drawn in
`config text_fg` and clipped to the pane. The controls are real GDI `BUTTON`s whose
`hMenu` ids are `MENU_COMMAND_BASE + CMD_OPEN_EXTERNALLY` and
`MENU_COMMAND_BASE + CMD_RELOAD`, so a click runs the same command a menu entry
would. They sit on one row under the text, "Retry" to the right of "Open Externally",
separated by `ERROR_BUTTON_GAP_LOGICAL` = 8 logical px, each sized to the config
button dimensions (shrunk when the pair does not fit the pane width), and re-created
when their window is gone.

`media_destroy(media)` stops the item's loader thread, releases its watch
registration, clears the item, releases its overlay
and its text pane; `MediaSplit` owns the same for the unit's sides and their backdrops
(`doc/split.md`).

## Tests

T4.1-T4.10 golden pixels · T4.11 corrupt file: message contains the library name
and its reason, ink is actually drawn, control is shown · T4.12 1x1 and 8000x2000
(center of the media area = centre of the image) · T4.13 the control is clickable,
records the path in `test_last_open()`, is hidden for a decoded item and a hidden
control cannot be clicked · T4.15 in narrow frames the wrapped error text stays
inside the media area on both sides · T4.24 the item keeps the frame count, loop
count and animated flag its handler reported, and an unwired handler yields the
"no decoder" message with the handler's name · T4.30 each overlay owns both error
controls, they are hidden together and destroyed with the overlay.

Async display: T5.1 the preview is the item before the media is · T5.2 "Loading..."
is drawn while a large decode is in flight and gone once the media is · T5.3 a
decode that finishes inside 10 ms never arms the overlay · T5.4 the item already
on screen stays untouched while a new file decodes · T5.5 the item superseded by
navigation never reaches the screen ·
T5.8 the item on screen after fifty navigations is the last one requested ·
T5.11 the overlay is painted by the loader's nudge, with no composite forced by
the test · T5.12 the media that replaced a slow decode is not covered by the
overlay · T5.14 the overlay's glyphs carry a shadow one pixel down and right,
in an ink that stands away from `text-color`. Vector media: T9.3 the composite holds one raster buffer through 50 zoom
changes and the screen still shows the drawing where the transform puts it ·
T9.4 a viewBox-only svg spans the window at Fit · T9.5 a malformed svg paints the
parse error in the media area · T9.6 the resident pixel bytes stay inside the media
area however far the drawing is zoomed · T9.7 a wheel notch doubles the zoom of a
vector item and its raster spans the client area · T9.8 with the band filling the
window an svg composite leaves no error and its zoom controls stay enabled ·
T9.9 the zoom of a vector stops at the rasterizer's range and the raster still
covers the whole clipped rect. Split-screen units: T11.13-T11.18 the unit, its
panes, its separator and one navigation step per pair · T11.24 the wheel zoom
stays inside the media pane.
