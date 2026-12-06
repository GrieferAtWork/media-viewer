#ifndef APP_VIEWORDER_H
#define APP_VIEWORDER_H

#include "definc.h"
//

#include <stdbool.h>
#include <windows.h>

/* --------------------------------------------------------------------------
   vieworder.c - the order in which media is navigated.

   The list is a heap-allocated array of paths; the position (the "current
   index") is what Prev/Next move along. Navigation asks for the neighbour and
   the media module queues the decode.

   The order is built lazily: the enumeration thread appends entries as it
   discovers them and closes the list when it is done. A closed list never
   changes again, and only a closed list has ends that wrap.

   | state          | meaning                                             |
   |----------------|-------------------------------------------------|
   | test_vo_index() >= 0| the order is populated                          |
   | vo_has_prev()  | a live entry sits before the current one        |
   | vo_has_next()  | a live entry sits after the current one         |
   | test_vo_is_complete | the enumeration finished; nothing is appended   |
   -------------------------------------------------------------------------- */

/* Replace the order with `paths[0..count-1]` and point at `initial` (the first
   entry when it is absent); a seeded list is a complete one. Returns the index
   of the current item, -1 on an empty list or an allocation failure. */
int vo_seed(const char** paths, int count, const char* initial);

/* --------------------------------------------------------------------------
   Seed files: the order as plain text, one path per line, so a process can
   hand its exact view-order to the next one (see the WM_QUERYENDSESSION
   handler in window.c and --vo-seed on the command line).

   A seed file's lines are taken verbatim: they are not filtered, resolved or
   rewritten. A line's terminator ('\n', with an optional preceding '\r') is
   the only thing removed; an empty line carries no path and is skipped.
   -------------------------------------------------------------------------- */

/* Read a seed file and make its lines the order (closed, as with vo_seed).
   `initial` is where the cursor lands; it need not be one of the lines.
   `delete_after` removes the file once it has been read in full. false when
   the file cannot be read or holds no path. */
bool vo_seed_from_file(const char* path, const char* initial, bool delete_after);

/* Write one line per entry currently in the order. An enumeration that is
   still running is not waited for - whatever the list holds at that moment is
   written, and it keeps growing afterwards. false when the file could not be
   written. */
bool vo_write_seed_file(const char* path);

/* The seed file this process uses when the session ends:
   <temp>\image-viewer-seed-<pid>.txt. Heap-allocated; the caller frees it. */
char* heap_vo_seed_filename_dbg(LEAK_DBG_PARAMS);
#define heap_vo_seed_filename() heap_vo_seed_filename_dbg(LEAK_DBG_HERE)

/* true when a file name passes the view-order filter: the ';' separated
   wildcard list of the view-order-pattern config ('*' any run of characters,
   '?' exactly one, case-insensitive). Used only while building the order; a
   file that is opened is never filtered. */
bool vo_name_matches(const char* name);

/* Append one path to the end of the order. Returns its index, or -1 when the
   order is complete or the allocation failed. */
int vo_append(const char* path);

int  vo_count(void);
bool test_vo_is_resolved(int index);        /* the entry exists and its file was seen */
bool test_vo_wait_resolved(int index, int timeout_ms);
bool test_vo_is_complete(void);
bool test_vo_wait_complete(int timeout_ms);
void vo_freeze(void);                  /* close the order: no more appends       */

/* Empty the list so an enumeration can fill it in. */
void vo_rebuild_start(void);

/* The Explorer view that launched the viewer. Element 0 of a view's IDList
   array is the folder it is showing, but a search-results view is a virtual
   folder with no path - so only the view's window is remembered. */
void vo_set_origin(HWND view_window);
HWND vo_origin_window(void);

/* Enumerate the view order of the Explorer window that launched this process,
   on a dedicated STA thread. `foreground_window` is GetForegroundWindow() as
   captured at startup: the search ladder starts with that window's selection.
   The launched path is remembered in its absolute form. false when the thread
   could not start. */
bool vo_start(const char* initial_path, HWND foreground_window);
bool test_vo_thread_exited(void);

/* Self-test only: the enumeration walks this list instead of a live Explorer. */
void vo_set_test_source(const char** paths, int count);

void test_vo_clear(void);

int         test_vo_index(void);
const char* vo_current_path(void);
const char* vo_path_at(int index);        /* NULL for an index outside the list */

int         vo_find(const char* path);      /* -1 when the path is not in the list */
bool        vo_set_index(int i);            /* true when i is a valid position     */

bool        vo_has_prev(void);
bool        vo_has_next(void);

/* Move by `delta` honouring the "loop view order" config: with looping on the
   ends wrap onto the opposite end, but only once the order is complete. Returns
   the path the current item became, or NULL when the move is not possible - a
   list of one file has no neighbour, so wrapping onto itself is not a move. An
   entry whose file is gone is stepped over. */
const char* vo_move(int delta);

void vo_shutdown(void);

#endif
