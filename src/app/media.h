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
#include "media_refine.h"

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
   media.c - one media item and everything needed to show it.

   A Media owns the file it was created with, its decode thread, its zoom/pan,
   its overlay, the change-watch registration of that file and - for a text item
   - its Scintilla pane. It shows exactly one item: nothing in it knows about
   more than one, so two Media objects can run side by side (split.c) or in two
   windows.

   Decoding happens on that item's loader thread (loaderthread.c), which comes
   up with the constructor and decodes the one path it was given. The UI thread
   never waits for it: it applies a stage with media_poll on its next composite
   pass. A stage is an embedded preview, the finished media, or the reason the
   decode failed.

   test_media_create is the self-test suite's constructor: it blocks until that
   decode is terminal, so the item is on screen when the call returns.

   The composite draws into render.c's composite buffer, inside the pane it is
   given, and reports where the viewport ended up. Every entry point asserts the
   item it is given; a caller whose pipeline holds none decides that first.

   | what a Media holds          | who reads it                              |
   |-----------------------------|-------------------------------------------|
   | its loader thread           | media_loader(), loaderthread.c            |
   | its pixels or its error     | media_composite(), the observables        |
   | its zoom/pan                | media_view(), input.c                     |
   | its overlay                 | media_overlay()                           |
   | its playback                | media_anim()                              |
   | its text pane               | media_textview()                          |
   | its watch registration      | watch.c, released when the item goes      |
   -------------------------------------------------------------------------- */

/* One media item. Its members belong to media.c. */
typedef struct Media Media;

/* A pane of the media area: the region a media item is painted into. */
typedef struct PaneRect { int x, y, w, h; } PaneRect;

/* The media item for the file `path` in the window `window`: its decode thread
   comes up with it and starts decoding that file at once. NULL when the thread
   could not be created; the reason lands in the calling thread's last-error slot.
   media_destroy stops the thread and releases what the item holds, never the
   object's storage. */
Media* media_create(Window* owner_window, const char* path);
void   media_destroy(Media* media);

/* Hand the view of `replaced` - its zoom, its pan, its zoom rule - to `media`,
   the object that takes its place on screen. */
void media_inherit_view(Media* media, const Media* replaced);

/* Apply a stage the loader thread published, and take the frame playback just
   produced. Returns true when either changed what is on screen. Called from the
   UI thread's composite pass. */
bool media_poll(Media* media);

/* The handles to the parts this item owns: the zoom/pan of its pane, its
   overlay, its decode thread, its text pane and its playback object. The
   members of each are private to their own module. */
Transform*      media_view(Media* media);
MediaOverlay*   media_overlay(Media* media);
LoaderThread*   media_loader(Media* media);
TextView*       media_textview(Media* media);
MediaRefine*    media_refine(Media* media);   /* the cell cache and the queued
                                               exact-average pass of this item */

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

/* true when this item's decode is in flight past the 10 ms mark and has nothing of
   its own on screen yet: the pane it is about to fill carries the loading text. */
bool media_overlay_wanted(Media* media);

/* The "Loading..." text of a decode that has produced nothing to show yet,
   centred in `pane`, the region this item is about to fill. media_composite draws
   it for an item that owns the pane; this is for a decode whose pane is still
   held by the item the navigation replaced. */
void media_draw_loading(Media* media, HDC dc, const PaneRect* pane, int view_x, int view_y);

const char*   media_current_path(Media* media);
bool          media_has_pixels(Media* media);
const char*   media_error_text(Media* media);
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

/* true when the item is media rasterized for each paint (SVG): no decoded
   bitmap is held, the handler keeps the parsed geometry. */
bool          media_is_vector(Media* media);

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

/* The exact linear downsample the composite left undone is queued in the item's
   MediaRefine, kept and walked by media_refine.c: see media_refine.h. */


#ifndef WITHOUT_TESTS
/* The self-test suite's constructor: the same item, with its decode waited for
   before the call returns. */
Media* test_media_create(Window* owner_window, const char* path);

/* Wait for this item's decode to reach a final state. The wait blocks on the
   loader's state event; timeout_ms is a safety net. */
bool test_media_wait_loaded(Media* media, int timeout_ms);

/* true while this item's decode is pending or in flight. */
bool test_media_loading(Media* media);

/* true when the on-screen pixels came from an embedded preview, not the media. */
bool test_media_displayed_is_preview(Media* media);

/* Retire everything the item holds: pixels, error text, pane, playback, vector
   context. The object itself stays usable. */
void test_media_clear(Media* media);          // [lock]

const Image*  test_media_image(Media* media);

MediaFormat   test_media_format(Media* media);

int           test_media_frame_count(Media* media);
int           test_media_loops(Media* media);

/* Size of the decoded image, 0/0 when there is none. */
void test_media_image_size(Media* media, int* w, int* h);

/* Rectangle of the image inside the client area, clipped to the pane. */
void test_media_display_rect(Media* media, int* x0, int* y0, int* x1, int* y1);
#endif // !WITHOUT_TESTS
#endif
