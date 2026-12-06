#ifndef APP_SPLIT_H
#define APP_SPLIT_H

#include "definc.h"

#include <stdbool.h>
#include <windows.h>
#include "loader.h"     /* TextDoc */

/* --------------------------------------------------------------------------
   split.c - a media item and the description file of the same name beside it in
   the view order is one unit, shown side by side: the media in one pane of the
   media area, the description in the other. Which names count as descriptions
   is the split-text-pattern config key; with the layout set to "none" there is
   no unit at all.

   | state                         | means                                        |
   |-------------------------------|----------------------------------------------|
   | split_active()                | the item on screen is such a unit            |
   | split_media_path()/text_path  | the two files of the unit, NULL when absent  |
   | split_rects(...)              | the two panes the media area is divided into |

   The unit is re-evaluated on every composite pass: the view order fills in
   lazily, so a pair only becomes a unit once both entries are in it.
   -------------------------------------------------------------------------- */

typedef struct PaneRect { int x, y, w, h; } PaneRect;

/* The view-order entry the cursor is on. Starts a fresh unit for it. */
void split_set_item(const char* path);

/* Re-read the view order for the current item. true when the unit changed. */
bool split_refresh(void);

bool        split_active(void);
const char* split_media_path(void);     /* the non-text side */
const char* split_text_path(void);      /* the description side  */
const char* split_item_path(void);      /* the entry the cursor is on */

/* true when `path` is one of the two files of the unit on screen. */
bool split_item_in_unit(const char* path);

/* Divides the media area (client_w x media_bottom) into the media pane and the
   text pane. false when there is no unit: then `media` is the whole area. A
   pane can be empty (a separator ratio of 0.0 or 1.0). */
bool split_rects(int client_w, int media_bottom, PaneRect* media, PaneRect* text);

/* The separator: a pointer on it starts a drag; a drag moves it and writes the
   new ratio into the split-separator config key. */
bool split_separator_grab(int x, int y);
void split_separator_drag(int x, int y);

/* The pointer shape over the separator: the resize cursor of the split axis. */
HCURSOR split_separator_cursor(void);

/* The media pane's origin and the pointer position inside it: the transform
   works in pane-local coordinates. A pointer outside the pane is clamped to it. */
void split_media_pointer(int x, int y, int* local_x, int* local_y);

/* The description document of the unit, and the reason it is not there. */
void split_set_text(TextDoc doc);            /* split.c takes ownership */
void split_set_text_error(char* error);      /* split.c takes ownership */
const TextDoc* split_text_doc(void);
const char* test_split_text_error(void);

/* Release the unit and its description. */
void split_shutdown(void);

#endif
