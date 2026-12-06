#ifndef APP_SPLIT_H
#define APP_SPLIT_H

#include "definc.h"
//

#include <stdbool.h>
#include <windows.h>
#include "media.h"        /* Media, PaneRect */
#include "vieworder.h"

/* --------------------------------------------------------------------------
   split.c - the display pipeline for one view-order entry.

   The pipeline is one media object for the item the cursor is on, plus a second
   one for the description file of the same name directly beside it in the order:
   the media in one pane of the media area, the description in the other. Which
   names count as descriptions is the split-text-pattern config key; with the
   layout set to "none" there is no unit at all.

   Each side is a Media of its own, decoding its own file on its own loader
   thread, so both files decode at the same time. The order fills in lazily, so
   the unit is re-read on every composite pass and a side that appears or goes
   away gets its own media object then.

   | state                     | means                                        |
   |---------------------------|----------------------------------------------|
   | split_active()            | the unit on screen is shown side by side     |
   | split_has_media()         | the media pane belongs to this split         |
   | split_media_path()/text   | the two files of the unit, NULL when absent  |
   | split_rects(...)          | the two panes the media area is divided into |
   -------------------------------------------------------------------------- */

/* One pipeline. Its members belong to split.c. */
typedef struct MediaSplit MediaSplit;

/* The pipeline for the view-order entry `item` in the window `window`, reading
   the order `order`: its media objects come up with it. NULL when neither side
   could be created. */
MediaSplit* split_create(HWND window, ViewOrder* order, const char* item);
void        split_destroy(MediaSplit* split);

/* The media object of the media side and the one of the description side. */
Media* split_media(MediaSplit* split);
Media* split_text_media(MediaSplit* split);

/* Re-read the view order for the current item. true when the unit changed. */
bool split_refresh(MediaSplit* split);

/* true when the unit is shown side by side: both files are in the order, the
   layout is not "none" and the description has no error of its own. */
bool split_active(const MediaSplit* split);

/* true when the media pane of the window is this split's media object. */
bool split_has_media(const MediaSplit* split);

const char* split_media_path(const MediaSplit* split);   /* the non-text side */
const char* split_text_path(const MediaSplit* split);    /* the description side */
const char* split_item_path(const MediaSplit* split);    /* the entry the cursor is on */

/* true when `path` is one of the two files of the unit on screen. */
bool split_item_in_unit(const MediaSplit* split, const char* path);

/* Divides the media area (client_w x media_bottom) into the media pane and the
   text pane. false when the unit is not shown: then `media` is the whole area.
   A pane can be empty (a separator ratio of 0.0 or 1.0). */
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


/* Composite the unit: the media side inside the media pane, the description pane
   placed over its area. */
bool split_composite(MediaSplit* split, HDC dc, unsigned char* dst, int world_w, int world_h,
                     int* view_x, int* view_y, int client_w, int client_h, int media_bottom);


/* The reason the description is not there, or an empty string. */
const char* test_split_text_error(const MediaSplit* split);

#endif
