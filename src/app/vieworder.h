#ifndef APP_VIEWORDER_H
#define APP_VIEWORDER_H

#include "definc.h"
//

#include <stdbool.h>
#include <windows.h>

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
   vieworder.c - the order in which media is navigated.

   An order is an object the caller keeps storage for: vieworder_init prepares
   it, vieworder_fini empties it, and every call below works on the instance
   handed to it, so any number of orders can live in one process. media.c owns
   the order of the media on screen and hands it out with media_view_order().

   The order is a heap list of paths and one current position. The list is
   filled entry by entry and closed when the walk is done; a closed order never
   changes again, and only a closed order has ends that wrap.

   | what holds            | meaning                                      |
   |-----------------------|----------------------------------------------|
   | vo_index(o) >= 0      | the order is populated                       |
   | vo_has_prev(o)        | a live entry sits before the current one     |
   | vo_has_next(o)        | a live entry sits after the current one      |
   | test_vo_is_complete(o)| the walk finished; nothing is appended later |

   The members are private to vieworder.c. The functions marked [lock] take the
   order's own _lock, so the UI thread and the walk thread cannot overlap inside
   an order. Every entry point asserts the order it is handed.
   -------------------------------------------------------------------------- */

/* An entry of the list: its shape belongs to vieworder.c. */
struct VoEntry;

typedef struct ViewOrder {
    SRWLOCK          _lock;               /* guards every field below          */
    struct VoEntry*  _path_entries;       /* [0.._path_count] [owned] the list */
    int              _path_count;         /* [0.._path_capacity] entries the order holds */
    int              _path_capacity;      /* [0..] slots allocated for the list */
    int              _current_index;      /* the item on screen: -1 for none, else
                                             [0.._path_count-1]                */
    bool             _closed;             /* the walk is over: nothing is appended later */
    HANDLE           _change_event;       /* [1..1] [owned] auto-reset: set at every
                                             change to the order               */
    HANDLE           _walk_thread;        /* [0..1] [owned] the enumeration thread */
    Window*          _owner_window;       /* [1..1] [const] the window this order is walked by */
    HWND             _origin_view_window; /* [0..1] the Explorer view the viewer came from */
    char*            _launched_path;      /* [0..1] [owned] the file the viewer was opened with */

    /* Every field between _lock and the end of the struct is [lock(_lock)]: it
       is read or written only while that lock is held. */
} ViewOrder;

/* Prepare the order the caller supplies. false when its change event cannot be
   created. */
/* Prepare an order whose changes nudge `owner_window`. */
bool vieworder_init(ViewOrder* order, Window* owner_window);

/* Stop the walk, close the change event and end the instance; the storage belongs
   to the caller. */
void vieworder_fini(ViewOrder* order);

/* Replace the order with `paths[0..count-1]` and point at `initial` (the first
   entry when it is absent). A seeded list is a closed one. Returns the index of
   the current item, -1 for an empty list or an allocation failure. */
int vo_seed(ViewOrder* order, const char** paths, int count, const char* initial);  // [lock]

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
bool vo_seed_from_file(ViewOrder* order, const char* path, const char* initial,  // [lock]
                       bool delete_after);

/* Write one line per entry this order holds. A walk that is still running is
   not waited for - whatever the list holds at that moment is written, and it
   keeps growing afterwards. false when the file could not be written. */
bool vo_write_seed_file(ViewOrder* order, const char* path);   // [lock]

/* The seed file this process uses when the session ends:
   <temp>\media-viewer-seed-<pid>.txt. Heap-allocated; the caller frees it. */
char* heap_vo_seed_filename_dbg(LEAK_DBG_PARAMS);
#define heap_vo_seed_filename() heap_vo_seed_filename_dbg(LEAK_DBG_HERE)

/* true when a file name passes the view-order filter: the ';' separated
   wildcard list of the view-order-pattern config ('*' any run of characters,
   '?' exactly one, case-insensitive). Used only while building an order; a
   file that is opened is never filtered. */
bool vo_name_matches(const char* name);

/* Append one path to the end of the order. Returns its index, or -1 when the
   order is closed or the allocation failed. */
int vo_append(ViewOrder* order, const char* path);             // [lock]

int         vo_count(ViewOrder* order);                        // [lock]
bool        vo_is_resolved(ViewOrder* order, int index);  // [lock]  entry live, file seen
void        vo_freeze(ViewOrder* order);                       // [lock] close the order

/* Empty the list so a walk can fill it in. */
void vo_rebuild_start(ViewOrder* order);                       // [lock]

/* The Explorer view that launched the viewer. Element 0 of a view's IDList
   array is the folder it is showing, but a search-results view is a virtual
   folder with no path - so only the view's window is remembered. */
void vo_set_origin(ViewOrder* order, HWND view_window);        // [lock]
HWND vo_origin_window(ViewOrder* order);                       // [lock]

/* Fill this order on a dedicated STA thread. `foreground_window` is
   GetForegroundWindow() as captured at startup: the search ladder starts with
   that window's selection. `source_paths`/`source_count` stand in for the
   Explorer view (NULL/0 for a real one); the self-test walks a list instead of
   a live shell. The launched file is remembered in absolute form. false when
   the thread cannot start or this order is already walking. */
bool vo_start(ViewOrder* order, const char* initial_path, HWND foreground_window,  // [lock]
              const char** source_paths, int source_count);

/* Release the list, the cursor and the walk: the order is empty again. */
void vo_shutdown(ViewOrder* order);                            // [lock]

int         vo_index(ViewOrder* order);                   // [lock]
const char* vo_current_path(ViewOrder* order);                 // [lock]
const char* vo_path_at(ViewOrder* order, int index);           // [lock] NULL outside the list
int         vo_find(ViewOrder* order, const char* path);       // [lock] -1 when absent
bool        vo_set_index(ViewOrder* order, int i);             // [lock] true if valid

bool        vo_has_prev(ViewOrder* order);                     // [lock]
bool        vo_has_next(ViewOrder* order);                     // [lock]

/* Move by `delta` honouring the "loop view order" config: with looping on the
   ends wrap onto the opposite end, but only once the order is closed. Returns
   the path the current item became, or NULL when the move is not possible - a
   list of one file has no neighbour, so wrapping onto itself is not a move. An
   entry whose file is gone is stepped over. */
const char* vo_move(ViewOrder* order, int delta);              // [lock]

/* Take `path` out of the navigable list: its entry stays in the order but is
   skipped by every navigation and never shown. false when the order has no
   entry for that path. */
bool vo_mark_deleted(ViewOrder* order, const char* path);     // [lock]


#ifndef WITHOUT_TESTS
bool test_vo_wait_resolved(ViewOrder* order, int index, int timeout_ms); // [lock]
bool test_vo_is_complete(ViewOrder* order);                              // [lock]
bool test_vo_wait_complete(ViewOrder* order, int timeout_ms);            // [lock]
bool test_vo_thread_exited(ViewOrder* order);                            // [lock]
void test_vo_clear(ViewOrder* order);                                    // [lock]
#endif // !WITHOUT_TESTS
#endif
