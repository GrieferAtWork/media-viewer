#include "definc.h"

#include "session.h"

#include <string.h>
#include <windows.h>

#include "application.h"
#include "render.h"
#include "stubs.h"
#include "util.h"
#include "vieworder.h"
#include "window.h"

/* --------------------------------------------------------------------------
   A session is the state a reboot-relaunch has to come back with. The file is
   written by the WM_QUERYENDSESSION handler under the name the process
   registered with the restart manager, and read back by the new process.

   Layout: magic, flags, the window geometry, the number of view-order entries,
   then the shown path, its description and one path per view-order entry. Every
   string is an int32 byte count followed by UTF-8 bytes.
   -------------------------------------------------------------------------- */

static const char k_session_magic[4] = "MVS1";

/* One int32 in the file's own byte order. */
static void put_int32(Buf* b, long long value)
{
    int32_t v = (int32_t)value;
    buf_append(b, &v, sizeof(v));
}

static void put_string(Buf* b, const char* text)
{
    size_t len = text ? strlen(text) : 0;
    put_int32(b, (long long)len);
    if (len) buf_append(b, text, len);
}

char* heap_session_filename_dbg(LEAK_DBG_PARAMS)
{
    char* temp = heap_temp_path_dbg(LEAK_DBG_ARGS);
    if (!temp) return NULL;

    char* name = heap_format_dbg(LEAK_DBG_HERE_ "media-viewer-session-%lu.bin",
                                 (unsigned long)GetCurrentProcessId());
    if (!name) { free(temp); return NULL; }

    char* path = heap_join_path_dbg(temp, name LEAK_DBG__ARGS);
    free(temp);
    free(name);
    return path;
}

/* The file this app's session end writes: the one it was given, otherwise the
   process temp file. */
char* session_file_for(Application* app)
{
    app_assert(app != NULL);
#ifndef WITHOUT_TESTS
    if (stubs_active() && app_session_file(app)) return heap_strdup(app_session_file(app));
#endif // !WITHOUT_TESTS
    return heap_session_filename();
}

static void delete_session_file(const char* path)
{
    wchar_t* wide = wide_from_utf8(path);
    if (!wide) return;
    gle_warnif(!DeleteFileW(wide));
    free(wide);
}

/* Reads one int32 of the file at `pos`; false when the file is too short. */
static bool take_int32(const char* data, size_t len, size_t* pos, int32_t* out)
{
    if (*pos + sizeof(int32_t) > len) return false;
    memcpy(out, data + *pos, sizeof(int32_t));
    *pos += sizeof(int32_t);
    return true;
}

/* Reads one length-prefixed string into `out` (NULL when the length is 0). */
static bool take_string(const char* data, size_t len, size_t* pos, char** out)
{
    int32_t n = 0;
    if (!take_int32(data, len, pos, &n) || n < 0) return false;
    if ((size_t)n > len - *pos) return false;

    if (n == 0) { *out = NULL; return true; }
    *out = heap_dup_n(data + *pos, (size_t)n);
    *pos += (size_t)n;
    return *out != NULL;
}

bool session_read(const char* path, SessionSnapshot* snap, bool delete_after)
{
    app_assert(snap != NULL);
    memset(snap, 0, sizeof(*snap));
    if (!path) return false;

    size_t len = 0;
    char* data = heap_read_file(path, &len);
    if (!data) return false;

    /* The whole file is in memory: with delete_after it is no longer needed. */
    if (delete_after) delete_session_file(path);

    size_t pos = sizeof(k_session_magic);
    int32_t flags = 0, x = 0, y = 0, w = 0, h = 0, count = 0;

    bool ok = len >= sizeof(k_session_magic) &&
              memcmp(data, k_session_magic, sizeof(k_session_magic)) == 0 &&
              take_int32(data, len, &pos, &flags) &&
              take_int32(data, len, &pos, &x) &&
              take_int32(data, len, &pos, &y) &&
              take_int32(data, len, &pos, &w) &&
              take_int32(data, len, &pos, &h) &&
              take_int32(data, len, &pos, &count) &&
              count >= 0 &&
              take_string(data, len, &pos, &snap->shown) &&
              take_string(data, len, &pos, &snap->description);

    if (ok) {
        snap->maximized  = (flags & 1) != 0;
        snap->x          = x;
        snap->y          = y;
        snap->client_w   = w;
        snap->client_h   = h;
        snap->order_count = count;

        if (count > 0) {
            snap->order = (char**)heap_alloc_zero((size_t)count * sizeof(char*));
            if (!snap->order) { session_fini(snap); free(data); return false; }

            for (int i = 0; i < count; ++i) {
                if (!take_string(data, len, &pos, &snap->order[i])) {
                    session_fini(snap);
                    free(data);
                    return false;
                }
            }
        }
    } else {
        session_fini(snap);
    }

    free(data);
    return ok;
}

void session_fini(SessionSnapshot* snap)
{
    app_assert(snap != NULL);
    free(snap->shown);       snap->shown       = NULL;
    free(snap->description); snap->description = NULL;
    if (snap->order) {
        for (int i = 0; i < snap->order_count; ++i) free(snap->order[i]);
        free(snap->order);
    }
    snap->order       = NULL;
    snap->order_count = 0;
}

bool session_write(Window* window, const char* path)
{
    app_assert(window != NULL);
    if (!path) return false;

    int x = 0, y = 0, logical_w = 0, logical_h = 0;
    bool maximized = false;
    window_session_geometry(window, &x, &y, &maximized, &logical_w, &logical_h);

    ViewOrder*   order = window_view_order(window);
    Render*      view  = window_render(window);
    MediaSplit*  unit  = render_split(view);

    Buf b; buf_init(&b);
    buf_append(&b, k_session_magic, sizeof(k_session_magic));
    put_int32(&b, maximized ? 1 : 0);
    put_int32(&b, x);
    put_int32(&b, y);
    put_int32(&b, logical_w);
    put_int32(&b, logical_h);
    put_int32(&b, vo_count(order));

    const char* shown = split_side_a_path(unit);
    if (!shown) {
        Media* item = render_media(view);
        if (item) shown = media_current_path(item);
    }
    put_string(&b, shown);
    put_string(&b, split_active(unit) ? split_side_b_path(unit) : NULL);

    for (int i = 0; i < vo_count(order); ++i)
        put_string(&b, vo_path_at(order, i));

    size_t bytes = b.len;
    char*  text  = buf_take(&b);
    if (!text) return false;

    bool ok = heap_write_file(path, text, bytes);
    free(text);
    return ok;
}

bool session_restore(Window* window, const SessionSnapshot* snap)
{
    app_assert(window != NULL);
    app_assert(snap != NULL);

    if (snap->order_count <= 0 || !snap->order) return false;
    if (vo_seed(window_view_order(window), (const char**)snap->order,
               snap->order_count, snap->shown) < 0)
        return false;

    if (snap->shown) render_show(window_render(window), snap->shown);
    ui_invalidate(window_render(window));
    return true;
}
