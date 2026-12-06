#include "definc.h"
//

#include "vieworder.h"

#include <string.h>
#include <ctype.h>

#include "config.h"
#include "util.h"

/* --------------------------------------------------------------------------
   One list of paths and one current position. Entries are heap strings owned by
   this module; the array is exactly as long as the list handed in.
   -------------------------------------------------------------------------- */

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

static char** g_paths;
static int    g_count;
static int    g_index;

void vo_clear(void)
{
    for (int i = 0; i < g_count; ++i) free(g_paths ? g_paths[i] : NULL);
    free(g_paths);
    g_paths = NULL;
    g_count = 0;
    g_index = -1;
}

int vo_seed(const char** paths, int count, const char* initial)
{
    vo_clear();

    if (count <= 0 || !paths) return -1;

    g_paths = (char**)heap_alloc_zero((size_t)count * sizeof(char*));
    if (!g_paths) return -1;
    g_count = count;

    for (int i = 0; i < count; ++i) {
        g_paths[i] = heap_strdup(paths[i] ? paths[i] : "");
        if (!g_paths[i]) { vo_clear(); return -1; }
    }

    g_index = 0;
    if (initial) {
        int at = vo_find(initial);
        if (at >= 0) g_index = at;
    }
    return g_index;
}

int vo_index(void)  { return g_index; }

const char* vo_current_path(void)
{
    return (g_index >= 0 && g_index < g_count) ? g_paths[g_index] : NULL;
}

int vo_find(const char* path)
{
    if (!path) return -1;
    for (int i = 0; i < g_count; ++i)
        if (g_paths[i] && strcmp(g_paths[i], path) == 0) return i;
    return -1;
}

bool vo_set_index(int i)
{
    if (i < 0 || i >= g_count) return false;
    g_index = i;
    return true;
}

bool vo_has_prev(void)
{
    /* A list of one file has no neighbour: wrapping onto itself is not a step. */
    if (g_count <= 1) return false;
    return g_index > 0 || config()->loop_vieworder;
}

bool vo_has_next(void)
{
    if (g_count <= 1) return false;
    return g_index < g_count - 1 || config()->loop_vieworder;
}

const char* vo_move(int delta)
{
    if (g_count <= 1) return NULL;
    if (g_index < 0) g_index = 0;
    if (delta == 0) return g_paths[g_index];

    int target = g_index + delta;

    if (target < 0 || target >= g_count) {
        if (!config()->loop_vieworder) return NULL;
        /* One step past either end lands on the opposite end. */
        target = ((target % g_count) + g_count) % g_count;
    }

    g_index = target;
    return g_paths[g_index];
}

void vo_shutdown(void) { vo_clear(); }
