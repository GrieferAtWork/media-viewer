#include "definc.h"
//
#include "watch.h"

#include <string.h>

#include "util.h"

/* --------------------------------------------------------------------------
    Change monitoring of directories.

    A watch belongs to one directory - the unit ReadDirectoryChangesW reads -
    and holds its handle, its read thread and the registrations of the files in
    it somebody cares about. A registration names one file and carries a
    callback with its cookie; the same file can be registered several times. A
    notification naming a registered file calls every registration of it, on the
    watch thread.

    | what a watch holds     | who touches it                              |
    |------------------------|-------------------------------------------|
    | the directory handle   | the watch thread; watch_fini closes it after|
    |                        | that thread has joined                      |
    | the registrations      | the thread and add/remove, under _lock      |
    | the stop event         | watch_fini sets it, the thread waits on it  |
    | the change event       | watch_manager_wait_reload                   |

    The read is issued as overlapped I/O, so the thread is never stuck inside the
    OS: it waits on {read complete, stop}. Stopping sets the stop event, the
    thread cancels the read it issued itself, drains it and exits; the join then
    lets watch_fini release the handles. A read whose buffer overflowed
    (ERROR_NOTIFY_ENUM_DIR) names nothing, so every registration of the
    directory is told that something changed.

    The manager is the hash table of a window's watches, keyed by directory name.
    Adding a path creates the watch of its directory when none exists; a watch
    whose last registration goes is finalized. The table is touched by the thread
    that arms and disarms - the UI thread - never by a watch thread; only the
    registration list of a watch is guarded, by its own lock.
    -------------------------------------------------------------------------- */

/* What a directory is watched for: its file names, its sizes, its write times. */
#define WATCH_FILTER \
    (FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE)

/* Bytes a single ReadDirectoryChangesW call may return. */
#define WATCH_BUFFER 16384

/* Buckets a manager starts with; the table doubles as watches are added. */
#define WATCH_INITIAL_BUCKETS 16

/* One registration of a directory watch. */
struct WatchHandle {
    char*          _file_name;    /* [1..1] [owned] the file inside the directory               */
    wchar_t*       _file_name_w;  /* [1..1] [owned] that name, wide: what the thread matches    */
    char*          _path;         /* [1..1] [owned] the full path, handed to the callback       */
    ChangeWatch*   _watch;        /* [1..1] [const] the watch this registration belongs to      */
    WatchCallback  _callback;     /* [1..1] [const] who to tell                                 */
    void*          _cookie;       /* [1..1] [const] handed to the callback                      */
    WatchHandle*   _next;         /* [0..1] the next registration of the same watch             */
};

/* ------------------------------------------------------------- the hash table */

static int bucket_of(const char* dirname, int bucket_count)
{
    /* FNV-1a over the directory name. */
    unsigned long long hash = 14695981039346656037ULL;
    for (const char* p = dirname; *p; ++p) {
        hash ^= (unsigned char)*p;
        hash *= 1099511628211ULL;
    }
    return (int)(hash % (unsigned long long)bucket_count);
}

static ChangeWatch* table_find(const ChangeWatchManager* m, const char* dirname)
{
    int slot = bucket_of(dirname, m->_bucket_count);
    for (ChangeWatch* w = m->_buckets[slot]; w; w = w->_next)
        if (strcmp(w->_dirname, dirname) == 0) return w;
    return NULL;
}

/* Double the table when it is full. Keeping the chain short matters: every
   notification walks it. */
static void table_grow(ChangeWatchManager* m)
{
    if (m->_watch_count < m->_bucket_count) return;

    int count = m->_bucket_count * 2;
    ChangeWatch** buckets = (ChangeWatch**)heap_alloc_zero((size_t)count * sizeof(ChangeWatch*));
    if (!buckets) return;

    for (int i = 0; i < m->_bucket_count; ++i) {
        ChangeWatch* w = m->_buckets[i];
        while (w) {
            ChangeWatch* next = w->_next;
            int slot = bucket_of(w->_dirname, count);
            w->_next = buckets[slot];
            buckets[slot] = w;
            w = next;
        }
    }
    free(m->_buckets);
    m->_buckets      = buckets;
    m->_bucket_count = count;
}

/* ------------------------------------------------------------ registrations */

static void release_handle(WatchHandle* h)
{
    free(h->_file_name);   h->_file_name   = NULL;
    free(h->_file_name_w); h->_file_name_w = NULL;
    free(h->_path);        h->_path        = NULL;
    free(h);
}

WatchHandle* watch_add(ChangeWatch* watch, const char* file_name,
                       WatchCallback callback, void* cookie)
{
    app_assert(watch != NULL);
    app_assert(file_name != NULL);
    app_assert(file_name[0] != '\0');
    app_assert(callback != NULL);

    WatchHandle* h = (WatchHandle*)heap_alloc(sizeof(WatchHandle));
    if (!h) { util_set_error("out of memory for a change registration"); return NULL; }
    memset(h, 0, sizeof(*h));

    h->_file_name   = heap_strdup(file_name);
    h->_file_name_w = wide_from_utf8(file_name);
    h->_path        = heap_join_path(watch->_dirname, file_name);
    if (!h->_file_name || !h->_file_name_w || !h->_path) {
        release_handle(h);
        util_set_error("out of memory for a change registration");
        return NULL;
    }
    h->_callback = callback;
    h->_cookie   = cookie;
    h->_watch    = watch;

    AcquireSRWLockExclusive(&watch->_lock);
    h->_next       = watch->_handles;
    watch->_handles = h;
    ReleaseSRWLockExclusive(&watch->_lock);
    return h;
}

void watch_remove(ChangeWatch* watch, WatchHandle* handle)
{
    app_assert(watch != NULL);
    app_assert(handle != NULL);

    AcquireSRWLockExclusive(&watch->_lock);
    WatchHandle** slot = &watch->_handles;
    while (*slot && *slot != handle) slot = &(*slot)->_next;
    if (*slot) {
        *slot = handle->_next;
        release_handle(handle);
    }
    ReleaseSRWLockExclusive(&watch->_lock);
}

int watch_registration_count(ChangeWatch* watch)
{
    app_assert(watch != NULL);
    AcquireSRWLockShared(&watch->_lock);
    int count = 0;
    for (const WatchHandle* h = watch->_handles; h; h = h->_next) ++count;
    ReleaseSRWLockShared(&watch->_lock);
    return count;
}

/* ------------------------------------------------------------- the watch thread */

static void notify(ChangeWatch* watch, const FILE_NOTIFY_INFORMATION* entry)
{
    WatchAction action =
        (entry->Action == FILE_ACTION_REMOVED ||
         entry->Action == FILE_ACTION_RENAMED_OLD_NAME) ? WATCH_GONE : WATCH_CHANGED;
    size_t len = entry->FileNameLength / sizeof(wchar_t);

    /* The callbacks run while the lock is held: add and remove wait for the
       walk, so a callback can never be called through a freed handle. A
       callback therefore never touches the watch it was called from. */
    bool matched = false;
    AcquireSRWLockExclusive(&watch->_lock);
    for (const WatchHandle* h = watch->_handles; h; h = h->_next) {
        if (len == wcslen(h->_file_name_w) &&
            _wcsnicmp(entry->FileName, h->_file_name_w, len) == 0) {
            h->_callback(h->_cookie, action, h->_path);
            matched = true;
        }
    }
    ReleaseSRWLockExclusive(&watch->_lock);
    if (matched) SetEvent(watch->_change_event);
}

/* The read buffer overflowed: something in the directory changed, which file is
   not known, so every registration is told. */
static void notify_every(ChangeWatch* watch)
{
    AcquireSRWLockExclusive(&watch->_lock);
    for (const WatchHandle* h = watch->_handles; h; h = h->_next)
        h->_callback(h->_cookie, WATCH_CHANGED, h->_path);
    ReleaseSRWLockExclusive(&watch->_lock);
    if (watch->_handles) SetEvent(watch->_change_event);
}

static DWORD WINAPI watch_loop(void* arg)
{
    ChangeWatch* watch = (ChangeWatch*)arg;

    /* This watch's session: the handles stay intact until the thread has joined. */
    HANDLE dir  = watch->_dir;
    HANDLE io   = watch->_io_event;
    HANDLE stop = watch->_stop;

    unsigned char buffer[WATCH_BUFFER];
    OVERLAPPED    ov;
    memset(&ov, 0, sizeof(ov));
    ov.hEvent = io;

    TRACE_THREAD_CRASHES_BEGIN();
    for (;;) {
        ResetEvent(io);

        DWORD returned = 0;
        BOOL issued = ReadDirectoryChangesW(dir, buffer, sizeof(buffer), FALSE,
                                           WATCH_FILTER, NULL, &ov, NULL);
        if (!issued && GetLastError() != ERROR_IO_PENDING) break;   /* the directory is gone */

        HANDLE who[2] = { io, stop };
        if (WaitForMultipleObjects(2, who, FALSE, INFINITE) != WAIT_OBJECT_0) {
            /* Stop requested. This read was issued by this thread a few lines
               above, so the cancellation cannot race with another issuer; the
               drain keeps the OVERLAPPED alive until the read is truly done. */
            CancelIoEx(dir, &ov);
            GetOverlappedResult(dir, &ov, &returned, TRUE);
            break;
        }

        returned = 0;
        if (!GetOverlappedResult(dir, &ov, &returned, FALSE)) {
            if (GetLastError() == ERROR_NOTIFY_ENUM_DIR) {
                notify_every(watch);
                continue;
            }
            break;
        }

        const FILE_NOTIFY_INFORMATION* entry = (const FILE_NOTIFY_INFORMATION*)buffer;
        for (;;) {
            notify(watch, entry);
            if (!entry->NextEntryOffset) break;
            entry = (const FILE_NOTIFY_INFORMATION*)((const unsigned char*)entry +
                                                    entry->NextEntryOffset);
        }
    }
    TRACE_THREAD_CRASHES_END("change-watch thread");
    return 0;
}

/* ---------------------------------------------------------- start / end a watch */

static bool watch_start(ChangeWatch* watch, const char* dirname)
{
    memset(watch, 0, sizeof(*watch));
    InitializeSRWLock(&watch->_lock);

    wchar_t* dirname_w = wide_from_utf8(dirname);
    HANDLE dir = dirname_w ? CreateFileW(dirname_w, FILE_LIST_DIRECTORY,
                                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                         NULL, OPEN_EXISTING,
                                         FILE_ATTRIBUTE_DIRECTORY | FILE_FLAG_BACKUP_SEMANTICS |
                                         FILE_FLAG_OVERLAPPED, NULL)
                           : INVALID_HANDLE_VALUE;
    free(dirname_w);

    if (dir == INVALID_HANDLE_VALUE) {
        util_set_error("the change watch could not open '%s' (error %lu)",
                       dirname, (unsigned long)GetLastError());
        return false;
    }
    /* The pipe namespace opens as a handle too, but reports no file changes: a
       watch only lives on a real directory. */
    if (GetFileType(dir) != FILE_TYPE_DISK) {
        CloseHandle(dir);
        util_set_error("'%s' is not a directory on a disk", dirname);
        return false;
    }

    HANDLE io   = CreateEventW(NULL, TRUE, FALSE, NULL);
    HANDLE stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    HANDLE done = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!io || !stop || !done) {
        if (io)   CloseHandle(io);
        if (stop) CloseHandle(stop);
        if (done) CloseHandle(done);
        CloseHandle(dir);
        util_set_error("the change watch could not set up (error %lu)",
                       (unsigned long)GetLastError());
        return false;
    }

    watch->_dirname      = heap_strdup(dirname);
    watch->_dir          = dir;
    watch->_io_event     = io;
    watch->_stop         = stop;
    watch->_change_event = done;
    watch->_thread       = CreateThread(NULL, 0, watch_loop, watch, 0, NULL);
    if (!watch->_thread) {
        CloseHandle(dir); CloseHandle(io); CloseHandle(stop); CloseHandle(done);
        free(watch->_dirname);
        memset(watch, 0, sizeof(*watch));
        util_set_error("the change watch thread could not be created");
        return false;
    }
    return true;
}

static void watch_fini(ChangeWatch* watch)
{
    SetEvent(watch->_stop);
    WaitForSingleObject(watch->_thread, INFINITE);
    CloseHandle(watch->_thread);
    CloseHandle(watch->_dir);
    CloseHandle(watch->_io_event);
    CloseHandle(watch->_stop);
    CloseHandle(watch->_change_event);

    AcquireSRWLockExclusive(&watch->_lock);
    while (watch->_handles) {
        WatchHandle* h = watch->_handles;
        watch->_handles = h->_next;
        release_handle(h);
    }
    ReleaseSRWLockExclusive(&watch->_lock);

    free(watch->_dirname);
    DBG_memset(watch, sizeof(*watch));
}

/* -------------------------------------------------------------- the manager */

bool watch_manager_init(ChangeWatchManager* manager)
{
    app_assert(manager != NULL);

    memset(manager, 0, sizeof(*manager));
    manager->_bucket_count = WATCH_INITIAL_BUCKETS;
    manager->_buckets = (ChangeWatch**)heap_alloc_zero(
        (size_t)manager->_bucket_count * sizeof(ChangeWatch*));
    if (!manager->_buckets) {
        util_set_error("the change-watch table could not be allocated");
        return false;
    }
    return true;
}

void watch_manager_fini(ChangeWatchManager* manager)
{
    app_assert(manager != NULL);

    for (int i = 0; i < manager->_bucket_count; ++i) {
        ChangeWatch* w = manager->_buckets[i];
        while (w) {
            ChangeWatch* next = w->_next;
            watch_fini(w);
            free(w);
            w = next;
        }
        manager->_buckets[i] = NULL;
    }
    manager->_watch_count = 0;

    free(manager->_buckets);
    DBG_memset(manager, sizeof(*manager));
}

WatchHandle* watch_manager_add(ChangeWatchManager* manager, const char* path,
                               WatchCallback callback, void* cookie)
{
    app_assert(manager != NULL);
    app_assert(callback != NULL);
    if (!path || !path[0]) return NULL;

    char* dirname = heap_parent_dir(path);
    if (!dirname) return NULL;

    ChangeWatch* watch = table_find(manager, dirname);
    if (!watch) {
        watch = (ChangeWatch*)heap_alloc(sizeof(ChangeWatch));
        if (!watch) {
            free(dirname);
            util_set_error("out of memory for a change watch");
            return NULL;
        }
        if (!watch_start(watch, dirname)) {
            free(watch);
            free(dirname);
            return NULL;
        }
        table_grow(manager);
        int slot = bucket_of(dirname, manager->_bucket_count);
        watch->_next = manager->_buckets[slot];
        manager->_buckets[slot] = watch;
        manager->_watch_count++;
    }

    WatchHandle* handle = watch_add(watch, path_basename(path), callback, cookie);
    free(dirname);
    return handle;
}

void watch_manager_remove(ChangeWatchManager* manager, WatchHandle* handle)
{
    app_assert(manager != NULL);
    if (!handle) return;

    ChangeWatch* watch = handle->_watch;
    watch_remove(watch, handle);

    if (!watch->_handles) {
        int slot = bucket_of(watch->_dirname, manager->_bucket_count);
        ChangeWatch** slot_chain = &manager->_buckets[slot];
        while (*slot_chain && *slot_chain != watch) slot_chain = &(*slot_chain)->_next;
        if (*slot_chain) {
            *slot_chain = watch->_next;
            manager->_watch_count--;
        }
        watch_fini(watch);
        free(watch);
    }
}

bool watch_manager_wait_reload(ChangeWatchManager* manager, const char* path, int timeout_ms)
{
    app_assert(manager != NULL);
    if (!path || !path[0]) return false;

    char* dirname = heap_parent_dir(path);
    if (!dirname) return false;

    ChangeWatch* watch = table_find(manager, dirname);
    free(dirname);

    return watch != NULL &&
           WaitForSingleObject(watch->_change_event, (DWORD)timeout_ms) == WAIT_OBJECT_0;
}

#ifndef WITHOUT_TESTS
int test_watch_count(const ChangeWatchManager* manager)
{
    app_assert(manager != NULL);
    return manager->_watch_count;
}

int test_watch_registration_count(const ChangeWatchManager* manager)
{
    app_assert(manager != NULL);
    int count = 0;
    for (int i = 0; i < manager->_bucket_count; ++i)
        for (ChangeWatch* w = manager->_buckets[i]; w; w = w->_next)
            count += watch_registration_count(w);
    return count;
}

ChangeWatch* test_watch_of_directory(const ChangeWatchManager* manager, const char* dirname)
{
    app_assert(manager != NULL);
    app_assert(dirname != NULL);
    return table_find(manager, dirname);
}
#endif // !WITHOUT_TESTS
