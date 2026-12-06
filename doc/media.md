# Media item (`src/app/media.c`, `src/app/media_paint.c`, `src/app/media_overlay.c`, `src/app/media_refine.c`)

One media item at a time: its decoded pixels, its vector geometry, or the reason
it has neither. The decode runs on the loader thread (`doc/loaderthread.md`); this
module holds what the screen currently shows and applies whatever the loader hands
back. What this module fixes is the shape of the result: full-resolution BGRA on
the heap, a rasterized-per-paint vector, or a technical error string that the
composite renders where the media would have been. A media file paired with an
adjacent `.txt` is one unit (`doc/split.md`): the media fills the media pane of
the area, the description the other.

## State

```c
Image     g_item;      /* w, h, the BGRA buffer and its alpha flag */
char*     g_error;     /* why the item has no pixels: an error_set() slot */
char*     g_path;      MediaFormat g_format;   MediaKind g_kind;
const Loader* g_loader;/* the handler that served this item - NULL if none    */
bool      g_preview;   /* true when g_item is an embedded preview, not the media */
LoaderThreadRequest* g_request;   /* the request this UI thread last queued - it owns it */
LoaderThreadRequest* g_text_request; /* the unit's .txt, queued beside the media        */
char*     g_queued_media; /* the file the media pane is asking for              */
int       g_frames;    /* frames the file has: 1 for a still, 0 when unknown  */
int       g_loops;     /* 0 = forever, 1 = once, N = N passes then pause      */
int       g_rect_x0, g_rect_y0, g_rect_x1, g_rect_y1;   /* on-screen image rect */

LoaderCtx* g_vec_ctx;  /* the handler context of a raster-per-paint item (svg) */
int        g_vec_w, g_vec_h;    /* the drawing's natural size                   */
Image      g_vec_raster;        /* the scratch one paint rasterizes into        */
```

The loading overlay, the error view and the "Open Externally" button live in
`src/app/media_overlay.c` and are declared in `src/app/media_overlay.h`. A
`MediaOverlay` is an object the caller keeps storage for: `media_overlay_init()`
prepares it and `media_overlay_fini()` destroys its button; the drawing and
hiding calls take that instance. `media.c` owns the one for the media area
(`media_overlay()`), and the button handle sits in the object's private
`_open_externally_button`.

`media_current_path()` (NULL when nothing is displayed), `test_media_image()`,
`media_error_text()`, `media_has_pixels()`, `media_is_vector()` (the item carries
parsed vector geometry instead of pixels), `media_can_display()` (a file is
displayed and its error slot is empty), `test_media_format()`, `media_kind()`,
`test_media_open_button()`, `test_media_image_size()`, `test_media_display_rect()`,
`media_is_animated()` (the item on screen has a playback object),
`test_media_frame_count()`,
`test_media_loops()`, `test_media_displayed_is_preview()`. The error slot is written with
`error_set()`, read with `error_get()` - an empty slot reads as `""`, so a test
for "no error" checks the first character, not the pointer - and released by
`media_clear()` together with the pixels.

## Request, poll, preview

| entry point | what it does |
|---|---|
| `media_load_request(path)` | decide the unit the entry belongs to (`split_set_item`), queue the media side of it on the loader thread and return its request handle; returns at once |
| `media_go_prev()` / `media_go_next()` | step the view-order (`doc/vieworder.md`) - a unit is stepped over as a whole - and queue that file |
| `test_media_current_request()` | the handle of the last request queued, owned by `media.c` |
| `media_poll()` | re-read the unit, harvest published stages and delivered animation frames during the composite pass; true when the item changed |
| `test_media_wait_loaded(ms)` | block until the newest request is loaded, failed or abandoned |
| `test_media_loading()` | true while a queued request is pending or in flight |
| `media_load(path)` | decode on the calling thread (see below) |

`media.c` owns the request it queued: posting a new one releases its reference to
the previous one, and `media_shutdown()` releases the last. Code that must keep
asking about a request takes its own reference with `test_loader_request_retain` and
releases it with `loader_request_close` (see `doc/loaderthread.md`).

`media_load_request` first asks `split.c` for the unit the entry belongs to. When
the entry has a description file of the same stem beside it in the order, the media
side - not the clicked entry - is what is queued, and the description goes in as a
companion request (`loader_request_companion`), pushed **ahead of** the media so it
decodes while a large media file is still being read. `g_queued_media` records the
file the media pane is asking for, so `media_poll()` can tell when a unit discovered
late changes the media side; a stage whose id is the companion's goes to the
description pane (`apply_text_stage`), every other stage to the item.

A request that navigation superseded publishes nothing, so the item already on
screen stays. An embedded preview arrives as its own stage with
`is_thumbnail = true` and is displayed as the media item; the full decode of the
same request is a second stage that replaces it. `g_preview` records which of
the two is on screen. `media_item_present()` is true when a path is displayed or an
error is shown. When a stage is applied, an animated item gets its seek range
(`0..frames-1`) and `anim_create` makes the playback object that takes the
stage's context (`doc/anim.md`). A stage
from a raster handler carries no pixels: its context moves to `g_vec_ctx` and its
`info` size to `g_vec_w`/`g_vec_h`. `media_clear()` retires the playback object
first: it owns the item's buffers until the decode thread's reference goes, and
the vector context is closed. The title bar
names the file the viewer is on: `media_load_request` writes the media side's basename
as soon as a decode is queued, a stage keeps it, and `media_clear()` returns the title to
`NO_MEDIA_MESSAGE` (`doc/rendering.md`).

`media_frame_changed()` - called by playback whenever the pixels on screen are a
different frame - bumps the content generation (which invalidates the cached
composite scene and the destination-cell cache) and posts a repaint.

`media_load_request` returns NULL when the request cannot be queued at all - an
empty path, or a loader thread that could not be started. The item is then cleared
and the failed attempt plus the loader thread's last-error message are shown as the
media error; in the GUI a start-up failure also raises a dialog
(`show_messagebox`, `src/app/util.c`).

## The "Loading..." overlay

`media_composite` draws `media_overlay_draw_loading()` centred in the media pane
when the loader's decode has passed `LOADER_OVERLAY_MS` (10 ms) and the item on
screen is not already that request's own preview. The timer is read inside the
decode - no clock polling, and only for the foreground request, never for a unit's
companion - and the overlay is a text run in
`render_text_font()`; it never covers the control bar (`doc/rendering.md`).
The run is painted twice: first one device pixel down and right in the shadow
ink, then at its own position in `text-color`. The shadow ink is the extreme
that stands farthest from `text-color` - `media_overlay_shadow_rgb()`: black
when the text colour's luminance is 128 or more, white below it.
Arming it and clearing it both post a `WM_APP` nudge (`doc/loaderthread.md`), so
the text appears and disappears without any user input.

## Load

`media_load(path)` clears everything and hands the path to
`loader_decode_now` (`doc/loaderthread.md`): probe → registry route (`doc/loader.md`)
→ `open` (header only) → `load` (frame 0) → frames either streamed through an open
context or cached frame by frame by the pump → stage applied. `LoaderOptions.stream_frames` comes from the
**Stream animations** config, and the handler's `can_seek` decides whether streaming
is possible at all.

| situation | message |
|---|---|
| empty path | `no media file was given` |
| probe failed | the probe's own error text |
| no handler for the format | `no media handler covers <format> ("<basename>")` |
| handler has no decoder entry points | `<format> has no decoder yet (handler <name>)` |
| `open`, `load`, `first` or the decode itself failed | the decoder's last-error message |
| the load was cancelled | no message: the item stays empty on purpose |

On success `g_frames` and `g_loops` hold what `open` reported.
The control-bar rule (`doc/rendering.md`) reads the item directly through
`media_item_present()` and `media_is_animated()`; the play state is restarted from
`autoplay` only when the item is a different file. The return value is true when the
item is displayable: pixels, vector geometry, or a text pane.

## Composite

`media_composite(dc, dst, world_w, world_h, &view_x, &view_y, client_w, client_h,
media_bottom)` is called by `render_stage()`. `dst` is the world buffer
(`doc/rendering.md`); the function chooses where the client-sized viewport sits in
it and reports that origin through `view_x`/`view_y`. The band and the display
background come from `paint_band()`, `paint_area_background()`, `paint_span()` and
`paint_exposed()` in `src/app/media_paint.c`.

The media area is first divided by `split_rects(client_w, media_bottom, &pane, &text)`
(`doc/split.md`). For a unit the media works inside `pane` and the description pane
is placed with `place_description_pane(&text)`; without a unit `pane` is the whole
area. The transform is told the pane's size (`transform_note_area(media_view(), pane.w, pane.h)`),
so the rect it returns is pane-local and is translated by `pane.x`/`pane.y` before
it is clipped to the client area. The cached scene compares pane position and size
too (`scene_matches(..., &pane)`), so a separator move invalidates it.

**Vector (svg):** when the item carries a handler context with a `raster` entry,
the composite takes that path instead. The cached scene is dropped
(`media_scene_reset()`), the band and the area background are painted, and when
there is no pane left to draw in the raster is empty and the rect is recorded as
empty. Otherwise one `raster` call fills a scratch the size of the media pane
(`pane.w x pane.h`) with the vector region that pane
shows at the current zoom, whose zoom is capped by the handler's rasterizer range.
Only the clipped media rect is blended out of that raster; outside it is the
display background. The scratch is refilled with `image_reuse`, so repeated zoom
changes keep one buffer. `g_rect_*` records the visible rect; a raster failure puts
the decoder's message in the error slot and draws the error view.

**Text:** a `KIND_TEXT` item has no pixels and no raster. The composite paints the
band and the display background, then calls `textview_layout(g_textview, 0, 0, client_w, area_h)`
so the Scintilla pane covers the media area; the pane's own pixels never enter the
buffer (the window has `WS_CLIPCHILDREN`). The media rect is recorded as empty and
the "Open Externally" button stays hidden. Inside a split-screen unit the pane is
placed on the text pane instead (`doc/split.md`). See `doc/textview.md`.

**Pixels:** the view model (`doc/transform.md`) is asked for the media rect in the
area, the rect is clipped to it, and the viewport is painted in one pass: the
display background everywhere outside the rect, media sampled over the media
background inside it (`doc/scale.md`), BGRA, one write per buffer pixel. `g_rect_*`
records the visible rect, or all-zero when nothing of the image fits. The Open
Externally control is hidden.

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
`media_refine.c`: `media_refine_cells()` builds the grid for the rect about to be
painted, `media_refine_grid()`/`media_refine_cell()` expose it to the nearest pass
and `media_refine_start()` queues the row-by-row pass, which `render.c` then walks
through `media_refine_range()` / `media_refine_row()` (`doc/rendering.md`). The
grid covers the visible rect - so its memory follows the window, not the media -
and cells the previous view already averaged are carried over, so a pan samples
only the cells that came into view and forgets the ones that scrolled off it
(`doc/scale.md`).

`media.c` owns the view object: `media_init()` initializes it once and
`media_view()` is the `Transform` every zoom, pan and rect call works on.
`transform_note_media()`/`transform_note_area()` keep it aware of the media and
the area before the rect is computed; `transform_reset()` runs when a
*different* file becomes the item (a preview promoted to the full media keeps its
view).

`media.c` also owns the view order: `media_init()` creates the `ViewOrder` that
`media_go_prev`/`media_go_next` step through and `media_shutdown()` destroys it;
every other module reaches it through `media_view_order()` (`doc/vieworder.md`).

The decode thread is a `LoaderThread` object the module owns: `media_init()`
prepares it (its thread comes up with it) and `media_shutdown()` stops it.
`media_loader()` is the handle every request, stage and wait works on; its members
are private to `loaderthread.c` (`doc/loaderthread.md`). `media_init()` returns
false when that thread cannot come up.

**Error text:** `render_text_font()` is selected on the DC before anything is
measured. Greedy word wrap at `pane.w - 2*bar_pad`: a whole word is kept on the
line while it fits, otherwise the line ends there and the word starts the next one;
a word alone wider than the pane is cut after the last glyph that still fits. Every
line is then at most `pane.w - 2*bar_pad` wide, so nothing spills into the
control-bar band or past the window edge. The block of lines plus the button is
vertically centred in the pane, each line horizontally centred, drawn in
`config text_fg` and clipped to the pane. The button is a real GDI `BUTTON` whose
`hMenu` id is `MENU_COMMAND_BASE + CMD_OPEN_EXTERNALLY`, so a click runs the same
command a menu entry would; it is sized to the config button dimensions, placed
under the text and re-created if its window is gone.

`media_shutdown()` stops the loader thread, clears the item, releases the overlays
and `split_shutdown()`.

## Tests

T4.1-T4.10 golden pixels · T4.11 corrupt file: message contains the library name
and its reason, ink is actually drawn, control is shown · T4.12 1x1 and 8000x2000
(center of the media area = centre of the image) · T4.13 the control is clickable,
records the path in `test_last_open()`, is hidden for a decoded item and a hidden
control cannot be clicked · T4.15 in narrow frames the wrapped error text stays
inside the media area on both sides · T4.24 the item keeps the frame count, loop
count and animated flag its handler reported, and an unwired handler yields the
"no decoder" message with the handler's name.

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
