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
#include "media_overlay.h"

/* --------------------------------------------------------------------------
   media.c - one media item and everything needed to show it.

   A Media owns its decode thread, its zoom/pan, its overlay and - for a text
   item - its Scintilla pane. It shows exactly one item: nothing in it knows
   about more than one, so two Media objects can run side by side (split.c) or
   in two windows.

   Decoding happens on that item's loader thread (loaderthread.c). The UI thread
   asks for a file with media_load_request, keeps painting the item it already
   has, and applies a stage with media_poll on its next composite pass. A stage
   is an embedded preview, the finished media, or the reason the decode failed.

   media_load() decodes on the calling thread through the same path - probe the
   file, take the handler the registry routes it to, open it (header only), let
   it load, take its first frame and close it. Any failure - unreadable file,
   unknown format, a handler without a decoder - leaves the library's own
   technical description in the error text, which the composite draws in place of
   the media together with an "Open Externally" button.

   The composite draws into render.c's composite buffer, inside the pane it is
   given, and reports where the viewport ended up.

   | what a Media holds          | who reads it                              |
   |-----------------------------|-------------------------------------------|
   | its loader thread           | media_loader(), loaderthread.c            |
   | its pixels or its error     | media_composite(), the observables        |
   | its zoom/pan                | media_view(), input.c                     |
   | its overlay                 | media_overlay()                           |
   | its playback                | media_anim()                              |
   | its text pane               | media_textview()                          |
   -------------------------------------------------------------------------- */

/* One media item. Its members belong to media.c. */
typedef struct Media Media;

/* A pane of the media area: the region a media item is painted into. */
typedef struct PaneRect { int x, y, w, h; } PaneRect;

/* A media item for the window `window`: its decode thread comes up with it.
   NULL when the thread could not be created; the reason lands in the calling
   thread's last-error slot. media_destroy stops the thread and releases what the
   item holds, never the object's storage. */
Media* media_create(HWND window);
void   media_destroy(Media* media);

/* Queue a decode on this item's loader thread and return its request handle, or
   NULL for an empty path. The item holds the handle's reference and releases it
   when a newer request is posted or the item is destroyed. Returns immediately:
   the UI thread never waits here. */
LoaderThreadRequest* media_load_request(Media* media, const char* path);

/* Apply a stage the loader thread published, and take the frame playback just
   produced. Returns true when either changed what is on screen. Called from the
   UI thread's composite pass. */
bool media_poll(Media* media);

/* Wait for the newest request this item queued to reach a final state. The wait
   blocks on the loader's state event; timeout_ms is a safety net. */
bool test_media_wait_loaded(Media* media, int timeout_ms);

/* true while a decode of a queued request is pending or in flight. */
bool test_media_loading(Media* media);

/* true when the on-screen pixels came from an embedded preview, not the media. */
bool test_media_displayed_is_preview(Media* media);

/* The request this item last queued, or NULL. Not owned by the caller: take a
   reference with test_loader_request_retain before keeping the handle. */
LoaderThreadRequest* test_media_current_request(Media* media);

/* Decode `path` on the calling thread. Returns true when pixels are available,
   false when the item carries an error instead. The previous item is replaced. */
bool media_load(Media* media, const char* path);

/* Drop the current item (pixels, error text, button visibility). */
void media_clear(Media* media);             // [lock]

/* The handles to the parts this item owns: the zoom/pan of its pane, its
   overlay, its decode thread, its text pane and its playback object. The
   members of each are private to their own module. */
Transform*      media_view(Media* media);
MediaOverlay*   media_overlay(Media* media);
LoaderThread*   media_loader(Media* media);
TextView*       media_textview(Media* media);

/* The playback object for the animation in this item: one object per animated
   item. `media_anim` is the UI thread's handle: no reference attached, valid
   only while the item still holds it. `media_anim_ref` hands out the same object
   with a reference the caller must give back with anim_release. */
Anim*           media_anim(Media* media);           // [lock]
Anim*           media_anim_ref(Media* media);       // [lock]

/* The frame shown by an animation changed: the caches keyed on its pixels are
   stale and the window is repainted. */
void media_frame_changed(Media* media);

/* Position the Scintilla pane of a text item. The composite paints the area the
   pane sits on; Scintilla draws the text itself. */
void media_place_pane(Media* media, const PaneRect* pane);

const char*   media_current_path(Media* media);
const Image*  test_media_image(Media* media);
bool          media_has_pixels(Media* media);
const char*   media_error_text(Media* media);
MediaFormat   test_media_format(Media* media);
MediaKind     media_kind(Media* media);

/* true when the item is media the user can look at: a file is loaded and it did
   not come back as an error. */
bool          media_can_display(Media* media);

/* Something occupies the pane: pixels, or the error text that replaced them. */
bool          media_item_present(Media* media);

/* What the handler reported about the file: whether it can produce successive
   frames, how many frames it has (1 for a still, 0 when the count is unknown),
   and how many times the sequence plays (0 = forever). */
bool          media_is_animated(Media* media);
int           test_media_frame_count(Media* media);
int           test_media_loops(Media* media);

/* true when the item is media rasterized for each paint (SVG): no decoded
   bitmap is held, the handler keeps the parsed geometry. */
bool          media_is_vector(Media* media);

/* Size of the decoded image, 0/0 when there is none. */
void test_media_image_size(Media* media, int* w, int* h);

/* Rectangle of the image inside the client area, clipped to the pane. */
void test_media_display_rect(Media* media, int* x0, int* y0, int* x1, int* y1);

/* Compose this item into the world buffer `dst` (world_w x world_h, BGRA, rows
   `world_w` pixels apart), inside `pane` - the part of the media area the item
   fills. `view_x`/`view_y` are the viewport origin inside the buffer: they move
   when the view is only a shift of the scene already composited, and the newly
   exposed strips are the only pixels painted. Otherwise the viewport is centred
   and the pane is composited whole. Returns true when the item painted
   something - pixels or the error view - and false when the render fallback
   (the status text) should be used. */
bool media_composite(Media* media, HDC dc, unsigned char* dst, int world_w, int world_h,
                     int* view_x, int* view_y, int client_w, int client_h,
                     int media_bottom, const PaneRect* pane);

/* Forgets the composited scene: a new composite buffer holds none. */
void media_scene_reset(Media* media);

/* The exact linear downsample the composite left undone lives in media_refine.c:
   see media_refine.h. */

#endif
