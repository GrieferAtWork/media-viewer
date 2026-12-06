#include "definc.h"
//

#include "vieworder.h"

#include <string.h>

#include "config.h"
#include "util.h"

/* --------------------------------------------------------------------------
   One list of paths and one current position. Entries are heap strings owned by
   this module; the array is exactly as long as the list handed in.
   -------------------------------------------------------------------------- */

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

int vo_count(void)  { return g_count; }
int vo_index(void)  { return g_index; }

const char* vo_path(int i)
{
    if (i < 0 || i >= g_count) return NULL;
    return g_paths[i];
}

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

int vo_set_index(int i)
{
    if (i < 0 || i >= g_count) return 0;
    g_index = i;
    return 1;
}

int vo_has_prev(void)
{
    /* A list of one file has no neighbour: wrapping onto itself is not a step. */
    if (g_count <= 1) return 0;
    return g_index > 0 || config()->loop_vieworder;
}

int vo_has_next(void)
{
    if (g_count <= 1) return 0;
    return g_index < g_count - 1 || config()->loop_vieworder;
}

const char* vo_prev_path(void)
{
    if (g_count <= 1 || g_index < 0) return NULL;
    if (g_index > 0) return g_paths[g_index - 1];
    return config()->loop_vieworder ? g_paths[g_count - 1] : NULL;
}

const char* vo_next_path(void)
{
    if (g_count <= 1 || g_index < 0) return NULL;
    if (g_index < g_count - 1) return g_paths[g_index + 1];
    return config()->loop_vieworder ? g_paths[0] : NULL;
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
