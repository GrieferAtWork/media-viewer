#include "definc.h"

#include "vieworder_fallback.h"

#include <windows.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"
#include "dynlib/shlwapi.h"   /* StrCmpLogicalW, and its written-out fallback */
#include "vieworder.h"  /* vo_name_matches */
#include "util.h"

/* --------------------------------------------------------------------------
   The fallback view order: every file in the folder of the launched file that
   passes the name filter, sorted by the configured key. alpha-asc is the order
   FindNextFile reports the entries in and is streamed straight through; every
   other mode collects the entries first, sorts them, and then hands them over
   one at a time. doc/vieworder.md.
   -------------------------------------------------------------------------- */

typedef struct VoFallbackEntry {
    char*     path;     /* [1..1] [owned] absolute path, as the entries are spelled */
    wchar_t*  name;     /* [1..1] [owned] the basename, in wide form */
    FILETIME  created;  /* the file's creation time: zero when it could not be read */
    FILETIME  modified; /* the last write: zero when it could not be read */
    ULARGE_INTEGER size;/* bytes of the file: zero when it could not be read */
} VoFallbackEntry;

static unsigned long long file_time_units(const FILETIME* t)
{
    ULARGE_INTEGER u;
    u.LowPart  = t->dwLowDateTime;
    u.HighPart = t->dwHighDateTime;
    return u.QuadPart;
}

/* Names compared the way Explorer's version sort compares them: the shell's
   comparison when shlwapi.dll is bound, the ASCII version written out when it is
   not. */
static int compare_name(const VoFallbackEntry* a, const VoFallbackEntry* b)
{
    static shlwapi_StrCmpLogicalW used_StrCmpLogicalW = NULL;
    if (used_StrCmpLogicalW == NULL) {
        LibShlwapi* shell = shlwapi_require();
        used_StrCmpLogicalW = shell ? shell->StrCmpLogicalW
                                    : ascii_version_cmp;
    }
    return used_StrCmpLogicalW(a->name, b->name);
}

static int compare_created(const VoFallbackEntry* a, const VoFallbackEntry* b)
{
    unsigned long long x = file_time_units(&a->created);
    unsigned long long y = file_time_units(&b->created);
    return x < y ? -1 : x > y ? 1 : 0;
}

static int compare_modified(const VoFallbackEntry* a, const VoFallbackEntry* b)
{
    unsigned long long x = file_time_units(&a->modified);
    unsigned long long y = file_time_units(&b->modified);
    return x < y ? -1 : x > y ? 1 : 0;
}

static int compare_size(const VoFallbackEntry* a, const VoFallbackEntry* b)
{
    return a->size.QuadPart < b->size.QuadPart ? -1
           : a->size.QuadPart > b->size.QuadPart ? 1 : 0;
}

static int cmp_version_asc(const VoFallbackEntry* a, const VoFallbackEntry* b) { return compare_name(a, b); }
static int cmp_version_desc(const VoFallbackEntry* a, const VoFallbackEntry* b) { return -compare_name(a, b); }

/* Equal keys fall back to a version-ascending name, so the order is fixed. */
static int cmp_created_asc(const VoFallbackEntry* a, const VoFallbackEntry* b)
{ int by_time = compare_created(a, b); return by_time ? by_time : compare_name(a, b); }

static int cmp_created_desc(const VoFallbackEntry* a, const VoFallbackEntry* b)
{ int by_time = -compare_created(a, b); return by_time ? by_time : compare_name(a, b); }

static int cmp_modified_asc(const VoFallbackEntry* a, const VoFallbackEntry* b)
{ int by_time = compare_modified(a, b); return by_time ? by_time : compare_name(a, b); }

static int cmp_modified_desc(const VoFallbackEntry* a, const VoFallbackEntry* b)
{ int by_time = -compare_modified(a, b); return by_time ? by_time : compare_name(a, b); }

static int cmp_size_asc(const VoFallbackEntry* a, const VoFallbackEntry* b)
{ int by_size = compare_size(a, b); return by_size ? by_size : compare_name(a, b); }

static int cmp_size_desc(const VoFallbackEntry* a, const VoFallbackEntry* b)
{ int by_size = -compare_size(a, b); return by_size ? by_size : compare_name(a, b); }

/* One comparator per mode, indexed by ViewOrderFallback. The two alpha modes are
   ordered by the directory itself, so they have none. */
static int (*const g_comparators[])(const VoFallbackEntry*, const VoFallbackEntry*) = {
    NULL,               /* none: no order is built */
    NULL,               /* alpha-asc: the directory's own order */
    NULL,               /* alpha-desc: that order reversed */
    cmp_version_asc,  cmp_version_desc,
    cmp_created_asc,  cmp_created_desc,
    cmp_modified_asc, cmp_modified_desc,
    cmp_size_asc,     cmp_size_desc
};

static void entry_free(VoFallbackEntry* e)
{
    free(e->path);
    free(e->name);
    e->path = NULL;
    e->name = NULL;
}

static bool entry_add(VoFallbackEntry** entries, int* count, int* capacity,
                      const char* folder, const char* name_utf8,
                      bool needs_attributes)
{
    if (*count == *capacity) {
        int new_cap = *capacity ? *capacity * 2 : 32;
        VoFallbackEntry* grown = (VoFallbackEntry*)heap_alloc_zero((size_t)new_cap * sizeof(VoFallbackEntry));
        if (!grown) return false;
        if (*count)
            memcpy(grown, *entries, (size_t)*count * sizeof(VoFallbackEntry));
        free(*entries);
        *entries  = grown;
        *capacity = new_cap;
    }

    VoFallbackEntry* e = &(*entries)[*count];
    e->path = heap_join_path(folder, name_utf8);
    e->name = wide_from_utf8(name_utf8);
    if (!e->path || !e->name) { entry_free(e); return false; }

    if (needs_attributes) {
        wchar_t* wide_path = wide_from_utf8(e->path);
        if (wide_path) {
            WIN32_FILE_ATTRIBUTE_DATA attr;
            if (GetFileAttributesExW(wide_path, GetFileExInfoStandard, &attr)) {
                e->created       = attr.ftCreationTime;
                e->modified      = attr.ftLastWriteTime;
                e->size.HighPart = attr.nFileSizeHigh;
                e->size.LowPart  = attr.nFileSizeLow;
            }
            free(wide_path);
        }
    }

    ++*count;
    return true;
}

bool vo_fallback_order(Config* cfg, const char* initial_path,
                      VoOrderSink sink, void* sink_ctx,
                      VoCancelCheck cancelled, void* cancelled_ctx)
{
    app_assert(cfg != NULL);
    app_assert(sink != NULL);

    if (!initial_path) return false;

    config_rlock(cfg);
    ViewOrderFallback mode = cfg->view_order_fallback;
    config_runlock(cfg);

    if (mode == VO_FALLBACK_NONE) return false;

    char* folder = heap_parent_dir(initial_path);
    if (!folder) return false;

    char* search_utf8 = heap_join_path(folder, "*");
    wchar_t* search   = search_utf8 ? wide_from_utf8(search_utf8) : NULL;
    free(search_utf8);
    if (!search) { free(folder); return false; }

    /* The launched file joins the order whatever its name, so it is recognised by
       its basename before the filter is applied. */
    wchar_t* launched_name = wide_from_utf8(path_basename(initial_path));

    WIN32_FIND_DATAW found;
    HANDLE walk = FindFirstFileW(search, &found);
    if (walk == INVALID_HANDLE_VALUE) {
        free(search); free(folder); free(launched_name);
        return false;
    }

    bool needs_attributes = mode != VO_FALLBACK_ALPHA_ASC && mode != VO_FALLBACK_ALPHA_DESC;
    VoFallbackEntry* entries = NULL;
    int count = 0, capacity = 0;
    bool streamed = false;

    do {
        if (cancelled && cancelled(cancelled_ctx)) break;
        if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;

        char* name = heap_dup_w(found.cFileName);
        if (!name) continue;
        bool admitted = vo_name_matches(cfg, name) ||
                        (launched_name && _wcsicmp(found.cFileName, launched_name) == 0);
        if (!admitted) { free(name); continue; }

        if (mode == VO_FALLBACK_ALPHA_ASC) {
            char* path = heap_join_path(folder, name);
            free(name);
            if (path) { sink(path, sink_ctx); free(path); streamed = true; }
            continue;
        }

        /* An entry that cannot be built is left out; the walk carries on. */
        entry_add(&entries, &count, &capacity, folder, name, needs_attributes);
        free(name);
    } while (FindNextFileW(walk, &found) != FALSE);

    FindClose(walk);
    free(search);
    free(folder);
    free(launched_name);

    if (count == 0) return streamed;

    if (mode == VO_FALLBACK_ALPHA_DESC) {
        for (int i = 0; i < count / 2; ++i) {
            VoFallbackEntry swap = entries[i];
            entries[i]           = entries[count - 1 - i];
            entries[count - 1 - i] = swap;
        }
    } else if (g_comparators[mode]) {
        qsort(entries, (size_t)count, sizeof(VoFallbackEntry),
              (int (*)(const void*, const void*))g_comparators[mode]);
    }

    for (int i = 0; i < count; ++i) {
        if (cancelled && cancelled(cancelled_ctx)) break;
        sink(entries[i].path, sink_ctx);
    }
    for (int i = 0; i < count; ++i) entry_free(&entries[i]);
    free(entries);

    return true;
}
