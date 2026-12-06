#ifndef APP_VIEWORDER_H
#define APP_VIEWORDER_H

#include "definc.h"
//

#include "mediatype.h"

/* --------------------------------------------------------------------------
   vieworder.c - the order in which media is navigated.

   The list is a heap-allocated array of paths handed in by the caller; the
   position (the "current index") is what Prev/Next move along. Navigation asks
   for the neighbour and the media module queues the decode.

   | state          | meaning                                             |
   |----------------|-------------------------------------------------|
   | vo_count() > 0 | the order is populated                          |
   | vo_has_prev()  | there is an item before the current one         |
   | vo_has_next()  | there is an item after the current one          |
   -------------------------------------------------------------------------- */

/* Replace the order with `paths[0..count-1]` and point at `initial` (the first
   entry when it is absent). Returns the index of the current item, -1 on an
   empty list or an allocation failure. */
int vo_seed(const char** paths, int count, const char* initial);

void vo_clear(void);

int         vo_count(void);
int         vo_index(void);
const char* vo_path(int i);
const char* vo_current_path(void);

int         vo_find(const char* path);      /* -1 when the path is not in the list */
int         vo_set_index(int i);            /* 1 when i is a valid position        */

int         vo_has_prev(void);
int         vo_has_next(void);
const char* vo_prev_path(void);             /* NULL when there is none            */
const char* vo_next_path(void);

/* Move by `delta` honouring the "loop view order" config. Returns the path the
   current item became, or NULL when the move is not possible - a list of one
   file has no neighbour, so wrapping onto itself is not a move. */
const char* vo_move(int delta);

void vo_shutdown(void);

#endif
