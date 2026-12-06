#ifndef APP_VIEWORDER_H
#define APP_VIEWORDER_H

#include "definc.h"
//

#include <stdbool.h>

/* --------------------------------------------------------------------------
   vieworder.c - the order in which media is navigated.

   The list is a heap-allocated array of paths handed in by the caller; the
   position (the "current index") is what Prev/Next move along. Navigation asks
   for the neighbour and the media module queues the decode.

   | state          | meaning                                             |
   |----------------|-------------------------------------------------|
   | vo_index() >= 0| the order is populated                          |
   | vo_has_prev()  | there is an item before the current one         |
   | vo_has_next()  | there is an item after the current one          |
   -------------------------------------------------------------------------- */

/* Replace the order with `paths[0..count-1]` and point at `initial` (the first
   entry when it is absent). Returns the index of the current item, -1 on an
   empty list or an allocation failure. */
int vo_seed(const char** paths, int count, const char* initial);

/* true when a file name passes the view-order filter: the ';' separated
   wildcard list of the view-order-pattern config ('*' any run of characters,
   '?' exactly one, case-insensitive). Used only while building the order; a
   file that is opened is never filtered. */
bool vo_name_matches(const char* name);

void vo_clear(void);

int         vo_index(void);
const char* vo_current_path(void);

int         vo_find(const char* path);      /* -1 when the path is not in the list */
bool        vo_set_index(int i);            /* true when i is a valid position     */

bool        vo_has_prev(void);
bool        vo_has_next(void);

/* Move by `delta` honouring the "loop view order" config. Returns the path the
   current item became, or NULL when the move is not possible - a list of one
   file has no neighbour, so wrapping onto itself is not a move. */
const char* vo_move(int delta);

void vo_shutdown(void);

#endif
