#ifndef APP_MEDIA_H
#define APP_MEDIA_H

#include "definc.h"
//

#include <windows.h>
#include "image.h"
#include "mediatype.h"
#include "loaderthread.h"
#include "anim.h"
#include "textview.h"
#include "transform.h"
#include "media_refine.h"
#include "media_overlay.h"
#include "vieworder.h"

/* --------------------------------------------------------------------------
   media.c - the media item currently on screen.

   Decoding happens on the loader thread (loaderthread.c). The UI thread asks
   for a file with media_load_request, keeps painting the item it already has,
   and applies a stage with media_poll on its next composite pass. A stage is an
   embedded preview, the finished media, or the reason the decode failed.

   media_load() decodes on the calling thread through the same path - probe the
   file, take the handler the registry routes it to, open it (header only), let
   it load, take its first frame and close it. Any failure - unreadable file,
   unknown format, a handler without a decoder - leaves the library's own
   technical description in the error text, which the composite draws in place of
   the media together with an "Open Externally" button.

   The composite draws into render.c's composite buffer and reports where the image
   landed.
   -------------------------------------------------------------------------- */

/* Queue a decode on the loader thread and return its request handle, or NULL for
   an empty path. This module holds the handle's reference and releases it when
   a newer request is posted or the media item is shut down. Returns immediately:
   the UI thread never waits here. */
LoaderThreadRequest* media_load_request(const char* path);

/* Apply a stage the loader thread published, and take the frame playback just
   produced. Returns true when either changed what is on screen. Called from the
   UI thread's composite pass. */
bool media_poll(void);

/* Wait for the newest request this module queued to reach a final state. The
   wait blocks on the loader's state event; timeout_ms is a safety net. */
bool test_media_wait_loaded(int timeout_ms);

/* true while a decode of a queued request is pending or in flight. */
bool test_media_loading(void);

/* true when the on-screen pixels came from an embedded preview, not the
   media file. */
bool test_media_displayed_is_preview(void);

/* The request this module last queued, or NULL. Not owned by the caller: take a
   reference with test_loader_request_retain before keeping the handle. */
LoaderThreadRequest* test_media_current_request(void);

/* The request queued for the current unit's description side, or NULL. */
LoaderThreadRequest* test_media_text_request(void);

/* Step along the view-order. Navigation supersedes a decode in flight; the item
   on screen stays until the new one is ready. Returns the request handle, or
   NULL when there is nothing to show. */
LoaderThreadRequest* media_go_prev(void);
LoaderThreadRequest* media_go_next(void);

/* Decode `path` on the calling thread. Returns true when pixels are available,
   false when the item carries an error instead. The previous item is replaced. */
bool media_load(const char* path);

/* Drop the current item (pixels, error text, button visibility). */
void media_clear(void);

/* Initialize the zoom/pan model of the media area, which this module owns.
   Call once, before anything is composited. `media_view()` is the object every
   transform call works on; its members are private to transform.c. false when
   the decode thread this module owns could not come up. */
bool          media_init(void);
Transform*    media_view(void);

/* The overlay object this module owns for the media area: its "Loading..." text
   and the error view with its "Open Externally" button. Its members are private
   to media_overlay.c. */
MediaOverlay* media_overlay(void);

/* The view order this module owns: the list Prev/Next walk, filled by the
   enumeration thread. Its members are private to vieworder.c. */
ViewOrder*    media_view_order(void);

/* The decode thread this module owns. Its members are private to
   loaderthread.c; every request, stage and wait works on this object. */
LoaderThread* media_loader(void);

/* The playback object for the animation on screen - one object per animated
   item, its members private to anim.c. `media_getanim` is the UI thread's
   handle: no reference attached, and valid only while media.c still holds the
   item. `media_getanimref` hands out the same object with a reference that the
   caller must give back with anim_release. */
Anim*         media_getanim(void);
Anim*         media_getanimref(void);   // [lock]

/* The Scintilla pane this module owns for the text side of the unit on screen,
   or NULL while no pane object exists. It is created when a document arrives
   and destroyed with the module; every event that reaches the pane goes through
   the calls below. */
TextView* media_textview(void);
bool      media_textview_handle_notify(LPARAM lp);
void      media_textview_forward_message(UINT msg, WPARAM wp, LPARAM lp);
bool      media_textview_is_focused(void);
void      media_textview_clear_focus(void);

/* The frame shown by an animation changed: the caches keyed on its pixels are
   stale and the window is repainted. */
void media_frame_changed(void);

const char*   media_current_path(void);
const Image*  test_media_image(void);
bool          media_has_pixels(void);
const char*   media_error_text(void);
MediaFormat   test_media_format(void);
MediaKind     media_kind(void);

/* true when the item on screen is media the user can look at: a file is loaded
   and it did not come back as an error. */
bool          media_can_display(void);

/* Something occupies the screen: pixels, or the error text that replaced them. */
bool          media_item_present(void);

/* What the handler reported about the file: whether it can produce successive
   frames, how many frames it has (1 for a still, 0 when the count is unknown),
   and how many times the sequence plays (0 = forever). */
bool          media_is_animated(void);
int           test_media_frame_count(void);
int           test_media_loops(void);

/* true when the item is media rasterized for each paint (SVG): no decoded
   bitmap is held, the handler keeps the parsed geometry. */
bool          media_is_vector(void);

/* Size of the decoded image, 0/0 when there is none. */
void test_media_image_size(int* w, int* h);

/* Rectangle of the image inside the client area, clipped to the media area. */
void test_media_display_rect(int* x0, int* y0, int* x1, int* y1);

/* Compose the current item into the world buffer `dst` (world_w x world_h, BGRA,
    rows `world_w` pixels apart). `view_x`/`view_y` are the viewport origin inside
    it: they move when the view is only a shift of the scene already composited,
    and the newly exposed strips are the only pixels painted. Otherwise the
    viewport is centred and the whole client area is composited. Returns true when
    the item painted something - pixels or the error view - and false when the
    render fallback (the status text) should be used. */
bool media_composite(HDC dc, unsigned char* dst, int world_w, int world_h,
                     int* view_x, int* view_y, int client_w, int client_h,
                     int media_bottom);

/* Forgets the composited scene: a new composite buffer holds none. */
void media_scene_reset(void);

/* The exact linear downsample the composite left undone lives in media_refine.c:
   see media_refine.h. */

void media_shutdown(void);

#endif
