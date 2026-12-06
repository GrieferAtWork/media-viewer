# Media item (`src/app/media.c`)

One media item at a time: its decoded pixels, or the reason it has none. The
calling thread drives the decode synchronously through the handler's lifecycle.
What this module fixes is the shape of the result: full-resolution RGBA on the
heap, or a technical error string that the composite renders where the media would
have been.

## State

```c
Image     g_item;      /* w, h and the RGBA buffer - nothing else */
char*     g_error;     /* why the item has no pixels: an error_set() slot */
char*     g_path;      MediaFormat g_format;   MediaKind g_kind;
const Loader* g_loader;/* the handler that served this item - NULL if none    */
int       g_frames;    /* frames the file has: 1 for a still, 0 when unknown  */
int       g_loops;     /* 0 = forever, 1 = once, N = N passes then pause      */
int       g_rect_x0, g_rect_y0, g_rect_x1, g_rect_y1;   /* on-screen image rect */
HWND      g_open_btn;  /* "Open Externally", shown only for a failed load        */
```

`media_current_path()`, `media_image()`, `media_error_text()`, `media_has_pixels()`,
`media_format()`, `media_kind()`, `media_open_button()`, `media_image_size()`,
`media_display_rect()`, `media_is_animated()` (from the handler's `next` pointer),
`media_frame_count()`, `media_loops()`. The error slot is written with `error_set()`,
read with `error_get()` and released by `media_clear()` together with the pixels.

## Load

`media_load(path)` clears everything, probes the file (`doc/mediatype.md`), routes
the probe through the registry (`doc/loader.md`) and runs the handler's lifecycle:
`open` (header only) → `load` (frame 0) → `first(..., last_call = 1)` → `close`.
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
`ui_bar_media_loaded(1)` and `ui_bar_media_animated(media_is_animated())` are set
for every loaded item, so the control-bar rule (`doc/rendering.md`) sees the right
kind of media. The return value is 1 only when pixels exist.

## Composite

`media_composite(dc, stage, client_w, media_bottom)` is called by `render_stage()`
for the area above the control-bar band.

**Pixels:** the image is placed at the centre of the media area
(`origin = (area - image)/2`) and clipped to it; only the intersecting rows are
blitted, RGBA -> BGRA with alpha forced to 255 (compositing is opaque at this
phase; alpha-aware blending and the media background come later).
`g_rect_*` records the visible rect, which is `min(image, area)` centred, or
all-zero when nothing of the image fits. The Open Externally control is hidden.

**Error text:** `render_text_font()` is selected on the DC before anything is
measured. Greedy word wrap at `client_w - 2*bar_pad`: a whole word is kept on the
line while it fits, otherwise the line ends there and the word starts the next one;
a word alone wider than the area is cut after the last glyph that still fits. Every
line is then at most `client_w - 2*bar_pad` wide, so nothing spills into the
control-bar band or past the window edge. The block of lines plus the button is
vertically centred, each line horizontally centred, drawn in `config text_fg` and
clipped to the media area. The button is a real GDI `BUTTON` with id
`open-externally` and command `CMD_OPEN_EXTERNALLY`, sized to the config button
dimensions and placed under the text; it is re-created if its window is gone.

`media_shutdown()` clears the item and destroys the control
(`ui_forget_control("open-externally")`).

## Tests

T4.1-T4.10 golden pixels · T4.11 corrupt file: message contains the library name
and its reason, ink is actually drawn, control is shown · T4.12 1x1 and 8000x2000
(center of the media area = centre of the image) · T4.13 the control is clickable,
records the path in `test_last_open()`, is hidden for a decoded item and a hidden
control cannot be clicked · T4.15 in narrow frames the wrapped error text stays
inside the media area on both sides · T4.24 the item keeps the frame count, loop
count and animated flag its handler reported, and an unwired handler yields the
"no decoder" message with the handler's name.
