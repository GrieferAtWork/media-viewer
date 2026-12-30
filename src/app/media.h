#ifndef APP_MEDIA_H
#define APP_MEDIA_H

#include "definc.h"

#include <windows.h>
#include "image.h"
#include "gpu.h"
#include "mediatype.h"
#include "loaderthread.h"
#include "anim.h"
#include "video.h"
#include "textview.h"
#include "transform.h"
#include "ui_bar.h"      /* BarAreas: the control band and the display area */
#include "media_overlay.h"
#include "media_refine.h"

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
 * media.c - one media item and everything needed to show it: the file it was
 * created with, its decode thread, its zoom/pan, its overlay, its change-watch
 * registration and, for a text item, its Scintilla pane. It shows exactly one
 * item, so several Media objects can run side by side (doc/media.md).
 * -------------------------------------------------------------------------- */

/* One media item. Its members belong to media.c. */
typedef struct Media Media;

/* A pane of the display area: the region a media item is painted into. */
typedef struct PaneRect { int x, y, w, h; } PaneRect;

/* The media item for the file `path` in the window `window`: its decode thread
 * comes up with it and starts decoding that file at once. `inherit_from` - the
 * item being replaced, or NULL - hands over its zoom, pan and layer visibility
 * before the decode begins. `displayed` says
 * whether the item is on screen: an item kept only in the preload cache decodes
 * but paints nothing, opens no pane and runs no pump. NULL when the thread could
 * not be created; the reason lands in the calling thread's last-error slot.
 * media_destroy stops the thread and releases what the item holds, never the
 * object's storage. */
Media* media_create(Window* owner_window, const char* path, bool displayed,
                    const Media* inherit_from);
void   media_destroy(Media* media);

/* Release the storage of an item whose parts are already released: the loader
 * thread that was still running its decode frees it when its body ends. */
void   media_release(Media* media);

/* Hand the view of `replaced` - its zoom, its pan, its zoom rule - to `media`,
 * the object that takes its place on screen. Its layer visibility is taken over
 * only when `media` has none of its own yet. */
void media_inherit_view(Media* media, const Media* replaced);

/* The layers of this item's picture: how many its decoder reported, the name of
 * one (NULL when the file gives none), whether it is painted. Flipping one
 * returns false when the index names no layer. */
int             media_layer_count(Media* media);
const char*     media_layer_name(Media* media, int index);
bool            media_layer_visible(Media* media, int index);
bool            media_toggle_layer(Media* media, int index);

/* The layer visibility the next decode of this item composes. */
const LayerState* media_layer_request(Media* media, int* out_count);

/* The item takes over a layer array a decode of it reported: it becomes the list
 * the layer menu shows. */
void media_take_layers(Media* media, LayerState* layers, int count);

/* Put every layer back to the visibility the file itself gives. True when at least
 * one of them was different, so a recompose is due; false when the picture already
 * shows what the file says. */
bool media_layers_put_back(Media* media);

/* true when layer `index` - or any layer at all - of this item is composited with
 * a visibility its file does not give. */
bool media_layer_differs(Media* media, int index);
bool media_layers_differ_from_file(Media* media);

/* Put the layers of an item coming back on screen to the state the file was last
 * left with, or to the file's own when nothing is stored. True when a layer
 * changed, so a recompose is due. */
bool media_layers_restore(Media* media);   // [lock]

/* Recompose this item's picture on its loader thread with the visibility `want`
 * names (NULL: the visibility the file itself gives). The context its decoder
 * left open is driven again; the file is not read. false when this item has no
 * open context: nothing runs then. */
bool media_recompose(Media* media, const LayerState* want, int count);

/* Record in the window's position store where this item's playback or reading
 * stopped: the offset of a video or animation, the caret line and top line of a
 * text document. */
void media_remember_position(Media* media);   // [lock]
void media_remember_layers(Media* media);     // [lock]

/* Say whether this item is the one the pipeline shows: a preload-cache item is
 * taken off the screen before it decodes, and the cursor landing on it puts it
 * back. Nothing a non-displayed item produces reaches the window. */
void media_set_displayed(Media* media, bool displayed);   // [lock]

/* true while this item is the one the pipeline shows. */
bool media_is_displayed(Media* media);

/* Apply a stage the loader thread published. True when one was applied. The
 * frames of a playing item are taken by media_harvest_frame, never here. */
bool media_poll(Media* media);

/* The UI thread's frame step: take the frame the item's playback produced since
 * the last pass. True when the screen's frame changed. */
bool media_harvest_frame(Media* media);

/* true while this item's frames advance with time: a running animation or video. */
bool media_playing(Media* media);

/* How long the frame this item shows is held, in ms; 0 when it never moves. */
int  media_frame_delay_ms(Media* media);

/* The display time inside the file of the frame the item has queued for the
 * screen, -1 when nothing is queued. */
int  media_next_frame_ms(Media* media);

/* Feed `delta_ms` of elapsed time to the item's playback. */
void media_tick(Media* media, int delta_ms);

/* Move the item's run: `position` is the unit its seek bar counts in - a video's
 * milliseconds, an animation's frame index. false when the item has no run. */
bool media_seek(Media* media, int position);

/* The same jump, measured in milliseconds of the run. */
bool media_seek_ms(Media* media, int ms);

/* Where the item's run sits, in milliseconds; -1 when it has none. */
int  media_position_ms(Media* media);

/* The handles to the parts this item owns: the zoom/pan of its pane, its
 * overlay, its decode thread, its text pane and its playback object. The
 * members of each are private to their own module. */
Transform*      media_view(Media* media);
MediaOverlay*   media_overlay(Media* media);
LoaderThread*   media_loader(Media* media);
TextView*       media_textview(Media* media);
MediaRefine*    media_refine(Media* media);   /* the cell cache and the queued
                                               * exact-average pass of this item */

/* The playback object for this item: media_anim is the UI thread's handle (no
 * reference, not thread-safe), media_anim_ref hands out the same object with a
 * reference the caller must release with anim_release. */
Anim*           media_anim(Media* media);
Anim*           media_anim_ref(Media* media);       // [lock]

/* The playback object of a video item, NULL for every other kind. media.c owns
 * it: it comes up with the item and goes with it. */
Video*          media_video(Media* media);

/* The frame shown by an animation changed: the caches keyed on its pixels are
 * stale and the window is repainted. */
void media_frame_changed(Media* media);

/* Position the Scintilla pane of a text item. The composite paints the area the
 * pane sits on; Scintilla draws the text itself. */
void media_place_pane(Media* media, const PaneRect* pane);

/* Place a neighbour's text pane as a preview at `place`: its document is opened if
 * the item only held one. false when there is no document to show. */
bool media_preview_place(Media* media, const PaneRect* place);

/* Take a neighbour's preview pane off the screen: the preview it stood on is gone,
 * its document stays in the item. */
void media_preview_unplace(Media* media);

/* true when this item's decode is in flight past the 10 ms mark and has nothing of
 * its own on screen yet: the pane it is about to fill carries the loading text. */
bool media_overlay_wanted(Media* media);

/* The "Loading..." text of a decode that has produced nothing to show yet,
 * centred in `pane`, the region this item is about to fill. media_composite draws
 * it for an item that owns the pane; this is for a decode whose pane is still
 * held by the item the navigation replaced. */
void media_draw_loading(Media* media, HDC dc, const PaneRect* pane, int view_x, int view_y);

const char*   media_current_path(Media* media);
bool          media_has_pixels(Media* media);

/* The item's picture on the pane's device: media_show_picture hands `picture` to
 * the item, which owns it from then on (the caller must set its own pointer to
 * NULL); media_picture returns the item's picture, borrowed, NULL when it has
 * none. */
void              media_show_picture(Media* media, GpuRenderer* gpu, GpuPicture* picture);
const GpuPicture* media_picture(Media* media);
const char*   media_error_text(Media* media);
MediaKind     media_kind(Media* media);

/* true when the item is media the user can look at: a file is loaded and it did
 * not come back as an error. */
bool          media_can_display(Media* media);

/* Something occupies the pane: pixels, or the error text that replaced them. */
bool          media_item_present(Media* media);

/* What the handler reported about the file: whether it can produce successive
 * frames, how many frames it has (1 for a still, 0 when the count is unknown),
 * and how many times the sequence plays (0 = forever). */
bool          media_is_animated(Media* media);

/* true when the item is media rasterized for each paint (SVG): no decoded
 * bitmap is held, the handler keeps the parsed geometry. */
bool          media_is_vector(Media* media);

/* The size the media's own picture has: the decoded frame, the natural extent of
 * a vector drawing, or the resolution a preview stands for. 0/0 while nothing has
 * been decoded. */
void          media_natural_size(Media* media, int* w, int* h);

/* Compose this item into the world buffer `dst` (world_w x world_h, BGRA) inside
 * `pane`, the part of the display area it fills. `view_x`/`view_y` are the viewport
 * origin in that buffer: a pure pan keeps the scene and only the newly exposed
 * strips are painted, otherwise the viewport is centred and the pane composited
 * whole. Returns true when the item painted something (pixels or the error view);
 * false means the render fallback (status text) applies. `preview` is the view-order
 * neighbour a pan stands beside the media, drawn by the device in the same frame;
 * NULL when there is none. */
bool media_composite(Media* media, HDC dc, pixel_bgra* dst, int world_w, int world_h,
                     int* view_x, int* view_y, int client_w, int client_h,
                     const BarAreas* areas, const PaneRect* pane, const GpuPreview* preview);

/* Paint this item's picture into the world buffer: it is displayed as `view` (its
 * own coordinates inside the buffer) and only the part inside `clip` is written.
 * false when the item has no picture of its own. */
bool media_paint_preview(Media* media, pixel_bgra* dst, int world_w,
                         const RECT* view, const RECT* clip, const Config* cfg);

/* Forgets the composited scene: a new composite buffer holds none. */
void media_scene_reset(Media* media);

/* Forgets the display background last painted around the media rect. */
void media_background_reset(Media* media);

#ifndef WITHOUT_TESTS
/* The self-test constructor: the same item, with its decode waited for. */
Media* test_media_create(Window* owner_window, const char* path);

/* Blocks until this item's decode is terminal; timeout_ms is a safety net. */
bool test_media_wait_loaded(Media* media, int timeout_ms);

/* true while this item's decode is pending or in flight. */
bool test_media_loading(Media* media);

/* true when the on-screen pixels came from an embedded preview, not the media. */
bool test_media_displayed_is_preview(Media* media);

/* Retire everything the item holds: pixels, error text, pane, playback, vector
 * context. The object itself stays usable. */
void test_media_clear(Media* media);          // [lock]

const Image*  test_media_image(Media* media);

/* The scratch a vector item rasterizes each paint into: its size is the pane the
 * item fills, NULL when the item is not a vector. */
const Image*  test_media_vector_raster(Media* media);

MediaFormat   test_media_format(Media* media);

/* UTF-8 bytes of this item's text document: the pane's own when it holds one,
 * the document an item decoded in the preload cache is holding for it. */
size_t        test_media_text_length(Media* media);

int           test_media_frame_count(Media* media);
int           test_media_loops(Media* media);

/* How many seeks this item's run has taken. */
int           test_media_seek_count(Media* media);

/* Size of the decoded image, 0/0 when there is none. */
void test_media_image_size(Media* media, int* w, int* h);

/* Rectangle of the image inside the client area, clipped to the pane. */
void test_media_display_rect(Media* media, int* x0, int* y0, int* x1, int* y1);
#endif // !WITHOUT_TESTS
#endif
