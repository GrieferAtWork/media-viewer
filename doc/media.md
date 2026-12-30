# Media item (`src/app/media.c`, `src/app/media_composite.c`, `src/app/media_paint.c`, `src/app/media_overlay.c`, `src/app/media_refine.c`)

One media item at a time: its decoded pixels, the frame a video plays, its vector
geometry, or the reason it has neither. The decode runs on the item's own loader thread
(`doc/loaderthread.md`); this module holds what the screen shows and applies whatever
the loader hands back. The result is full-resolution heap BGRA, an `AVFrame` handed over
by FFmpeg, a rasterized-per-paint vector, or a technical error string the composite
renders where the media would have been.

`Media` is opaque: `media_create(window, path, displayed, inherit_from)` makes one for
one file — its decode thread comes up with it and starts immediately — and
`media_destroy(media)` empties the item and releases its pane, buffers and loader
thread. A destroy that meets a decode still in flight does not wait for it: the item's
storage goes to that loader thread, which frees it when its last body ends.
`inherit_from` is the item being replaced, whose view and layer visibility the new item takes over. `displayed` says whether the item is on screen:
an item kept only in the preload cache decodes, but composites nothing, arms no overlay,
opens no pane and runs no pump. `test_media_create(window, path)` is the self-test
constructor and returns once the decode is terminal. `render.c` holds the window's one
`MediaSplit` (`doc/split.md`), which owns the `Media` objects of the unit on screen,
the ones still painting its panes and the preload cache's decoded neighbours. Each side
of a unit is a separate `Media` with its own loader thread.

## State

```c
struct Media {                      /* members are private to media.c (_) */
    Window*             _owner_window;  /* [1..1] [const] the window the item is shown in; NULL
                                         * once `media_destroy` has emptied the item and handed
                                         * it to `_loader` */
    LoaderThread        _loader;    /* [owned] the thread that decodes and plays this item */
    Image               _pixels;    /* the pixels the pane composites: this item's own
                                     * buffer, or a view of a frame playback owns; empty
                                     * while a video shows a frame */
    const AVFrame*      _video_frame; /* [0..1] the frame a video item displays, a view
                                       * of the picture its playback object queued */
    SwsContext*         _sws;       /* [0..1] [owned] the scale that put the last video
                                     * frame into the world buffer */
    char*               _error;     /* [0..1] [owned] why the item has no pixels */
    char*               _path;      /* [0..1] [owned] the file the pixels came from */
    WatchHandle*        _watch;     /* [0..1] [owned] the item's file in the window's change watch */
    MediaFormat         _format;    MediaKind _kind;
    const Loader*       _handler;   /* [0..1] the handler that served it */
    bool                _preview;   /* _pixels came from a preview stage */
    int                 _preview_w, _preview_h;  /* the media's own resolution as the
                                                  * latest stage reported it; the view
                                                  * is zoomed against it while a preview
                                                  * is on screen */
    int                 _frames;    /* 1 for a still, 0 when unknown */
    int                 _loops;     /* 0 = forever, 1 = once, N = N passes */
    int                 _rect_x0, _rect_y0, _rect_x1, _rect_y1;  /* on-screen rect */
    long long           _content_gen;  /* bumped whenever _pixels' pixels change */

    TextView            _textview;  /* [valid_if(_kind == KIND_TEXT)] [owned] the pane
                                     * of a text item */
    Transform           _view;      /* the zoom/pan of the pane */
    LayerState*         _layers;    /* [0..1] [owned] [0.._layer_count] the layers of
                                     * this item's picture: `visible` is what the picture
                                     * is composited with, `file_visible` what the file
                                     * gives */
    int                 _layer_count;
    bool                _layers_dirty; /* the layer visibility differs from what the item
                                        * opened with, so there is something to remember */
    TextDoc             _text;      /* [0..1] [owned] the document a text item holds while
                                     * it sits in the preload cache; empty once its pane
                                     * takes it */
    bool                _inherited; /* _view came from the item this one replaces */
    bool                _text_pending; /* the saved reading place goes back into the pane
                                        * once the pane has its on-screen size */
    MediaOverlay        _overlay;   /* [owned] loading text, error view, its buttons */
    Anim*               _anim;      /* [0..1] [owned] the playback: the UI thread reads
                                     * it plainly, other threads only through
                                     * media_anim_ref [lock(_anim_lock)] */

    LoaderCtx*          _vec_ctx;   /* [0..1] [owned] the context of a raster-per-paint item */
    int                 _vec_w, _vec_h;    /* [valid_if(_vec_ctx)] the drawing's natural size */
    Image               _vec_raster;       /* [owned] the scratch one paint rasterizes into */
};
```

`MediaOverlay` (`media_overlay.c/.h`) holds the loading text, the error view and its
"Open Externally" and "Retry" buttons: `media_overlay_init()` /
`media_overlay_fini()` prepare and destroy it, and every drawing/hiding call takes the
instance. Each `Media` owns one (`media_overlay(m)`), with the two `HWND`s in its
private `_open_externally_button` / `_retry_button`.

Observables: `media_current_path(m)` (NULL when nothing is displayed),
`test_media_image(m)`, `media_error_text(m)`, `media_has_pixels(m)` (pixels or a video
frame are on screen), `media_is_vector(m)`, `media_can_display(m)`, `test_media_format(m)`, `media_kind(m)`,
`test_media_open_button(...)`, `test_media_retry_button(...)`,
`test_media_image_size(m, &w, &h)`, `test_media_vector_raster(m)` (the scratch a
vector item rasterizes each paint into, NULL for every other kind),
`test_media_display_rect(m, &x0, &y0, &x1, &y1)`,
`media_is_animated(m)`, `test_media_frame_count(m)`, `test_media_loops(m)`,
`test_media_displayed_is_preview(m)`, `test_media_text_length(m)` (the document a
text item holds before its pane exists). The error slot is written with `error_set()`,
read with `error_get()` — an empty slot reads as `""`, so a "no error" test checks the
first character, not the pointer — and released by `media_clear(m)` with the pixels.

`media_view(m)`, `media_overlay(m)`, `media_loader(m)` and `media_textview(m)` hand out
the item's transform, overlay, loader thread and text pane; every item has a loader
thread, the text pane is NULL unless the kind is `KIND_TEXT`. `media_video(m)` returns
the `Video` that thread built for a video item (NULL for every other kind): the item only
reads and commands it. `media_create` registers the file with the change watch of its
directory before the loader thread starts and keeps the handle; with `watch-changes` off
there is no handle (`doc/watch.md`).

## Decode and poll

| entry point | what it does |
|---|---|
| `media_create(window, path, displayed, inherit_from)` / `media_destroy(media)` | the item for one file, decode starting at once / clear the item and release everything. When a body of the item's loader is still running, `destroy` stops it and leaves the storage to that thread; otherwise it closes the loader and frees the item itself. The loader thread probes the file itself (`doc/mediatype.md`): a `KIND_VIDEO` is played by that thread (`doc/video.md`), every other kind is decoded by a handler |
| `media_release(media)` | free the storage of an item whose parts are already released: called by the loader thread that was still running its decode |
| `media_set_displayed(media, displayed)` | put the item on or off the screen: an item taken off it paints nothing, its pane is hidden, its document kept and its error-view controls are hidden; a text document decoded while it was off is handed to the pane the first time the item is composed, and coming back resets the view to the configured default zoom rule |
| `test_media_create(window, path)` | the same item, with the decode waited for |
| `media_poll(media)` | apply one stage the loader thread published; true when one was applied |
| `media_harvest_frame(media)` | take the frame the item's playback produced: a video harvests its frame ring and PCM, an animation its delivery slot; true when the screen's frame changed |
| `media_playing(media)` | true while the item's frames advance with time |
| `media_frame_delay_ms(media)` | how long the frame on screen is held, in ms |
| `media_tick(media, ms)` | hand `ms` of elapsed time to the item's playback |
| `media_seek(media, position)` | move the run to the unit its seek bar counts in: a video's milliseconds, an animation's frame index; false when the item has no run |
| `media_seek_ms(media, ms)` | the same jump measured in milliseconds of the run |
| `media_position_ms(media)` | where the run sits, in milliseconds; -1 when there is none |
| `test_media_seek_count(media)` | how many seeks this item's run has taken |
| `test_media_wait_loaded(media, ms)` | block until the decode is loaded, failed or abandoned |
| `test_media_loading(media)` | true while the decode is pending or in flight |
| `test_media_clear(media)` | retire the item: pixels, error, vector context, pane. The frame a video shows belongs to the playback object its loader thread runs, so clearing the item only drops the view of it (`media_clear`, static to `media.c`, is what `media_destroy` and the stage harvest call) |
| `media_inherit_view(media, replaced)` | take the zoom, pan and zoom rule of the item being replaced, so the first stage doesn't reset them; a layered item also takes the layer visibility the replaced item had |
| `media_layer_count(media)` / `media_layer_name(media, i)` / `media_layer_visible(media, i)` | the layers of the item's picture, their names (NULL when the file gives none) and their visibility |
| `media_toggle_layer(media, index)` | flip one layer's visibility; false for an out-of-range index |
| `media_layer_request(media, &count)` | the visibility the next decode of this item composes with (NULL when the item has no layers) |
| `media_layers_put_back(media)` | set every layer's visibility to the one the file gives; true when at least one of them was different, false when the picture already shows what the file says |
| `media_layer_differs(media, index)` / `media_layers_differ_from_file(media)` | whether one layer, or any layer, is shown differently than the file describes it |
| `media_layers_restore(media)` | put the visibility the store holds for this item's file onto the item; with `remember-layer-visibility` off the layers go back to the file's own, with nothing stored the item keeps what it already carries. true when anything changed, so a recompose is needed |
| `media_take_layers(media, layers, count)` | replace the item's layer list with the one a decode produced; the item owns it afterwards |
| `media_recompose(media, want, count)` | recompose the item's picture with the visibility `want` names (NULL: the visibility the file gives); an animated item hands it to its playback object (`doc/anim.md`), a layered still queues it on the loader (`doc/loaderthread.md`) and false is returned when the item keeps no open context |
| `media_remember_position(media)` | write the item's stop to the window's position store: a video's offset, an animation's frame, a text pane's top line |
| `media_remember_layers(media)` | write the item's layer visibility to the window's position store when it differs from the file's own, and delete the stored row when it came back to it; an item whose layers were never touched writes nothing |

An item decodes exactly one file; an item that must show a different file is a
different `Media`. `media_create` asserts its window and path and returns NULL only when
the item cannot be built at all (no memory, loader thread couldn't start), with the
reason in the calling thread's last-error slot. A failed decode puts the decoder's
message in the item's error slot; in the GUI a start-up failure also raises a dialog.

A decode abandoned by navigation publishes nothing, so the item on screen stays. An
embedded or shell-cached preview arrives as its own stage (`is_thumbnail = true`) and is displayed as
the media item; the full decode of the same file is a second stage replacing it.
`_preview` records which is on screen. A preview is displayed at the resolution of the
media it stands for: its stage carries the geometry the handler read from the file
(`info.width`/`info.height`), held in `_preview_w`/`_preview_h`, and its own pixels are
sampled up into the rect that size and the zoom describe. A video's cached picture is
queued before FFmpeg has read the container, so that stage reports the picture's own
size and the geometry stage later replaces the numbers. Every other stage — each
entry of a multi-resolution icon included — is zoomed at the size of its own pixels.
`media_item_present(media)` is true when the item paints something of its own:
pixels, a video frame, a vector raster, a text pane, or the error text in their
place. When a stage is applied, an animated item gets its
seek range (`0..frames-1`) and `anim_create(...)` takes the stage's context
(`doc/anim.md`). A raster-handler stage carries no pixels: its context moves to
`_vec_ctx` and its `info` size to `_vec_w`/`_vec_h`. A stage with no content at all -
a video container's geometry - changes only those numbers: its empty pixel buffer
does not replace the item's, so a preview the item is showing survives it. `media_clear` releases the buffers the item owns and drops its view of a video frame -
the playback object that owns it lives on the loader thread. The title bar is the pipeline's business, not the media
object's (`doc/rendering.md`).

`media_frame_changed(media)` bumps the content generation (invalidating the cached
composite scene and the destination-cell cache) and posts a repaint.

Failure messages:

| situation | message |
|---|---|
| empty path | `a media item needs a window and a file` |
| probe failed | the probe's own error text |
| no handler for the format | `no media handler covers <format> ("<basename>")` |
| handler has no decoder entry points | `<format> has no decoder yet (handler <name>)` |
| `open`/`load`/`first`/decode failed | the decoder's last-error message |
| decode abandoned | no message: the item stays empty on purpose |

On success `_frames` and `_loops` hold what `open` reported. The control-bar rule
(`doc/rendering.md`) reads the item through `media_item_present()` and
`media_is_animated()`. The first stage a `Media` applies resets its view to the default
zoom of its media class (`config_default_zoom(kind, animated)`: a video, a media whose
frames advance — `_frames > 1`, or a frame-walking handler whose count is not known yet
(`media_frames_advance()`) — or a still image) and restarts
the bar's play state from `autoplay`; a preview promoted to the full media of the same
file keeps both.

## Composite

`media_composite(media, dc, dst, world_w, world_h, &view_x, &view_y, client_w,
client_h, media_bottom, &pane)` is called by `render_stage()`, `pane` being the part of
the display area this item fills. `dst` is the world buffer (`doc/rendering.md`); the
function chooses where the client-sized viewport sits in it and reports the origin
through `view_x`/`view_y`. Every composite paints the band with `paint_band()`; the
display background around the media rect comes from `paint_display_background()`,
`paint_span()` and `paint_exposed()` (`media_paint.c`), each of which takes a rect as a
base pointer, a stride and a width/height. Each item records the background it last
painted - viewport origin, display area size, band rect, media area, display colour - and paints
it again only when one of those changes; a composite that paints nothing hands the display area
to the render fallback and drops the record. A new composite buffer holds none of it
(`split_reset_buffers()`).

`split_rects(...)` divides the display area (`doc/split.md`); without a unit `pane` is the
whole display area. The transform is told the pane's size (`transform_note_area`), so the rect
it returns is pane-local and is translated by `pane.x`/`pane.y` before clipping to the
client area. The cached scene compares pane position and size too, so a separator move
invalidates it.

- **Vector (svg):** when the item carries a handler context with a `raster` entry, that
  path is used. The cached scene is dropped (`media_scene_reset()`), the band and display
  background are painted, and with no pane left to draw in the raster is empty and the
  rect recorded as empty. Otherwise one `raster` call fills a scratch the size of the
  media pane with the vector region that pane shows at the current zoom (capped by the
  handler's rasterizer range). Only the clipped media rect is blended out of it; outside
  it is the display background. The scratch is refilled with `image_reuse`, so repeated
  zoom changes keep one buffer. A raster failure puts the decoder's message in the error
  slot and draws the error view.
- **Text:** a `KIND_TEXT` item has no pixels and no raster. The composite paints the band
  and display background, then `media_place_pane(media, &pane)` covers the display area with
  the Scintilla pane; the pane's pixels never enter the buffer (`WS_CLIPCHILDREN`). The
  media rect is recorded as empty and the error-view controls stay hidden. In a split unit
  the pane is placed on the text pane instead (`doc/split.md`, `doc/textview.md`).
- **Pixels:** the view model (`doc/transform.md`) is given the media's resolution
  (`_preview_w`/`_preview_h` while a preview is on screen, the device picture's size when
  the pixels live on the pane, or the ordinary pixels' own size otherwise) and gives the
  media area in pane-local coordinates; it is clipped to the display area, and the viewport
  is painted in
  one pass: display background outside the
  media area, media sampled over the media background inside it (`doc/scale.md`), one write per
  buffer pixel. `_rect_*` records the visible rect, or all-zero when nothing of the image
  fits. Error-view controls are hidden.
- **Video frame:** when `_video_frame` is set there are no pixels of the item's own.
  The band is painted and the display background only when the rect, the display area, the
  viewport or the display colour changed; `sws_scale` writes the frame straight
  into the clipped media rect:
  the cached `_sws` context is built for the source crop lying
  behind that rect and the rect's size, output `AV_PIX_FMT_RGB32`, `SWS_POINT` for a
  nearest kernel, `SWS_BILINEAR` when the media grows and `SWS_AREA` when it shrinks.
The crop's plane pointers are moved to its first pixel, a subsampled chroma plane by
half the row and column offset. The
  media size the transform uses is the frame's `width`/`height`. No scene is cached and no
  refinement runs, so every paint of a video frame scales the visible rect.
- **Sliding the viewport:** the media rect keeps its world position, so a pure pan moves
  only the viewport. When the last composite is still valid — same pixels, same
  `dw x dh`, same scaling kernel, same client size and band, same media background,
  nothing queued for refinement — and the new viewport still fits in the world, only the
  part of the display area the old viewport doesn't already hold is painted: the rows or
  columns it never covered. A background record that no longer matches the viewport, the
  rect or the display colour is laid down whole first. The band is painted whole,
  separately from that area. An
  item with alpha over a checkerboard never slides: the tiles are anchored to the client
  origin, so the media background would move with the media.

With a **linear downsample** kernel the composite fills a cached grid of destination cells
with nearest samples and leaves the exact averages to the item's `MediaRefine` object:
`media_refine_cells()` builds the grid for the rect about to be painted,
`media_refine_grid()`/`media_refine_cell()` expose it to the nearest pass, and
`media_refine_start()` queues the row-by-row pass that `render.c` walks through
`media_refine_range()` / `media_refine_row()` (`doc/rendering.md`). The grid covers the
visible rect — its memory follows the window, not the media — and cells the previous view
already averaged are carried over, so a pan samples only cells that came into view
(`doc/scale.md`). Through the media pane the same pass runs on the device:
`media_refine_pass_picture()` opens a rect-sized render target and
`media_refine_row_device()` averages one row of it at a time.

## Painting a pan preview

`media_paint_preview(media, vb, world_w, view, clip, config)` samples the item into the
part of a preview rect the media on screen does not already cover: `view` is the preview's
own rect in client coordinates, `clip` the strip to fill inside it, `vb` the viewport pointer
of the composite buffer. The view's origin is passed to `scale_composite` as `view->left` /
`view->top`, so a checkerboard behind the preview keeps the phase of the display area.
The sample is always nearest, whatever `upscale-image`/`downscale-image` say: a preview
never opens a refinement pass. Nothing is painted for an empty rect or an item with no
picture; a video or animation contributes only the pixels already resident. `doc/pannav.md`.

`media_preview_place(media, &pane)` is the text case: it opens the deferred document,
places the pane on `pane` and sends it to the bottom of the window's z order, above the
media pane's swap-chain window when that one is visible (`textview_send_to_back`,
`doc/textview.md`); it returns false for a non-text item or one with no document.
`media_preview_unplace(media)` hides that pane again: the preview it stood on is gone,
the document stays in the item.

`media_preview_picture(media, gpu)` returns the item's device picture for a pan preview,
making one from its ordinary pixels when it has none on the device; an animation with no
frame yet and an item with no pixels at all give NULL.

## Composite through the media pane

With the media's own `*-gpu-rendering` key set to `d3d11` and the window's renderer available (`doc/gpu.md`),
`media_composite()` takes a different route: `media_composite_texture()` paints the
band and the display background around the media rect on the CPU, resets the cached
scene, and hands the media rect to the pane. The item's picture is one texture
(`_gpu_tex`, referenced through `media_take_texture`/`media_drop_texture`); the view
rect, the clipping and the nearest-vs-refined choice are computed on the CPU, the
sampling itself is done by the device. A video frame decoded into a `AV_PIX_FMT_D3D11`
surface is queued as that surface, not as a texture. Once the picture is on the
device `_pixels` is cleared, and `_preview_w`/`_preview_h` fall back to
`gpu_size()` so the transform still knows the source resolution.

An item whose picture is on the device and which must show the loading text shows
it as a pane overlay (`gpu_set_overlay`), drawn with the media in the same frame.
A pan preview of a neighbour reaches the pane the same way: `media_composite_device`
is handed a `GpuPreview` and the pane draws that strip in the frame it presents
(`doc/gpu.md`). Only an item with an error view composites on the CPU for that frame and
calls `gpu_hide()` first; `media_pixels_from_device()` copies the device picture back
into `_pixels` before the CPU path paints it.

Each `Media` owns its `Transform` (`media_view(m)`); `transform_note_media()` /
`transform_note_area()` keep it aware of the media and its pane before the rect is computed,
and `transform_reset(view, config_default_zoom(kind, animated))` runs when a *different*
file becomes the item (a promoted preview
keeps its view, as does one that inherited a view with `media_inherit_view()`).

**Error text:** `render_text_font()` is selected on the DC before anything is measured.
Greedy word wrap at `pane.w - 2*bar_pad`: a word stays on the line while it fits,
otherwise the line ends there and the word starts the next; a word alone wider than the
pane is cut after the last glyph that fits. Every line is at most that wide, so nothing
spills into the band or past the window. The lines plus the button row are vertically
centred in the pane, each line horizontally centred, drawn in `config text_fg` and clipped
to the pane. The controls are real GDI `BUTTON`s with `hMenu` ids
`MENU_COMMAND_BASE + CMD_OPEN_EXTERNALLY` and `MENU_COMMAND_BASE + CMD_RELOAD`, so a click
runs the same command a menu entry would. They sit on one row under the text, "Retry" to
the right of "Open Externally", separated by `ERROR_BUTTON_GAP_LOGICAL` = 8 logical px, sized
to the config button dimensions (shrunk when the pair doesn't fit), and re-created when
their window is gone. `media_overlay_hide_error_buttons()` turns them off; every composite
that paints an item without an error view calls it, as does an item taken off the screen
(`media_set_displayed(m, false)`) and a `media_clear`. `media_overlay_draw_error(..., controls)`
puts them on screen only for an item that is on screen (`media_is_displayed(m)`): an item
painting the display area as a backdrop draws the text alone and leaves both controls hidden.
Their boxes are client coordinates: the centred row is offset by the display area's own origin,
which the band's edge moves.

**The controls' face:** they are `BS_OWNERDRAW` — the owner window answers their
`WM_DRAWITEM` with `media_overlay_draw_button()`, exactly like a band button: the
"Button" theme in the control's state (normal/hot/pressed/disabled), a focus rectangle,
and the glyph of the command the control carries, centred in the box left by
`ERROR_ICON_MARGIN_LOGICAL` = 2 logical px of clearance, in ink that reads against the
face and dimmed by `DISABLED_INK_DIM` when disabled. The hot state comes from a subclass
of the stock `BUTTON` window proc, the same trick the band uses.

## The "Loading..." overlay

`media_overlay_wanted(m)` is true when the item's loader has its overlay armed -
the decode has run for at least `loading-overlay-ms` (10 ms by default) - and the item's own media is not on
screen: `media_item_present(m)` is false, or the pixels displayed are a preview
(`_preview`).
A handler decode clears the flag as it publishes its terminal stage; a video decode
leaves it set, because that stage carries geometry only (`doc/video.md`).
`media_composite(...)` draws it centred in the pane it is given;
`media_draw_loading(m, dc, pane, view_x, view_y)` draws it for a pane still held by the
media of the unit this item replaced (`doc/split.md`). Both end in
`media_overlay_draw_loading()`, a `render_text_font()` run centred in the pane, never
covering the control bar. The run is painted twice: one device pixel down and right in
shadow ink, then at its own position in `text-color`. Shadow ink is the extreme farthest
from `text-color` (`media_overlay_shadow_color()`: black when text luminance is ≥ 128,
white below). While the media pane is on the device the same text is lettered by
`media_overlay_picture(window, gpu, wide, shadow)` into a picture the pane centres over
its media (`doc/gpu.md`), and the CPU run is skipped. Arming and clearing both post a
`WM_APP` nudge (`doc/loaderthread.md`), so the text appears and disappears without user
input.

`media_destroy(media)` records where playback or reading stopped (`media_remember_position`:
the video offset, the animation frame, the text pane's top line — all through the window's position
store, while that window is still there), then clears the item, releases the watch
registration, the refine cache and the overlay, and empties the text pane. A playback
object the loader still runs has its window taken away first (`video_detach_window`). Its
loader is the last thing left:
with no body in flight, `destroy` drops the layer list, closes the loader (destroying a
playback object it runs and returning the worker to the pool) and frees the item; with
one running, `_owner_window` is set to NULL and the item — layer list included — is
handed to that thread, which closes its loader and frees the item with `media_release`
when its body ends. `MediaSplit` does the same for the unit's sides and their
backdrops (`doc/split.md`).

## Tests

Golden pixels and error rendering: T4.1–T4.13, T4.15, T4.24, T4.30. Async display and
overlay: T5.1–T5.5, T5.8, T5.11, T5.12, T5.14, T5.19, T5.20, T42.9, T42.48. Vector media:
T9.3–T9.9. Split units:
T11.13–T11.18, T11.24. See `doc/selftest.md`.
