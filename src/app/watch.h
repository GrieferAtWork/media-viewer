#ifndef APP_WATCH_H
#define APP_WATCH_H

#include "definc.h"
//
#include <windows.h>
#include <stdbool.h>

/* --------------------------------------------------------------------------
   watch.c - change monitoring of directories.

   ReadDirectoryChangesW watches a directory, so a watch is one per directory:
   its handle, its read thread and the registrations of the files in it somebody
   cares about. A registration is an opaque handle: a file name, a callback and
   its cookie. Several registrations can name the same file. A notification
   naming a registered file calls every registration of that file, on the watch
   thread; a callback must not add or remove registrations.

   The manager is the set of watches of one window, hashed by directory name.
   Adding a full path finds or creates the watch for its directory and registers
   the file name there; removing a registration finalizes the watch when its
   last one goes.

   The read is issued as overlapped I/O, so the watch thread is never stuck in
   the OS: it waits on {read complete, stop}. Stopping sets the stop event, the
   thread cancels the read it issued itself, drains it and exits; the watch is
   then joined and its handles released.

   Every member is private to watch.c.
   -------------------------------------------------------------------------- */

typedef enum WatchAction {
    WATCH_CHANGED = 0,   /* written, added or renamed into place */
    WATCH_GONE    = 1,   /* deleted or renamed away              */
} WatchAction;

/* How a caller hears about a notification: `cookie` is the one passed with the
   registration, `path` the full path of the file the notification names - valid
   only for the duration of the call. Called from the watch thread. */
typedef void (*WatchCallback)(void* cookie, WatchAction action, const char* path);

/* A registration. watch_add hands it out, watch_remove consumes it. */
typedef struct WatchHandle WatchHandle;

/* One directory watch. */
typedef struct ChangeWatch {
    char*            _dirname;      /* [1..1] [const] [owned] the directory this watch reads */
    WatchHandle*     _handles;      /* [0..1] [owned] the registrations, linked through _next */
    HANDLE           _dir;          /* [1..1] [owned] the directory handle: opened overlapped,
                                   closed after the watch thread has joined               */
    HANDLE           _io_event;     /* [1..1] [owned] manual-reset: a read has completed    */
    HANDLE           _stop;         /* [1..1] [owned] manual-reset: end the watch thread    */
    HANDLE           _thread;       /* [1..1] [owned] the thread reading this directory     */
    HANDLE           _change_event; /* [1..1] [owned] auto-reset: a registered file changed */
    SRWLOCK          _lock;         /* guards _handles: added and removed while the thread
                                   is walking it                                           */
    struct ChangeWatch* _next;      /* [0..1] the next watch in the manager's bucket        */
} ChangeWatch;

/* The watches of one window, hashed by directory name. The table is touched by
   the thread that arms and disarms - the UI thread - never by a watch thread. */
typedef struct ChangeWatchManager {
    ChangeWatch**    _buckets;      /* [1..1] [owned] the hash table, chains through _next  */
    int              _bucket_count; /* number of buckets                                     */
    int              _watch_count;  /* watches in it                                         */
} ChangeWatchManager;

/* Register `file_name` (a name inside the watched directory) with `callback`
   and `cookie`: the handle watch_remove consumes. Several registrations may
   name the same file. NULL when it cannot be allocated. */
WatchHandle* watch_add(ChangeWatch* watch, const char* file_name,
                       WatchCallback callback, void* cookie);
/* End one registration of this watch. */
void watch_remove(ChangeWatch* watch, WatchHandle* handle);
/* How many registrations this watch holds. */
int watch_registration_count(ChangeWatch* watch);

/* Prepare the manager. false when its table cannot be allocated; the reason is
   then in util_last_error(). */
bool watch_manager_init(ChangeWatchManager* manager);
/* End every watch it holds: each thread is stopped and joined, its handles
   released. The manager's storage belongs to the caller. */
void watch_manager_fini(ChangeWatchManager* manager);

/* Register the file `path`: the watch of its directory is created when there is
   none. NULL when nothing could be armed; the reason is then in
   util_last_error(). */
WatchHandle* watch_manager_add(ChangeWatchManager* manager, const char* path,
                               WatchCallback callback, void* cookie);
/* End a registration. The watch it belonged to is finalized when it has no
   registrations left. A NULL handle does nothing. */
void watch_manager_remove(ChangeWatchManager* manager, WatchHandle* handle);

/* true when the file `path` changed within `timeout_ms`. */
bool watch_manager_wait_reload(ChangeWatchManager* manager, const char* path, int timeout_ms);

#ifndef WITHOUT_TESTS
/* How many directory watches this manager holds, and how many registrations. */
int test_watch_count(const ChangeWatchManager* manager);
int test_watch_registration_count(const ChangeWatchManager* manager);

/* The watch of `dirname`, NULL when there is none. The same pointer before and
   after a navigation means the watch and its thread were kept. */
ChangeWatch* test_watch_of_directory(const ChangeWatchManager* manager, const char* dirname);
#endif // !WITHOUT_TESTS

#endif
