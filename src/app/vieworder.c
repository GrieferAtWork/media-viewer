#include "definc.h"

#include "vieworder.h"
#include "vieworder_explorer.h"
#include "vieworder_fallback.h"

#include <string.h>
#include <ctype.h>

#include "config.h"
#include "util.h"
#include "stubs.h"
#include "window.h"

/* --------------------------------------------------------------------------
   An order is one ViewOrder object: a heap array of entries, the index of the
   entry on screen, and the thread filling the array. The UI thread reads it,
   the enumeration thread writes it; every entry point takes the order's own
   _lock, so the two cannot overlap.
   -------------------------------------------------------------------------- */

typedef struct VoEntry {
    char* path;      /* [0..1] [owned] heap string, released with the order */
    bool  resolved;  /* the source vouched for it and its file is
                        still there */
} VoEntry;

/* ------------------------------------------------------------ init / fini */

bool vieworder_init(ViewOrder* order, Window* owner_window)
{
    app_assert(order != NULL);
    app_assert(owner_window != NULL);

    memset(order, 0, sizeof(ViewOrder));
    InitializeSRWLock(&order->_lock);
    order->_owner_window  = owner_window;
    order->_current_index = -1;
    order->_change_event  = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!order->_change_event) {
        char* why = win_error_text(GetLastError());
        util_set_error("the view-order change event could not be created (error %s)", why);
        free(why);
        return false;
    }
    return true;
}

/* Stop the walk, close the change event and end the instance. The caller owns the
   storage. */
void vieworder_fini(ViewOrder* order)
{
    app_assert(order != NULL);
    vo_shutdown(order);
    if (order->_change_event) gle_warnif(!CloseHandle(order->_change_event));
    DBG_memset(order, sizeof(ViewOrder));
}

/* ------------------------------------------------------------ name filtering */

bool vo_name_matches(Config* cfg, const char* name)   // [lock]
{
    if (!name) return false;

    config_rlock(cfg);
    const char* p = cfg->view_order_pattern;
    bool matched = name_matches_patterns(p, name);
    config_runlock(cfg);
    return matched;
}

/* ------------------------------------------------------- the list and its cursor */

static void wake(ViewOrder* order) { gle_warnif(!SetEvent(order->_change_event)); }

/* Tell the UI thread to re-read the order, so the bar's Prev/Next reflect it. */
static void nudge_ui(ViewOrder* order)
{
    HWND hwnd = window_handle(order->_owner_window);
    if (hwnd) gle_warnif(!PostMessageW(hwnd, WM_APP, (UINT_PTR)1, 0));
}

static bool file_is_there(const char* path)
{
    if (!path) return false;
    wchar_t* w = wide_from_utf8(path);
    if (!w) return false;
    bool ok = GetFileAttributesW(w) != INVALID_FILE_ATTRIBUTES;
    free(w);
    return ok;
}

static int find_locked(ViewOrder* order, const char* path)
{
    if (!path) return -1;
    for (int i = 0; i < order->_path_count; ++i)
        if (order->_path_entries[i].path &&
            strcmp(order->_path_entries[i].path, path) == 0)
            return i;
    return -1;
}

static void clear_locked(ViewOrder* order)
{
    for (int i = 0; i < order->_path_count; ++i) free(order->_path_entries[i].path);
    free(order->_path_entries);
    order->_path_entries  = NULL;
    order->_path_count    = 0;
    order->_path_capacity = 0;
    order->_current_index = -1;
    order->_closed        = false;
}

static int append_locked(ViewOrder* order, const char* path)
{
    if (order->_closed || !path) return -1;

    if (order->_path_count == order->_path_capacity) {
        int new_cap = order->_path_capacity ? order->_path_capacity * 2 : 32;
        VoEntry* grown = (VoEntry*)heap_alloc_zero((size_t)new_cap * sizeof(VoEntry));
        if (!grown) return -1;
        if (order->_path_count)
            memcpy(grown, order->_path_entries, (size_t)order->_path_count * sizeof(VoEntry));
        free(order->_path_entries);
        order->_path_entries  = grown;
        order->_path_capacity = new_cap;
    }

    order->_path_entries[order->_path_count].path = heap_strdup(path);
    if (!order->_path_entries[order->_path_count].path) return -1;

    /* The source of the order vouched for the entry when it handed it over. */
    order->_path_entries[order->_path_count].resolved = true;
    ++order->_path_count;
    wake(order);

    /* The cursor follows the launched file the moment it joins the order. */
    bool cursor_moved = false;
    if (order->_launched_path && _stricmp(path, order->_launched_path) == 0) {
        order->_current_index = order->_path_count - 1;
        cursor_moved = true;
    }

    /* Prev/Next only change when the new entry sits next to the cursor or the
       cursor itself moved; every other append leaves the neighbours alone. */
    if (cursor_moved ||
        (order->_current_index >= 0 && order->_path_count - 1 == order->_current_index + 1)) {
        nudge_ui(order);
    }

    return order->_path_count - 1;
}

int vo_append(ViewOrder* order, const char* path)   // [lock]
{
    app_assert(order != NULL);
    AcquireSRWLockExclusive(&order->_lock);
    int at = append_locked(order, path);
    ReleaseSRWLockExclusive(&order->_lock);
    return at;
}

void vo_rebuild_start(ViewOrder* order)   // [lock]
{
    app_assert(order != NULL);
    AcquireSRWLockExclusive(&order->_lock);
    clear_locked(order);
    ReleaseSRWLockExclusive(&order->_lock);
}

void vo_freeze(ViewOrder* order)   // [lock]
{
    app_assert(order != NULL);
    AcquireSRWLockExclusive(&order->_lock);
    order->_closed = true;
    wake(order);
    nudge_ui(order);            /* the ends can wrap now */
    ReleaseSRWLockExclusive(&order->_lock);
}

int vo_seed(ViewOrder* order, const char** paths, int count, const char* initial)   // [lock]
{
    app_assert(order != NULL);
    AcquireSRWLockExclusive(&order->_lock);
    clear_locked(order);

    if (count <= 0 || !paths) { ReleaseSRWLockExclusive(&order->_lock); return -1; }

    for (int i = 0; i < count; ++i) append_locked(order, paths[i]);
    if (order->_path_count == 0) { ReleaseSRWLockExclusive(&order->_lock); return -1; }

    /* A seeded list is a finished one. */
    order->_closed = true;

    order->_current_index = 0;
    if (initial) {
        int at = find_locked(order, initial);
        if (at >= 0) order->_current_index = at;
    }
    wake(order);
    ReleaseSRWLockExclusive(&order->_lock);
    return order->_current_index;
}

/* --------------------------------------------------------------- seed files */

/* <temp>\media-viewer-seed-<pid>.txt: the file this process writes when the
   session ends, so the order survives a reboot. */
char* heap_vo_seed_filename_dbg(LEAK_DBG_PARAMS)
{
    char* temp = heap_temp_path_dbg(LEAK_DBG_ARGS);
    if (!temp) return NULL;

    char* name = heap_format_dbg(LEAK_DBG_HERE_ "media-viewer-seed-%lu.txt",
                                 (unsigned long)GetCurrentProcessId());
    if (!name) { free(temp); return NULL; }

    char* path = heap_join_path_dbg(temp, name LEAK_DBG__ARGS);
    free(temp);
    free(name);
    return path;
}

bool vo_write_seed_file(ViewOrder* order, const char* path)   // [lock]
{
    app_assert(order != NULL);
    if (!path) return false;

    AcquireSRWLockExclusive(&order->_lock);
    Buf b; buf_init(&b);
    for (int i = 0; i < order->_path_count; ++i) {
        if (!order->_path_entries[i].path) continue;
        buf_append_str(&b, order->_path_entries[i].path);
        buf_append_str(&b, "\n");
    }
    char* text = buf_take(&b);
    ReleaseSRWLockExclusive(&order->_lock);

    bool ok = text && heap_write_file(path, text, strlen(text));
    free(text);
    return ok;
}

bool vo_seed_from_file(ViewOrder* order, const char* path, const char* initial,
                       bool delete_after)   // [lock]
{
    app_assert(order != NULL);
    if (!path) return false;

    size_t len = 0;
    char* text = heap_read_file(path, &len);
    if (!text) return false;

    /* The whole file has been read: it is no longer needed. */
    if (delete_after) {
        wchar_t* w = wide_from_utf8(path);
        if (w) { gle_warnif(!DeleteFileW(w)); free(w); }
    }

    AcquireSRWLockExclusive(&order->_lock);
    clear_locked(order);

    char* p = text;
    while (p) {
        char* nl = strchr(p, '\n');
        size_t n = nl ? (size_t)(nl - p) : strlen(p);
        if (n && p[n - 1] == '\r') --n;   /* CRLF is the line ending */
        if (n > 0) {
            char* line = heap_dup_n(p, n);
            if (line) { append_locked(order, line); free(line); }
        }
        p = nl ? nl + 1 : NULL;
    }

    bool seeded = order->_path_count > 0;
    if (seeded) {
        /* A seeded list is a closed one. */
        order->_closed = true;

        order->_current_index = 0;
        if (initial) {
            int at = find_locked(order, initial);
            if (at >= 0) order->_current_index = at;
        }
        wake(order);
    }
    ReleaseSRWLockExclusive(&order->_lock);

    free(text);
    return seeded;
}

/* ---------------------------------------------------------------- queries */

int vo_count(ViewOrder* order)   // [lock]
{
    app_assert(order != NULL);
    AcquireSRWLockExclusive(&order->_lock);
    int n = order->_path_count;
    ReleaseSRWLockExclusive(&order->_lock);
    return n;
}

bool vo_is_resolved(ViewOrder* order, int index)   // [lock]
{
    app_assert(order != NULL);
    AcquireSRWLockExclusive(&order->_lock);
    bool ok = index >= 0 && index < order->_path_count &&
              order->_path_entries[index].resolved;
    ReleaseSRWLockExclusive(&order->_lock);
    return ok;
}

int vo_index(ViewOrder* order)   // [lock]
{
    app_assert(order != NULL);
    AcquireSRWLockExclusive(&order->_lock);
    int i = order->_current_index;
    ReleaseSRWLockExclusive(&order->_lock);
    return i;
}

const char* vo_current_path(ViewOrder* order)   // [lock]
{
    app_assert(order != NULL);
    AcquireSRWLockExclusive(&order->_lock);
    const char* path = (order->_current_index >= 0 &&
                        order->_current_index < order->_path_count)
                       ? order->_path_entries[order->_current_index].path
                       : NULL;
    ReleaseSRWLockExclusive(&order->_lock);
    return path;
}

const char* vo_path_at(ViewOrder* order, int index)   // [lock]
{
    app_assert(order != NULL);
    AcquireSRWLockExclusive(&order->_lock);
    const char* path = (index >= 0 && index < order->_path_count)
                       ? order->_path_entries[index].path : NULL;
    ReleaseSRWLockExclusive(&order->_lock);
    return path;
}

int vo_find(ViewOrder* order, const char* path)   // [lock]
{
    app_assert(order != NULL);
    AcquireSRWLockExclusive(&order->_lock);
    int at = find_locked(order, path);
    ReleaseSRWLockExclusive(&order->_lock);
    return at;
}

bool vo_set_index(ViewOrder* order, int i)   // [lock]
{
    app_assert(order != NULL);
    AcquireSRWLockExclusive(&order->_lock);
    if (i < 0 || i >= order->_path_count) {
        ReleaseSRWLockExclusive(&order->_lock);
        return false;
    }
    order->_current_index = i;
    ReleaseSRWLockExclusive(&order->_lock);
    return true;
}

/* ---------------------------------------------------------- waits on the order */

typedef struct VoWait { ViewOrder* order; int index; } VoWait;

static bool entry_is_resolved(const VoWait* w)   /* caller holds _lock */
{ return w->index >= 0 && w->index < w->order->_path_count &&
         w->order->_path_entries[w->index].resolved; }

static bool order_is_closed(const VoWait* w)   /* caller holds _lock */
{ return w->order->_closed; }

static bool wait_until(bool (*holds)(const VoWait*), const VoWait* wait, int timeout_ms)
{
    int left = timeout_ms > 0 ? timeout_ms : 0;
    while (left > 0) {
        AcquireSRWLockExclusive(&wait->order->_lock);
        bool done = holds(wait);
        ReleaseSRWLockExclusive(&wait->order->_lock);
        if (done) return true;

        DWORD step = left < 50 ? (DWORD)left : 50;
        gle_warnif(WaitForSingleObject(wait->order->_change_event, step) == WAIT_FAILED);
        left -= (int)step;
    }
    return false;
}

/* --------------------------------------------------------------- the origin view */

/* Only the view's window is saved: element 0 of an IDList array is the folder it
   shows, and a search view is a virtual folder with no path. "Show in Explorer"
   works from the window and the file it shows. */
void vo_set_origin(ViewOrder* order, HWND view_window)   // [lock]
{
    app_assert(order != NULL);
    AcquireSRWLockExclusive(&order->_lock);
    if (view_window) order->_origin_view_window = view_window;
    ReleaseSRWLockExclusive(&order->_lock);
}

HWND vo_origin_window(ViewOrder* order)   // [lock]
{
    app_assert(order != NULL);
    AcquireSRWLockExclusive(&order->_lock);
    HWND hwnd = order->_origin_view_window;
    ReleaseSRWLockExclusive(&order->_lock);
    return hwnd;
}

/* ---------------------------------------------------------------- navigation */

static bool loop_enabled(const ViewOrder* order)
{
    Config* cfg = window_config(order->_owner_window);
    bool loop;
    config_rlock(cfg);
    loop = cfg->loop_vieworder;
    config_runlock(cfg);
    return loop;
}

static int neighbour_from(ViewOrder* order, int from, int delta)
{
    if (order->_path_count <= 1 || from < 0) return -1;

    bool loop = loop_enabled(order);
    int i = from;

    for (int step = 0; step < order->_path_count; ++step) {
        int t = i + delta;
        if (t < 0 || t >= order->_path_count) {
            if (!loop || !order->_closed) return -1;
            /* One step past either end lands on the opposite end. */
            t = ((t % order->_path_count) + order->_path_count) % order->_path_count;
        }
        if (t == order->_current_index) return -1;  /* nothing but the current file is left */
        if (order->_path_entries[t].resolved) return t;
        i = t;
    }
    return -1;
}

/* The index `delta` steps away that still exists, or -1: entries whose file is
   gone are stepped over. Past an end, wrapping happens only once the order is
   closed. */
static int neighbour_locked(ViewOrder* order, int delta)
{
    return neighbour_from(order, order->_current_index, delta);
}

bool vo_has_prev(ViewOrder* order)   // [lock]
{
    app_assert(order != NULL);
    AcquireSRWLockExclusive(&order->_lock);
    bool ok = neighbour_locked(order, -1) >= 0;
    ReleaseSRWLockExclusive(&order->_lock);
    return ok;
}

bool vo_has_next(ViewOrder* order)   // [lock]
{
    app_assert(order != NULL);
    AcquireSRWLockExclusive(&order->_lock);
    bool ok = neighbour_locked(order, +1) >= 0;
    ReleaseSRWLockExclusive(&order->_lock);
    return ok;
}

const char* vo_move(ViewOrder* order, int delta)   // [lock]
{
    app_assert(order != NULL);
    AcquireSRWLockExclusive(&order->_lock);

    int target = neighbour_locked(order, delta);
    while (target >= 0 && !file_is_there(order->_path_entries[target].path)) {
        /* The file is gone: the entry stays in the list but is no longer a
           neighbour anyone can navigate to. */
        order->_path_entries[target].resolved = false;
        target = neighbour_locked(order, delta);
    }

    if (target >= 0) order->_current_index = target;
    const char* path = (target >= 0) ? order->_path_entries[target].path : NULL;
    ReleaseSRWLockExclusive(&order->_lock);
    return path;
}

/* The entry `offset` navigable entries `dir` steps from the cursor: +1 is the
   next file, -1 the one before it, 2 the one after that. Entries whose file is
   gone are stepped over, and past an end the order wraps only once it is closed.
   NULL when there is no such entry. The pointer belongs to the order. */
const char* vo_entry_at(ViewOrder* order, int dir, int offset)   // [lock]
{
    app_assert(order != NULL);
    app_assert(offset >= 0);

    AcquireSRWLockExclusive(&order->_lock);

    int at = order->_current_index;
    for (int i = 0; i <= offset && at >= 0; ++i) at = neighbour_from(order, at, dir);

    const char* path = (at >= 0) ? order->_path_entries[at].path : NULL;
    ReleaseSRWLockExclusive(&order->_lock);
    return path;
}

/* Take `path` out of the navigable list: the entry keeps its place, but it is no
   longer a neighbour and the display shows nothing for it. false when the order
   does not hold that path. */
bool vo_mark_deleted(ViewOrder* order, const char* path)   // [lock]
{
    app_assert(order != NULL);
    AcquireSRWLockExclusive(&order->_lock);

    int index = find_locked(order, path);
    if (index >= 0) {
        order->_path_entries[index].resolved = false;
        wake(order);
    }
    ReleaseSRWLockExclusive(&order->_lock);

    if (index >= 0) nudge_ui(order);
    return index >= 0;
}

/* The entry of `old_path` takes `new_path`'s name in place: its position and the
   cursor are untouched, and the launched file follows when it was the renamed one. */
bool vo_rename(ViewOrder* order, const char* old_path, const char* new_path)   // [lock]
{
    app_assert(order != NULL);
    if (!old_path || !new_path || !new_path[0]) return false;

    AcquireSRWLockExclusive(&order->_lock);

    int index = find_locked(order, old_path);
    if (index >= 0) {
        char* renamed = heap_strdup(new_path);
        if (renamed) {
            free(order->_path_entries[index].path);
            order->_path_entries[index].path     = renamed;
            order->_path_entries[index].resolved = true;
            wake(order);
        }
    }
    if (order->_launched_path && _stricmp(order->_launched_path, old_path) == 0) {
        char* renamed = heap_strdup(new_path);
        if (renamed) {
            free(order->_launched_path);
            order->_launched_path = renamed;
        }
    }
    ReleaseSRWLockExclusive(&order->_lock);

    if (index >= 0) nudge_ui(order);
    return index >= 0;
}

/* ----------------------------------------------------------- the enumeration */

/* The work the enumeration thread does for one order. */
typedef struct VoWalkJob {
    ViewOrder* order;              /* [1..1] the order this walk fills */
    char*      launched_path;      /* [0..1] [owned] absolute, as the entries are spelled */
    HWND       foreground_window;  /* [0..1] GetForegroundWindow() at startup */
    char**     source_paths;       /* [1..1] [owned] [0..source_count] [owned]
                                    a shell listing's stand-in, NULL for a
                                    real view */
    int        source_count;       /* entries in source_paths */
} VoWalkJob;

static void free_job(VoWalkJob* job)
{
    for (int i = 0; i < job->source_count; ++i) free(job->source_paths[i]);
    free(job->source_paths);
    free(job->launched_path);
    free(job);
}

/* The sink the Explorer walk calls for each entry it keeps. */
static void vo_sink_append(const char* path, void* ctx)
{
    vo_append((ViewOrder*)ctx, path);
}

/* The sink that remembers the Explorer view the launched file came from. */
static void vo_sink_origin(HWND view_window, void* ctx)
{
    vo_set_origin((ViewOrder*)ctx, view_window);
}

/* The walk ends as soon as the viewer window it belongs to is gone. */
static bool vo_walk_stopped(void* ctx)
{
    ViewOrder* order = (ViewOrder*)ctx;
    return window_handle(order->_owner_window) == NULL;
}

/* Whether an Explorer view may be read at all (view-order-explorer). */
static bool explorer_order_enabled(Config* cfg)
{
    bool on;
    config_rlock(cfg);
    on = cfg->view_order_explorer;
    config_runlock(cfg);
    return on;
}

static DWORD WINAPI view_order_thread(void* arg)
{
    TRACE_THREAD_CRASHES_BEGIN();
    VoWalkJob* job = (VoWalkJob*)arg;
    ViewOrder* order = job->order;
    Config* cfg = window_config(order->_owner_window);
    const char* launched = job->launched_path;

    /* The list is emptied so the entries arrive one by one: navigation sees a
       growing order instead of a finished one. */
    vo_rebuild_start(order);

    bool has_order = false;
    if (explorer_order_enabled(cfg)) {
        if (job->source_count > 0) {
            /* A list stands in for the shell's view: the same filter applies. */
            for (int i = 0; i < job->source_count; ++i) {
                if (!window_handle(order->_owner_window)) break;   /* the app is closing */
                const char* path = job->source_paths[i];
                if (!path) continue;
                if (_stricmp(path, launched) == 0 || vo_name_matches(cfg, path_basename(path)))
                    vo_append(order, path);
            }
            has_order = true;
        } else if (!stubs_active() && window_handle(order->_owner_window) &&
                   CoInitializeEx(NULL, COINIT_APARTMENTTHREADED) == S_OK) {
            has_order = vo_explorer_order(cfg,
                                         launched, job->foreground_window,
                                         vo_sink_append, order, vo_walk_stopped, order,
                                         vo_sink_origin, order);
            CoUninitialize();
        }
    }

    if (!has_order)
        has_order = vo_fallback_order(cfg, launched,
                                      vo_sink_append, order, vo_walk_stopped, order);

    /* The file the viewer was opened with belongs to the order whatever its
       name: it is the one the view is showing. */
    if (window_handle(order->_owner_window) && vo_count(order) == 0)
        vo_append(order, launched);

    int at = vo_find(order, launched);
    if (window_handle(order->_owner_window) && at >= 0) vo_set_index(order, at);
    vo_freeze(order);

    free_job(job);
    util_thread_shutdown();   /* this thread's last-error slot */
    TRACE_THREAD_CRASHES_END("vo-loader thread");
    return 0;
}

bool vo_start(ViewOrder* order, const char* initial_path, HWND foreground_window,
              const char** source_paths, int source_count)   // [lock]
{
    app_assert(order != NULL);
    if (!initial_path) return false;

    VoWalkJob* job = (VoWalkJob*)heap_alloc_zero(sizeof(VoWalkJob));
    if (!job) return false;

    job->order             = order;
    job->launched_path     = heap_absolute_path(initial_path);
    if (!job->launched_path) job->launched_path = heap_strdup(initial_path);
    job->foreground_window = foreground_window;

    if (source_count > 0 && source_paths) {
        job->source_paths = (char**)heap_alloc_zero((size_t)source_count * sizeof(char*));
        if (!job->source_paths) { free_job(job); return false; }
        job->source_count = source_count;
        for (int i = 0; i < source_count; ++i)
            job->source_paths[i] = heap_strdup(source_paths[i] ? source_paths[i] : "");
    }

    AcquireSRWLockExclusive(&order->_lock);
    if (order->_walk_thread) {
        ReleaseSRWLockExclusive(&order->_lock);
        free_job(job);
        return false;
    }

    /* The entries the walk appends are paths the shell resolved, so the launched
       file is remembered in the same absolute form: a path spelled differently
       would never be recognised as the current entry. */
    free(order->_launched_path);
    order->_launched_path = heap_strdup(job->launched_path);

    /* The thread is made while the lock is held: it waits here until this
       function releases it, so the order is ready before the thread touches it. */
    HANDLE thread = CreateThread(NULL, 0, view_order_thread, job, 0, NULL);
    if (!thread) {
        ReleaseSRWLockExclusive(&order->_lock);
        free_job(job);
        char* why = win_error_text(GetLastError());
        util_set_error("the view-order thread could not be started (error %s)", why);
        free(why);
        return false;
    }
    order->_walk_thread = thread;
    ReleaseSRWLockExclusive(&order->_lock);
    return true;
}

void vo_shutdown(ViewOrder* order)   // [lock]
{
    app_assert(order != NULL);

    AcquireSRWLockExclusive(&order->_lock);
    HANDLE thread = order->_walk_thread;
    order->_walk_thread = NULL;
    ReleaseSRWLockExclusive(&order->_lock);

    if (thread) {
        gle_warnif(WaitForSingleObject(thread, 2000) == WAIT_FAILED);
        gle_warnif(!CloseHandle(thread));
    }

    AcquireSRWLockExclusive(&order->_lock);
    clear_locked(order);
    order->_origin_view_window = NULL;
    free(order->_launched_path);
    order->_launched_path = NULL;
    ReleaseSRWLockExclusive(&order->_lock);
}

#ifndef WITHOUT_TESTS
bool test_vo_is_complete(ViewOrder* order)   // [lock]
{
    app_assert(order != NULL);
    AcquireSRWLockExclusive(&order->_lock);
    bool closed = order->_closed;
    ReleaseSRWLockExclusive(&order->_lock);
    return closed;
}

bool test_vo_wait_resolved(ViewOrder* order, int index, int timeout_ms)   // [lock]
{
    app_assert(order != NULL);
    VoWait wait = { order, index };
    return wait_until(entry_is_resolved, &wait, timeout_ms);
}

/* The walk finished: the order is closed, and - if one was started - the thread
   that ran it is back, waited for with the same timeout. */
bool test_vo_wait_complete(ViewOrder* order, int timeout_ms)   // [lock]
{
    app_assert(order != NULL);

    VoWait wait = { order, 0 };
    if (!wait_until(order_is_closed, &wait, timeout_ms)) return false;

    AcquireSRWLockExclusive(&order->_lock);
    HANDLE thread = order->_walk_thread;
    ReleaseSRWLockExclusive(&order->_lock);
    if (thread)
        gle_warnif(WaitForSingleObject(thread, timeout_ms < 0 ? INFINITE : (DWORD)timeout_ms) == WAIT_FAILED);

    return test_vo_thread_exited(order);
}

bool test_vo_thread_exited(ViewOrder* order)   // [lock]
{
    app_assert(order != NULL);
    AcquireSRWLockExclusive(&order->_lock);
    HANDLE thread = order->_walk_thread;
    ReleaseSRWLockExclusive(&order->_lock);
    if (!thread) return true;
    return WaitForSingleObject(thread, 0) == WAIT_OBJECT_0;
}

void test_vo_clear(ViewOrder* order)   // [lock]
{
    app_assert(order != NULL);
    AcquireSRWLockExclusive(&order->_lock);
    clear_locked(order);
    ReleaseSRWLockExclusive(&order->_lock);
}
#endif // !WITHOUT_TESTS
