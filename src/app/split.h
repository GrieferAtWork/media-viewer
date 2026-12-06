#ifndef APP_SPLIT_H
#define APP_SPLIT_H

#include "definc.h"
//

#include <stdbool.h>
#include <windows.h>
#include "media.h"        /* Media, PaneRect */
#include "vieworder.h"

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
   split.c - the display pipeline of a window.

   The pipeline shows a unit: the entry the cursor is on, plus the file with the
   same name and a different extension directly beside it in the order. Each side
   of a unit is a Media of its own, decoding its own file on its own loader
   thread, so both files decode at the same time. Side A is shown in the media pane,
   side B in the other one; which names count as side B is the split-text-pattern
   config key. With the layout set to "none" there is no unit and the entry alone is
   side A.

   Every pane is filled by its own side as soon as that side has something to show.
   While it is still decoding, the pane keeps the media object of the unit this one
   replaced - the backdrop - and carries its "Loading..." text. A pane the unit has
   no side for has no backdrop.

   | side   | where it is shown                    |
   |--------|--------------------------------------|
   | A      | the media pane                       |
   | B      | the other pane, NULL without a unit  |

   Every entry point asserts the pipeline it is handed.
   -------------------------------------------------------------------------- */

/* One pipeline. Its members belong to split.c. */
typedef struct MediaSplit {
    Window*    _owner_window;   /* [1..1] [const] the window the panes are painted into  */
    ViewOrder* _order;        /* [1..1] [const] that window's order the unit is read from */
    Media*     _a;            /* [0..1] [owned] the media object of side A             */
    Media*     _b;            /* [0..1] [owned] the media object of side B             */
    Media*     _prev_a;       /* [0..1] [owned] side A of the unit this one replaced,
                              still painting the media pane until _a has something
                              to show                                                  */
    Media*     _prev_b;       /* [0..1] [owned] likewise for the pane of side B        */
    char*      _item;         /* [0..1] [owned] the view-order entry the pipeline shows,
                              NULL until split_show puts one on it                   */
    char*      _a_path;       /* [0..1] [owned] the file _a decodes                    */
    char*      _b_path;       /* [0..1] [owned] the file _b decodes                    */
} MediaSplit;

/* Prepare the pipeline the caller supplies: empty, painting into `owner_window`
   and reading that window's view order. `split_fini` releases the unit and ends
   the instance; its storage belongs to the caller. */
void split_init(MediaSplit* split, Window* owner_window);
void split_fini(MediaSplit* split);

/* Release everything a pipeline owns: the unit's media objects, both backdrops,
   the item and the two paths. The pipeline keeps its window and its order and can
   take a new unit; its own storage belongs to the caller. */
void split_clear(MediaSplit* split);

/* Put the view-order entry `item` on the pipeline. An entry that is already part of
   the unit on screen changes nothing. */
void split_show(MediaSplit* split, const char* item);

/* Read the unit on screen from the start: both of its sides get a media object of
   their own again, decoding the files they name from the first byte. */
void split_reload(MediaSplit* split);

/* The unit's two media objects: side A and side B. */
Media* split_side_a(const MediaSplit* split);
Media* split_side_b(const MediaSplit* split);

/* The media object filling the media pane and the one whose pane holds side B:
   the unit's own side as soon as it has something to show, otherwise the object of
   the unit this one replaced. NULL when the pane has nothing to hold at all. */
Media* split_shown_a(const MediaSplit* split);
Media* split_shown_b(const MediaSplit* split);

/* The media object whose text pane is on screen: side B's when the unit is shown
   side by side, side A's when the entry is a text file on its own. */
Media* split_shown_pane(const MediaSplit* split);

/* Re-read the unit and harvest every decode the pipeline holds. true when
   something changed what is on screen. */
bool split_poll(MediaSplit* split);

/* true when the unit is shown side by side: both sides exist and side B has no
   error of its own. */
bool split_active(const MediaSplit* split);

const char* split_side_a_path(const MediaSplit* split);   /* the media-pane file */
const char* split_side_b_path(const MediaSplit* split);   /* the other file      */
const char* split_item_path(const MediaSplit* split);     /* the entry the cursor is on */

/* true when `path` is one of the two files of the unit on screen. */
bool split_item_in_unit(const MediaSplit* split, const char* path);

/* Divides the media area (client_w x media_bottom) into the media pane and the
   pane of side B. false when the unit is not shown side by side: then `media` is
   the whole area. A pane can be empty (a separator ratio of 0.0 or 1.0). */
bool split_rects(const MediaSplit* split, int client_w, int media_bottom,
                 PaneRect* media, PaneRect* text);

/* The separator: a pointer on it starts a drag; a drag moves it and writes the
   new ratio into the split-separator config key. */
bool split_separator_grab(const MediaSplit* split, int x, int y);
void split_separator_drag(MediaSplit* split, int x, int y);

/* The pointer shape over the separator: the resize cursor of the split axis. */
HCURSOR split_separator_cursor(const MediaSplit* split);

/* The media pane's origin and the pointer position inside it: the transform
   works in pane-local coordinates. A pointer outside the pane is clamped to it. */
void split_media_pointer(const MediaSplit* split, int x, int y,
                         int* local_x, int* local_y);

/* Forget the composited scenes of every media object the pipeline holds: a new
   composite buffer contains none of them. */
void split_reset_scenes(MediaSplit* split);

/* Composite the unit: the media pane, side B's pane placed over its area, and the
   "Loading..." text of every side whose own file is still decoding. Returns true
   when the media area holds something - pixels, a raster, an error view or the
   loading text - and false when it is empty. */
bool split_composite(MediaSplit* split, HDC dc, unsigned char* dst, int world_w, int world_h,
                     int* view_x, int* view_y, int client_w, int client_h, int media_bottom);


#ifndef WITHOUT_TESTS
/* true when every decode the pipeline holds is at rest. */
bool test_split_wait_idle(const MediaSplit* split, int timeout_ms);

/* Wait for every decode the pipeline holds and apply the stages they published. */
void test_split_wait_loaded(MediaSplit* split);

/* The reason side B is not there, or an empty string. */
const char* test_split_side_b_error(const MediaSplit* split);

/* true when the pipeline holds no backdrop: every pane is painted by the unit's
   own side. */
bool test_split_has_no_backdrop(const MediaSplit* split);
#endif // !WITHOUT_TESTS
#endif
