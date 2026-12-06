# Media item (`src/app/media.c`)

One media item at a time: its decoded pixels, or the reason it has none. The
decode runs on the loader thread (`doc/loaderthread.md`); this module holds what
the screen currently shows and applies whatever the loader hands back. What this
module fixes is the shape of the result: full-resolution BGRA on the heap, or a
technical error string that the composite renders where the media would have
been.

## State

```c
Image     g_item;      /* w, h, the BGRA buffer and its alpha flag */
char*     g_error;     /* why the item has no pixels: an error_set() slot */
char*     g_path;      MediaFormat g_format;   MediaKind g_kind;
const Loader* g_loader;/* the handler that served this item - NULL if none    */
bool      g_preview;   /* true when g_item is an embedded preview, not the media */
Request*  g_request;   /* the request this UI thread last queued - it owns it  */
int       g_frames;    /* frames the file has: 1 for a still, 0 when unknown  */
int       g_loops;     /* 0 = forever, 1 = once, N = N passes then pause      */
int       g_rect_x0, g_rect_y0, g_rect_x1, g_rect_y1;   /* on-screen image rect */
HWND      g_open_btn;  /* "Open Externally", shown only for a failed load        */
```

`media_current_path()` (NULL when nothing is displayed), `media_image()`,
`media_error_text()`, `media_has_pixels()`, `media_can_display()` (a file is
displayed and its error slot is empty), `media_format()`, `media_kind()`,
`media_open_button()`, `media_image_size()`, `media_display_rect()`,
`media_is_animated()` (the handler walks frames and the file has more than one),
`media_frame_count()`,
`media_loops()`, `media_displayed_is_preview()`. The error slot is written with
`error_set()`, read with `error_get()` - an empty slot reads as `""`, so a test
for "no error" checks the first character, not the pointer - and released by
`media_clear()` together with the pixels.

## Request, poll, preview

| entry point | what it does |
|---|---|
| `media_load_request(path)` | queue a decode on the loader thread and return its request handle; returns at once |
| `media_go_prev()` / `media_go_next()` | step the view-order (`doc/vieworder.md`) and queue that file |
| `media_current_request()` | the handle of the last request queued, owned by `media.c` |
| `media_poll()` | harvest published stages during the composite pass; true when one became the item |
| `media_wait_loaded(ms)` | block until the newest request is loaded, failed or abandoned |
| `media_loading()` | true while a queued request is pending or in flight |
| `media_load(path)` | decode on the calling thread (see below) |

`media.c` owns the request it queued: posting a new one releases its reference to
the previous one, and `media_shutdown()` releases the last. Code that must keep
asking about a request takes its own reference with `loader_request_retain` and
releases it with `loader_request_close` (see `doc/loaderthread.md`).

A request that navigation superseded publishes nothing, so the item already on
screen stays. An embedded preview arrives as its own stage with
`is_thumbnail = true` and is displayed as the media item; the full decode of the
same request is a second stage that replaces it. `g_preview` records which of
the two is on screen. `ui_bar_media_loaded(true)` and `ui_bar_media_animated()` are
set when a stage is applied, not when the request is queued.

`media_load_request` returns NULL when the request cannot be queued at all - an
empty path, or a loader thread that could not be started. The item is then cleared
and the failed attempt plus the loader thread's last-error message are shown as the
media error; in the GUI a start-up failure also raises a dialog
(`show_messagebox`, `src/app/util.c`).

## The "Loading..." overlay

`media_composite` draws `draw_loading_overlay()` centred in the media area when
the loader's decode has passed `LOADER_OVERLAY_MS` (10 ms) and the item on
screen is not already that request's own preview. The timer is read inside the
decode - no clock polling - and the overlay is a plain text run in
`render_text_font()`; it never covers the control bar (`doc/rendering.md`).
Arming it and clearing it both post a `WM_APP` nudge (`doc/loaderthread.md`), so
the text appears and disappears without any user input.

## Load

`media_load(path)` clears everything, probes the file (`doc/mediatype.md`), routes
the probe through the registry (`doc/loader.md`) and runs the handler's lifecycle:
`open` (header only) → `load` (frame 0) → `first(..., last_call = true)` → `close`.
`LoaderOptions.stream_frames` comes from the **Stream animations** config.

| situation | message |
|---|---|
| empty path | `no media file was given` |
| probe failed | the probe's own error text |
| no handler for the format | `no media handler covers <format> ("<path>")` |
| handler has no decoder entry points | `<format> has no decoder yet (handler <name>)` |
| `open`, `load` or `first` failed | the decoder's last-error message |
| the load was cancelled | no message: the item stays empty on purpose |

On success `g_frames` and `g_loops` hold what `open` reported.
`ui_bar_media_loaded(true)` and `ui_bar_media_animated(media_is_animated())` are set
for every loaded item, so the control-bar rule (`doc/rendering.md`) sees the right
kind of media; the play state is restarted from `autoplay` only when the item is a
different file. The return value is true only when pixels exist.

## Composite

`media_composite(dc, dst, world_w, world_h, &view_x, &view_y, client_w, client_h,
media_bottom)` is called by `render_stage()`. `dst` is the world buffer
(`doc/rendering.md`); the function chooses where the client-sized viewport sits in
it and reports that origin through `view_x`/`view_y`.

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
`media_refine_range()` / `media_refine_row()`, which `render.c` walks row by row
(`doc/rendering.md`). The grid covers the visible rect - so its memory follows the
window, not the media - and cells the previous view already averaged are carried
over, so a pan samples only the cells that came into view and forgets the ones
that scrolled off it (`doc/scale.md`).

`transform_note_media()`/`transform_note_area()` keep the zoom model aware of the
media and the area before the rect is computed; `transform_reset()` runs when a
*different* file becomes the item (a preview promoted to the full media keeps its
view).

**Error text:** `render_text_font()` is selected on the DC before anything is
measured. Greedy word wrap at `client_w - 2*bar_pad`: a whole word is kept on the
line while it fits, otherwise the line ends there and the word starts the next one;
a word alone wider than the area is cut after the last glyph that still fits. Every
line is then at most `client_w - 2*bar_pad` wide, so nothing spills into the
control-bar band or past the window edge. The block of lines plus the button is
vertically centred, each line horizontally centred, drawn in `config text_fg` and
clipped to the media area. The button is a real GDI `BUTTON` whose `hMenu` id is
`MENU_COMMAND_BASE + CMD_OPEN_EXTERNALLY`, so a click runs the same command a menu
entry would; it is sized to the config button dimensions, placed under the text
and re-created if its window is gone.

`media_shutdown()` clears the item and destroys the button.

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
overlay.
