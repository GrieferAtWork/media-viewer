#ifndef APP_SPLIT_H
#define APP_SPLIT_H

#include "definc.h"

#include <stdbool.h>
#include <windows.h>
#include "media.h"        /* Media, PaneRect */
#include "vieworder.h"

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
 * split.c - the display pipeline of a window: the unit under the cursor, its
 * separator and its panes. Side A is the media pane, side B the other pane (NULL
 * without a unit). Backdrop and layout rules: doc/split.md.
 * -------------------------------------------------------------------------- */

/* One preload slot: a view-order entry and the media object decoding it. */
typedef struct CachedItem {
    char*  _path;    /* [0..1] [owned] the view-order entry, NULL in an empty slot */
    Media* _media;   /* [0..1] [owned] the object decoding it; NULL in an empty slot */
} CachedItem;

/* The decoded neighbours of the cursor. `_slots` is as long as the matching
 * config count and holds nothing when that count is 0. */
typedef struct PreloadCache {
    CachedItem* _slots;   /* [1..1] [owned] [0.._count] nearest neighbour first */
    int         _count;   /* slots the cache has: never more than the config count */
} PreloadCache;

/* One pipeline. Its members belong to split.c. */
typedef struct MediaSplit {
    Window*    _owner_window; /* [1..1] [const] the window the panes are painted into */
    ViewOrder* _order;        /* [1..1] [const] that window's order the unit is read from */
    Media*     _a;            /* [0..1] [owned] the media object of side A */
    Media*     _b;            /* [0..1] [owned] the media object of side B */
    Media*     _prev_a;       /* [0..1] [owned] side A of the unit this one replaced,
                               * still painting the media pane until _a has something
                               * to show; used only when no cache slot holds it */
    Media*     _prev_b;       /* [0..1] [owned] likewise for the pane of side B */
    char*      _item;         /* [0..1] [owned] the view-order entry the pipeline shows,
                               * NULL until split_show puts one on it */
    char*      _a_path;       /* [0..1] [owned] the file _a decodes */
    char*      _b_path;       /* [0..1] [owned] the file _b decodes */
    char*      _left_path;    /* [0..1] [owned] the file the side A object the
                               * cursor left decodes; NULL until a navigation leaves
                               * one behind */
    PreloadCache _cache_prev; /* the entries behind the cursor, decoded in advance */
    PreloadCache _cache_next; /* the entries ahead of it */
    CachedItem   _staged;     /* a media object held for the navigation that follows it */
} MediaSplit;

/* Prepare the pipeline the caller supplies: empty, painting into `owner_window`
 * and reading that window's view order. `split_fini` releases the unit and ends
 * the instance; its storage belongs to the caller. */
void split_init(MediaSplit* split, Window* owner_window);
void split_fini(MediaSplit* split);

/* Release everything a pipeline owns: the unit's media objects, both backdrops,
 * the item and the two paths. The pipeline keeps its window and its order and can
 * take a new unit; its own storage belongs to the caller. */
void split_clear(MediaSplit* split);

/* Put the view-order entry `item` on the pipeline. An entry that is already part of
 * the unit on screen changes nothing: true when the unit on screen changed. */
bool split_show(MediaSplit* split, const char* item);

/* Read the unit on screen from the start: both of its sides get a media object of
 * their own again, decoding the files they name from the first byte. */
void split_reload(MediaSplit* split);

/* Compose the layered pictures of the unit on screen with the visibility their
 * items carry: their decode contexts stay open, so no file is read again. */
void split_recompose(MediaSplit* split);

/* The unit's two media objects: side A and side B. */
Media* split_side_a(const MediaSplit* split);
Media* split_side_b(const MediaSplit* split);

/* The media object filling the media pane and the one whose pane holds side B:
 * the unit's own side as soon as it has something to show, otherwise the object of
 * the unit this one replaced. NULL when the pane has nothing to hold at all. */
Media* split_shown_a(const MediaSplit* split);
Media* split_shown_b(const MediaSplit* split);

/* The media object whose text pane is on screen: side B's when the unit is shown
 * side by side, side A's when the entry is a text file on its own. */
Media* split_shown_pane(const MediaSplit* split);

/* Re-read the unit and apply the decode stages the pipeline's loaders published.
 * true when one of them changed what is on screen. */
bool split_poll(MediaSplit* split);

/* Take the frame each playing side of the pipeline produced since the last pass.
 * true when one of them changed what is on screen. */
bool split_harvest_frames(MediaSplit* split);

/* true when the unit is shown side by side: both sides exist and side B has no
 * error of its own. */
bool split_active(const MediaSplit* split);

const char* split_side_a_path(const MediaSplit* split);   /* the media-pane file */
const char* split_side_b_path(const MediaSplit* split);   /* the other file */
const char* split_item_path(const MediaSplit* split);     /* the entry the cursor is on */

/* true when `path` is one of the two files of the unit on screen. */
bool split_item_in_unit(const MediaSplit* split, const char* path);

/* Bring the preload caches to the cursor: the window of entries around it is
 * recomputed and the nearest empty slots are started while the thread cap allows
 * it. Called by the UI thread when navigation changes, when the config counts
 * change, and when a cached decode ended. */
void split_preload_sync(MediaSplit* split);

/* Destroy the cached media object for `path` - its file changed or was deleted.
 * true when a slot held it. */
bool split_cache_drop(MediaSplit* split, const char* path);

/* Divides the display area of `areas` into the media pane and the pane of side B.
 * false when the unit is not shown side by side: then `media` is the whole area and
 * `text` is empty. The clamp below keeps the boundary at least one pixel inside the
 * area, so a pane is empty only when the area is one pixel wide along the split axis. */
bool split_rects(const MediaSplit* split, const BarAreas* areas,
                 PaneRect* media, PaneRect* text);

/* The separator: a pointer on it starts a drag; a drag moves it and writes the
 * new ratio into the split-separator config key. Both paths clamp the ratio to
 * the range `split-separator-limit` allows. */
bool split_separator_grab(const MediaSplit* split, int x, int y);
void split_separator_drag(MediaSplit* split, int x, int y);

/* Move the separator so the media pane's shape matches the aspect ratio of the
 * media in it, clamped to `split-separator-auto-limit` (and to
 * `split-separator-limit`). Does nothing when there is no unit on screen or the
 * media has no size yet. */
void split_separator_auto(MediaSplit* split);

/* The pointer shape over the separator: the resize cursor of the split axis. */
HCURSOR split_separator_cursor(const MediaSplit* split);

/* The media pane's origin and the pointer position inside it: the transform
 * works in pane-local coordinates. A pointer outside the pane is clamped to it. */
void split_media_pointer(const MediaSplit* split, int x, int y,
                         int* local_x, int* local_y);

/* Forget the scenes and the backgrounds every media object the pipeline holds
 * painted: a new composite buffer contains none of them. */
void split_reset_buffers(MediaSplit* split);

/* Composite the unit: the media pane, side B's pane placed over its area, and the
 * "Loading..." text of every side whose own file is still decoding. Returns true
 * when the display area holds something - pixels, a raster, an error view or the
 * loading text - and false when it is empty. */
bool split_composite(MediaSplit* split, HDC dc, pixel_bgra* dst, int world_w, int world_h,
                     int* view_x, int* view_y, const BarAreas* areas);


#ifndef WITHOUT_TESTS
/* true when every decode the pipeline holds is at rest. */
bool test_split_wait_idle(const MediaSplit* split, int timeout_ms);

/* Wait for every decode the pipeline holds and apply the stages they published. */
void test_split_wait_loaded(MediaSplit* split);

/* The reason side B is not there, or an empty string. */
const char* test_split_side_b_error(const MediaSplit* split);

/* true when the pipeline holds no backdrop: every pane is painted by the unit's
 * own side. */
bool test_split_has_no_backdrop(const MediaSplit* split);

/* The media object the preload cache holds for the `delta`-th file from the
 * cursor (delta < 0 behind it, > 0 ahead), NULL when that slot is empty. Files
 * of the unit on screen are not counted. */
Media* test_split_cached_side(const MediaSplit* split, int delta);

/* The view-order entry slot `delta` names, NULL when the slot is empty. */
const char* test_split_cached_path(const MediaSplit* split, int delta);

/* How many slots of each cache hold a media object; the return value is their
 * total. */
int test_split_cached_count(const MediaSplit* split, int* prev, int* next);

/* How many cached decodes still hold a loader worker. */
int test_split_cached_running(const MediaSplit* split);

/* true when every cached decode has come to rest: its decode ended and its
 * worker is back in the pool, unless its loader still has a pump to run. */
bool test_split_wait_cached(const MediaSplit* split, int timeout_ms);
#endif // !WITHOUT_TESTS
#endif
