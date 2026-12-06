#include "definc.h"
//

#include "vieworder.h"
#include "vieworder_explorer.h"

#include <string.h>
#include <ctype.h>

#include "config.h"
#include "util.h"
#include "stubs.h"
#include "window.h"

/* --------------------------------------------------------------------------
   One list of paths and one current position. Entries are heap strings owned
   by this module; the array grows as the enumeration appends entries and is
   closed once the enumeration is done.

   The UI thread reads the list, the view-order thread writes it. Every public
   entry point takes g_lock.
   -------------------------------------------------------------------------- */

typedef struct VoEntry {
    char* path;      /* heap string owned by the list               */
    bool  resolved;  /* the entry was handed over by the enumeration and
                        its file has not since disappeared          */
} VoEntry;

static SRWLOCK  g_lock = SRWLOCK_INIT;
static VoEntry* g_entries;
static int      g_count;
static int      g_cap;
static int      g_index;
static bool     g_complete;    /* the enumeration is over: nothing is appended
                                  after this                                  */
static HANDLE   g_state_event; /* set whenever the list changes             */
static HWND     g_origin_window;
static HANDLE   g_thread;
static char*    g_initial_path;  /* the file the viewer was launched with */

static char**   g_source;        /* injected enumeration source (self-test) */
static int      g_source_count;

/* ------------------------------------------------------------ name filtering */

/* One wildcard of the pattern: '*' stands for any run of characters, '?' for
   exactly one. Comparison is case-insensitive; the recursion is bounded by the
   length of the pattern. */
static bool wildcard_match(const char* pat, const char* pat_end, const char* text)
{
    while (pat < pat_end) {
        char p = *pat++;
        if (p == '*') {
            /* '*' consumes the rest of the name: the remainder of the pattern
               has to match somewhere in what is left. */
            while (*text) {
                if (wildcard_match(pat, pat_end, text)) return true;
                ++text;
            }
            return pat >= pat_end;
        }
        if (!*text) return false;
        if (p == '?') { ++text; continue; }
        if (tolower((unsigned char)p) != tolower((unsigned char)*text)) return false;
        ++text;
    }
    return *text == '\0';
}

bool vo_name_matches(const char* name)
{
    if (!name) return false;

    config_lock();
    const char* p = config()->view_order_pattern;
    bool matched = false;

    while (p && !matched) {
        const char* end = strchr(p, ';');
        const char* seg_end = end ? end : p + strlen(p);
        while (p < seg_end && (*p == ' ' || *p == '\t')) ++p;
        while (seg_end > p && (seg_end[-1] == ' ' || seg_end[-1] == '\t')) --seg_end;
        matched = wildcard_match(p, seg_end, name);
        p = end ? end + 1 : NULL;
    }

    config_unlock();
    return matched;
}

/* ------------------------------------------------------- the list and its cursor */

/* The list changed: wake the blocked waits. */
static void wake(void) { if (g_state_event) SetEvent(g_state_event); }

/* Tell the UI thread to re-read the order, so the bar's Prev/Next reflect it. */
static void nudge_ui(void)
{
    HWND hwnd = window_handle();
    if (hwnd) PostMessageW(hwnd, WM_APP, (UINT_PTR)1, 0);
}

static HANDLE state_event(void)
{
    if (!g_state_event) g_state_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    return g_state_event;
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

static int find_locked(const char* path)
{
    if (!path) return -1;
    for (int i = 0; i < g_count; ++i)
        if (g_entries[i].path && strcmp(g_entries[i].path, path) == 0) return i;
    return -1;
}

static void clear_locked(void)
{
    for (int i = 0; i < g_count; ++i) free(g_entries[i].path);
    free(g_entries);
    g_entries = NULL;
    g_count = 0;
    g_cap   = 0;
    g_index = -1;
    g_complete = false;
}

static int append_locked(const char* path)
{
    if (g_complete || !path) return -1;

    if (g_count == g_cap) {
        int new_cap = g_cap ? g_cap * 2 : 32;
        VoEntry* grown = (VoEntry*)heap_alloc_zero((size_t)new_cap * sizeof(VoEntry));
        if (!grown) return -1;
        if (g_count) memcpy(grown, g_entries, (size_t)g_count * sizeof(VoEntry));
        free(g_entries);
        g_entries = grown;
        g_cap = new_cap;
    }

    g_entries[g_count].path = heap_strdup(path);
    if (!g_entries[g_count].path) return -1;
    /* The source of the order vouched for the entry when it handed it over. */
    g_entries[g_count].resolved = true;
    ++g_count;
    wake();

    /* The cursor follows the launched file the moment it joins the order. */
    bool cursor_moved = false;
    if (g_initial_path && _stricmp(path, g_initial_path) == 0) {
        g_index = g_count - 1;
        cursor_moved = true;
    }

    /* Prev/Next only change when the new entry sits next to the cursor or the
       cursor itself moved; every other append leaves the neighbours alone. */
    if (cursor_moved || (g_index >= 0 && g_count - 1 == g_index + 1)) nudge_ui();

    return g_count - 1;
}

int vo_append(const char* path)
{
    AcquireSRWLockExclusive(&g_lock);
    int at = append_locked(path);
    ReleaseSRWLockExclusive(&g_lock);
    return at;
}

void vo_rebuild_start(void)
{
    AcquireSRWLockExclusive(&g_lock);
    clear_locked();
    ReleaseSRWLockExclusive(&g_lock);
}

int vo_seed(const char** paths, int count, const char* initial)
{
    AcquireSRWLockExclusive(&g_lock);
    clear_locked();

    if (count <= 0 || !paths) { ReleaseSRWLockExclusive(&g_lock); return -1; }

    for (int i = 0; i < count; ++i) append_locked(paths[i]);
    if (g_count == 0) { ReleaseSRWLockExclusive(&g_lock); return -1; }

    /* A seeded list is a finished one. */
    g_complete = true;

    g_index = 0;
    if (initial) {
        int at = find_locked(initial);
        if (at >= 0) g_index = at;
    }
    wake();
    ReleaseSRWLockExclusive(&g_lock);
    return g_index;
}

/* --------------------------------------------------------------- seed files */

/* <temp>\image-viewer-seed-<pid>.txt: the file this process writes when the
   session ends, so the order survives a reboot. */
char* heap_vo_seed_filename_dbg(LEAK_DBG_PARAMS)
{
    char* temp = heap_temp_path_dbg(LEAK_DBG_ARGS);
    if (!temp) return NULL;

    char* name = heap_format_dbg(LEAK_DBG_HERE_ "image-viewer-seed-%lu.txt",
                                 (unsigned long)GetCurrentProcessId());
    if (!name) { free(temp); return NULL; }

    char* path = heap_join_path_dbg(temp, name LEAK_DBG__ARGS);
    free(temp);
    free(name);
    return path;
}

bool vo_write_seed_file(const char* path)
{
    if (!path) return false;

    AcquireSRWLockExclusive(&g_lock);
    Buf b; buf_init(&b);
    for (int i = 0; i < g_count; ++i) {
        if (!g_entries[i].path) continue;
        buf_append_str(&b, g_entries[i].path);
        buf_append_str(&b, "\n");
    }
    char* text = buf_take(&b);
    ReleaseSRWLockExclusive(&g_lock);

    bool ok = text && heap_write_file(path, text, strlen(text));
    free(text);
    return ok;
}

bool vo_seed_from_file(const char* path, const char* initial, bool delete_after)
{
    if (!path) return false;

    size_t len = 0;
    char* text = heap_read_file(path, &len);
    if (!text) return false;

    /* The whole file has been read: it is no longer needed. */
    if (delete_after) {
        wchar_t* w = wide_from_utf8(path);
        if (w) { DeleteFileW(w); free(w); }
    }

    AcquireSRWLockExclusive(&g_lock);
    clear_locked();

    char* p = text;
    while (p) {
        char* nl = strchr(p, '\n');
        size_t n = nl ? (size_t)(nl - p) : strlen(p);
        if (n && p[n - 1] == '\r') --n;   /* CRLF is the line terminator */
        if (n > 0) {
            char* line = heap_dup_n(p, n);
            if (line) { append_locked(line); free(line); }
        }
        p = nl ? nl + 1 : NULL;
    }

    bool ok = g_count > 0;
    if (ok) {
        g_complete = true;
        g_index = find_locked(initial);
        if (g_index < 0) g_index = 0;
        wake();
    }
    ReleaseSRWLockExclusive(&g_lock);
    free(text);

    return ok;
}

void test_vo_clear(void)
{
    AcquireSRWLockExclusive(&g_lock);
    clear_locked();
    ReleaseSRWLockExclusive(&g_lock);
}

void vo_freeze(void)
{
    AcquireSRWLockExclusive(&g_lock);
    g_complete = true;
    wake();
    nudge_ui();            /* the ends can wrap now */
    ReleaseSRWLockExclusive(&g_lock);
}

int  vo_count(void)
{
    AcquireSRWLockExclusive(&g_lock);
    int n = g_count;
    ReleaseSRWLockExclusive(&g_lock);
    return n;
}

int  test_vo_index(void)
{
    AcquireSRWLockExclusive(&g_lock);
    int i = g_index;
    ReleaseSRWLockExclusive(&g_lock);
    return i;
}

bool test_vo_is_complete(void)
{
    AcquireSRWLockExclusive(&g_lock);
    bool v = g_complete;
    ReleaseSRWLockExclusive(&g_lock);
    return v;
}

const char* vo_current_path(void)
{
    AcquireSRWLockExclusive(&g_lock);
    const char* path = (g_index >= 0 && g_index < g_count) ? g_entries[g_index].path : NULL;
    ReleaseSRWLockExclusive(&g_lock);
    return path;
}

int vo_find(const char* path)
{
    AcquireSRWLockExclusive(&g_lock);
    int at = find_locked(path);
    ReleaseSRWLockExclusive(&g_lock);
    return at;
}

bool vo_set_index(int i)
{
    AcquireSRWLockExclusive(&g_lock);
    bool ok = (i >= 0 && i < g_count);
    if (ok) g_index = i;
    ReleaseSRWLockExclusive(&g_lock);
    return ok;
}

bool test_vo_is_resolved(int index)
{
    AcquireSRWLockExclusive(&g_lock);
    bool ok = (index >= 0 && index < g_count) && g_entries[index].resolved;
    ReleaseSRWLockExclusive(&g_lock);
    return ok;
}

/* ---------------------------------------------------------- waits on the order */

static bool test_pred_resolved(const void* cookie)
{
    int index = (int)(intptr_t)cookie;
    AcquireSRWLockExclusive(&g_lock);
    bool ok = (index >= 0 && index < g_count) && g_entries[index].resolved;
    ReleaseSRWLockExclusive(&g_lock);
    return ok;
}

static bool test_pred_complete(const void* cookie)
{
    (void)cookie;
    AcquireSRWLockExclusive(&g_lock);
    bool ok = g_complete;
    ReleaseSRWLockExclusive(&g_lock);
    return ok;
}

/* Blocks on the order's event until the predicate holds. No polling: the
   enumeration sets the event at every change it makes. */
static bool wait_on(bool (*pred)(const void*), const void* cookie, int timeout_ms)
{
    if (pred(cookie)) return true;
    HANDLE event = state_event();
    if (!event) return false;
    if (timeout_ms == 0) return false;
    if (timeout_ms < 0) {
        WaitForSingleObject(event, INFINITE);
        return pred(cookie);
    }

    unsigned long long deadline = GetTickCount64() + (unsigned long long)timeout_ms;
    for (;;) {
        unsigned long long now = GetTickCount64();
        if (now >= deadline) return false;
        unsigned long long rem = deadline - now;
        DWORD wait = (rem > 0x7fffffffULL) ? 0x7fffffffUL : (DWORD)rem;
        if (WaitForSingleObject(event, wait) == WAIT_TIMEOUT) return false;
        if (pred(cookie)) return true;
    }
}

bool test_vo_wait_resolved(int index, int timeout_ms)
{
    return wait_on(test_pred_resolved, (const void*)(intptr_t)index, timeout_ms);
}

bool test_vo_wait_complete(int timeout_ms)
{
    if (!wait_on(test_pred_complete, NULL, timeout_ms)) return false;

    /* The order is closed; the thread returns immediately after closing it, so
       "complete" includes the thread being back - waited with the same timeout. */
    AcquireSRWLockExclusive(&g_lock);
    HANDLE thread = g_thread;
    ReleaseSRWLockExclusive(&g_lock);
    if (thread)
        WaitForSingleObject(thread, timeout_ms < 0 ? INFINITE : (DWORD)timeout_ms);
    return test_vo_thread_exited();
}

/* --------------------------------------------------------------- the origin view */

/* Only the view's window is saved: element 0 of an IDList array is the folder
   the view is showing, and a search-results view is a virtual folder with no
   path. "Show in Explorer" therefore works from the window, and from the file
   it is showing. */
void vo_set_origin(HWND view_window)
{
    AcquireSRWLockExclusive(&g_lock);
    if (view_window) g_origin_window = view_window;
    ReleaseSRWLockExclusive(&g_lock);
}

HWND vo_origin_window(void)
{
    AcquireSRWLockExclusive(&g_lock);
    HWND hwnd = g_origin_window;
    ReleaseSRWLockExclusive(&g_lock);
    return hwnd;
}

/* ---------------------------------------------------------------- navigation */

static bool loop_enabled(void)
{
    bool loop;
    config_lock();
    loop = config()->loop_vieworder;
    config_unlock();
    return loop;
}

/* The index of the entry `delta` steps away that is still there, or -1 when
   there is none: entries whose file has gone are stepped over. Stepping past
   an end wraps onto the opposite end only once the order is complete - until
   then the far end does not exist yet. */
static int neighbour_locked(int delta)
{
    if (g_count <= 1 || g_index < 0) return -1;

    bool loop = loop_enabled();
    int i = g_index;

    for (int step = 0; step < g_count; ++step) {
        int t = i + delta;
        if (t < 0 || t >= g_count) {
            if (!loop || !g_complete) return -1;
            /* One step past either end lands on the opposite end. */
            t = ((t % g_count) + g_count) % g_count;
        }
        if (t == g_index) return -1;    /* nothing but the current file is left */
        if (g_entries[t].resolved) return t;
        i = t;
    }
    return -1;
}

bool vo_has_prev(void)
{
    AcquireSRWLockExclusive(&g_lock);
    bool ok = neighbour_locked(-1) >= 0;
    ReleaseSRWLockExclusive(&g_lock);
    return ok;
}

bool vo_has_next(void)
{
    AcquireSRWLockExclusive(&g_lock);
    bool ok = neighbour_locked(+1) >= 0;
    ReleaseSRWLockExclusive(&g_lock);
    return ok;
}

const char* vo_move(int delta)
{
    AcquireSRWLockExclusive(&g_lock);

    int target = neighbour_locked(delta);
    while (target >= 0 && !file_is_there(g_entries[target].path)) {
        /* The file is gone: the entry stays in the list but is no longer a
           neighbour anyone can navigate to. */
        g_entries[target].resolved = false;
        target = neighbour_locked(delta);
    }

    if (target >= 0) g_index = target;
    const char* path = (target >= 0) ? g_entries[target].path : NULL;
    ReleaseSRWLockExclusive(&g_lock);
    return path;
}

/* ----------------------------------------------------------- the enumeration     */

static void source_from_injection(const char* initial_path)
{
    /* g_source is handed in before the thread starts and never changed after. */
    for (int i = 0; i < g_source_count; ++i) {
        if (!window_handle()) break;          /* the app is closing */
        const char* path = g_source[i];
        if (!path) continue;
        if (_stricmp(path, initial_path) == 0 || vo_name_matches(path_basename(path)))
            vo_append(path);
    }
    if (window_handle() && vo_find(initial_path) < 0) vo_append(initial_path);
}

typedef struct VoJob {
    char* path;          /* the file the viewer was launched with */
    HWND  foreground;    /* GetForegroundWindow() at startup      */
} VoJob;

static DWORD WINAPI view_order_thread(void* arg)
{
    VoJob* job = (VoJob*)arg;
    char* initial_path = job->path;

    /* The list is emptied so the entries arrive one by one: navigation sees a
       growing order instead of a finished one. */
    vo_rebuild_start();

    if (selftest_mode()) {
        /* No live shell in the self-test: the order is the injected source, and
           with no source injected the file lives alone. */
        if (g_source_count > 0) source_from_injection(initial_path);
    } else if (window_handle() &&
               CoInitializeEx(NULL, COINIT_APARTMENTTHREADED) == S_OK) {
        vo_explorer_order(initial_path, job->foreground);
        CoUninitialize();
    }

    /* A window that is already gone means the app is closing: the order stays
       as far as it got. */
    if (window_handle() && vo_count() == 0) vo_append(initial_path);

    int at = vo_find(initial_path);
    if (window_handle() && at >= 0) vo_set_index(at);
    vo_freeze();

    free(initial_path);
    free(job);
    util_thread_shutdown();   /* this thread's last-error slot */
    return 0;
}

bool vo_start(const char* initial_path, HWND foreground_window)
{
    if (!initial_path) return false;

    /* The entries the enumeration appends are paths the shell resolved, so the
       launched file is remembered in the same absolute form: a path spelled
       differently would never be recognised as the current entry. */
    char* absolute = heap_absolute_path(initial_path);
    if (!absolute) return false;

    AcquireSRWLockExclusive(&g_lock);
    bool busy = (g_thread != NULL);
    ReleaseSRWLockExclusive(&g_lock);
    if (busy) { free(absolute); return false; }

    state_event();
    VoJob* job = (VoJob*)heap_alloc_zero(sizeof(VoJob));
    if (!job) { free(absolute); return false; }
    job->path       = heap_strdup(absolute);
    job->foreground = foreground_window;
    if (!job->path) { free(job); free(absolute); return false; }

    AcquireSRWLockExclusive(&g_lock);
    free(g_initial_path);
    g_initial_path = absolute;      /* this module now owns the copy */
    ReleaseSRWLockExclusive(&g_lock);

    HANDLE thread = CreateThread(NULL, 0, view_order_thread, job, 0, NULL);
    if (!thread) {
        free(job->path);
        free(job);
        util_set_error("the view-order thread could not be started (error %lu)",
                       (unsigned long)GetLastError());
        return false;
    }

    AcquireSRWLockExclusive(&g_lock);
    g_thread = thread;
    ReleaseSRWLockExclusive(&g_lock);
    return true;
}

bool test_vo_thread_exited(void)
{
    AcquireSRWLockExclusive(&g_lock);
    HANDLE thread = g_thread;
    ReleaseSRWLockExclusive(&g_lock);
    if (!thread) return true;
    return WaitForSingleObject(thread, 0) == WAIT_OBJECT_0;
}

void vo_set_test_source(const char** paths, int count)
{
    AcquireSRWLockExclusive(&g_lock);
    for (int i = 0; i < g_source_count; ++i) free(g_source[i]);
    free(g_source);
    g_source = NULL;
    g_source_count = 0;

    if (count > 0 && paths) {
        g_source = (char**)heap_alloc_zero((size_t)count * sizeof(char*));
        if (g_source) {
            for (int i = 0; i < count; ++i) {
                g_source[i] = heap_strdup(paths[i] ? paths[i] : "");
                if (g_source[i]) g_source_count = i + 1;
            }
        }
    }
    ReleaseSRWLockExclusive(&g_lock);
}

void vo_shutdown(void)
{
    AcquireSRWLockExclusive(&g_lock);
    HANDLE thread = g_thread;
    g_thread = NULL;
    ReleaseSRWLockExclusive(&g_lock);

    if (thread) {
        WaitForSingleObject(thread, 2000);
        CloseHandle(thread);
    }

    AcquireSRWLockExclusive(&g_lock);
    clear_locked();
    g_origin_window = NULL;
    free(g_initial_path);
    g_initial_path = NULL;
    for (int i = 0; i < g_source_count; ++i) free(g_source[i]);
    free(g_source);
    g_source = NULL;
    g_source_count = 0;
    ReleaseSRWLockExclusive(&g_lock);

    if (g_state_event) { CloseHandle(g_state_event); g_state_event = NULL; }
}
