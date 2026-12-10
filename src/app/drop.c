#include "definc.h"

#include "drop.h"
#include "window.h"
#include "util.h"

#include <windows.h>
#include <ole2.h>      /* RegisterDragDrop, RevokeDragDrop, ReleaseStgMedium */
#include <oleidl.h>    /* IDataObject, IStream */
#include <shlobj.h>    /* CFSTR_FILEDESCRIPTOR*, FILEGROUPDESCRIPTOR* */
#include <string.h>

/* --------------------------------------------------------------------------
   A dropped file reaches the window by one of two routes: the shell's
   WM_DROPFILES list (DragAcceptFiles) or the OLE data object of a drag
   (RegisterDragDrop). Both end with one file handed to the window. doc/drop.md
   -------------------------------------------------------------------------- */

/* -------------------------------------------------------------- the OLE data object */

/* Ask the data object for one shell format. The CFSTR_* names are not
   predefined format ids: they have to be registered first. */
static CLIPFORMAT shell_format(const char* name)
{
    return (CLIPFORMAT)RegisterClipboardFormat(name);
}

/* true when `data` answers with a medium for `format` (index -1 for the whole
   item), which the caller releases with ReleaseStgMedium. */
static bool data_object_get(IDataObject* data, CLIPFORMAT format, LONG index,
                            DWORD tymed, STGMEDIUM* medium)
{
    app_assert(data != NULL);
    app_assert(medium != NULL);
    if (!format) return false;

    FORMATETC fmt;
    memset(&fmt, 0, sizeof(fmt));
    fmt.cfFormat = format;
    fmt.ptd      = NULL;
    fmt.tymed    = tymed;
    fmt.lindex   = index;
    fmt.dwAspect = DVASPECT_CONTENT;

    memset(medium, 0, sizeof(*medium));
    return data->lpVtbl->GetData(data, &fmt, medium) == S_OK;
}

/* One entry of the dropped file list, in the shape the window works with. */
typedef struct DropItem {
    char*  name;        /* [1..1] [owned] the file's own name, UTF-8 */
    DWORD  attributes;  /* the file attributes the source reports */
} DropItem;

/* Read the descriptor into heap items. `count` receives how many there are;
    NULL when the data object carries no file list. */
static DropItem* data_object_items(IDataObject* data, int* out_count)
{
    app_assert(out_count != NULL);
    *out_count = 0;

    STGMEDIUM medium;
    bool wide = data_object_get(data, shell_format(CFSTR_FILEDESCRIPTORW), -1,
                                TYMED_HGLOBAL, &medium);
    if (!wide) {
        if (!data_object_get(data, shell_format(CFSTR_FILEDESCRIPTORA), -1,
                             TYMED_HGLOBAL, &medium)) return NULL;
    }

    size_t size  = GlobalSize(medium.hGlobal);
    void*  bits  = GlobalLock(medium.hGlobal);
    if (!bits) { GlobalUnlock(medium.hGlobal); ReleaseStgMedium(&medium); return NULL; }

    DropItem* items = NULL;
    int       count = 0;

    if (wide) {
        const FILEGROUPDESCRIPTORW* g = (const FILEGROUPDESCRIPTORW*)bits;
        if (size >= sizeof(FILEGROUPDESCRIPTORW)) {
            count = (int)g->cItems;
            if (sizeof(FILEGROUPDESCRIPTORW) + (size_t)(count - 1) * sizeof(FILEDESCRIPTORW) > size)
                count = 0;
        }
        if (count > 0) {
            items = (DropItem*)heap_alloc_zero((size_t)count * sizeof(DropItem));
            if (items)
                for (int i = 0; i < count; ++i) {
                    items[i].name       = heap_dup_w(g->fgd[i].cFileName);
                    items[i].attributes = g->fgd[i].dwFileAttributes;
                }
        }
    } else {
        const FILEGROUPDESCRIPTORA* g = (const FILEGROUPDESCRIPTORA*)bits;
        if (size >= sizeof(FILEGROUPDESCRIPTORA)) {
            count = (int)g->cItems;
            if (sizeof(FILEGROUPDESCRIPTORA) + (size_t)(count - 1) * sizeof(FILEDESCRIPTORA) > size)
                count = 0;
        }
        if (count > 0) {
            items = (DropItem*)heap_alloc_zero((size_t)count * sizeof(DropItem));
            if (items)
                for (int i = 0; i < count; ++i) {
                    wchar_t* name = (wchar_t*)heap_alloc_zero(sizeof(wchar_t) * MAX_PATH);
                    if (name) {
                        int chars = MultiByteToWideChar(CP_ACP, 0, g->fgd[i].cFileName,
                                                       MAX_PATH, name, MAX_PATH);
                        items[i].name = chars > 0 ? heap_dup_w(name) : NULL;
                    }
                    items[i].attributes = g->fgd[i].dwFileAttributes;
                    free(name);
                }
        }
    }

    GlobalUnlock(medium.hGlobal);
    ReleaseStgMedium(&medium);

    if (!items) return NULL;
    *out_count = count;
    return items;
}

static void drop_items_free(DropItem* items, int count)
{
    for (int i = 0; i < count; ++i) free(items[i].name);
    free(items);
}

/* The first entry of the list that is a file rather than a directory; -1 when
   there is none. */
static int first_dropped_file(DropItem* items, int count)
{
    for (int i = 0; i < count; ++i)
        if (items[i].name && items[i].name[0] &&
            !(items[i].attributes & FILE_ATTRIBUTE_DIRECTORY))
            return i;
    return -1;
}

/* The first entry of a shell file list that is a file that exists: heap-
   allocated UTF-8, NULL when the list holds none. */
static char* hdrop_first_file(HDROP hdrop)
{
    if (!hdrop) return NULL;

    UINT count = DragQueryFileW(hdrop, 0xFFFFFFFF, NULL, 0);
    for (UINT i = 0; i < count; ++i) {
        UINT len = DragQueryFileW(hdrop, i, NULL, 0);
        if (len == 0) continue;

        wchar_t* wide = (wchar_t*)heap_alloc(((size_t)len + 1) * sizeof(wchar_t));
        if (!wide) continue;
        if (DragQueryFileW(hdrop, i, wide, len + 1) != len) { free(wide); continue; }

        DWORD attributes = GetFileAttributesW(wide);
        char* path = (attributes != INVALID_FILE_ATTRIBUTES &&
                      !(attributes & FILE_ATTRIBUTE_DIRECTORY)) ? heap_dup_w(wide) : NULL;
        free(wide);

        if (path) return path;
    }
    return NULL;
}

/* The real path of the first dropped file, taken from the data object's CF_HDROP
   block: the same DROPFILES structure WM_DROPFILES carries. NULL when the source
   does not offer it; the medium is released here. */
static char* hdrop_path_of(IDataObject* data)
{
    STGMEDIUM medium;
    if (!data_object_get(data, (CLIPFORMAT)CF_HDROP, -1, TYMED_HGLOBAL, &medium)) return NULL;

    char* path = hdrop_first_file((HDROP)medium.hGlobal);
    ReleaseStgMedium(&medium);
    return path;
}

/* --------------------------------------------------------------- pipe feeding */

/* A name a pipe can carry: characters Windows refuses become '_'. */
static void sanitize_name(char* name)
{
    for (char* c = name; *c; ++c)
        if (*c == '/' || *c == '\\' || *c == ':' || *c == '*' || *c == '?' ||
            *c == '"' || *c == '<' || *c == '>' || *c == '|' || *c == '\t' || *c == '\n')
            *c = '_';
}

/* Push `len` bytes of `bits` into `pipe`; returns how many got through. */
static size_t pipe_write(HANDLE pipe, const void* bits, size_t len)
{
    size_t off = 0;
    while (off < len) {
        size_t want = len - off;
        if (want > 65536) want = 65536;

        DWORD written = 0;
        if (!WriteFile(pipe, (const char*)bits + off, (DWORD)want, &written, NULL) ||
            written == 0) break;
        off += written;
    }
    return off;
}

/* Take a medium's contents into a `Buf`: the data object can only be consumed on
   the thread that owns it, so the bytes are collected here and handed to the
   feeder. false when the medium holds nothing. */
static bool medium_bits(const STGMEDIUM* medium, Buf* out)
{
    buf_init(out);

    if (medium->tymed == TYMED_HGLOBAL) {
        void* bits = GlobalLock(medium->hGlobal);
        if (bits) buf_append(out, bits, GlobalSize(medium->hGlobal));
        GlobalUnlock(medium->hGlobal);
    } else if (medium->tymed == TYMED_ISTREAM && medium->pstm) {
        IStream* stream = medium->pstm;
        while (buf_reserve(out, out->len + 65536)) {
            ULONG got = 0;
            HRESULT hr = stream->lpVtbl->Read(stream, out->data + out->len, 65536, &got);
            if (FAILED(hr) || got == 0) break;                       /* S_FALSE: the stream is at its end */
            out->len += got;
        }
    }

    return out->len > 0;
}

/* The thread that pushes one dropped file's bytes into its pipe: plain handles,
   no COM - the data object was already drained by the thread that owns it. */
static DWORD feed_thread(void* arg)
{
    DropFeed* feed = (DropFeed*)arg;
    app_assert(feed != NULL);

    HANDLE pipe = feed->_pipe;
    feed->_pipe = NULL;

    if (pipe != INVALID_HANDLE_VALUE) {
        if (ConnectNamedPipe(pipe, NULL) || GetLastError() == ERROR_PIPE_CONNECTED)
            feed->_written = pipe_write(pipe, feed->_bits.data, feed->_bits.len);
        gle_warnif(!CloseHandle(pipe));
    }

    buf_free(&feed->_bits);
    return 0;
}

/* End the feed of this target: the pipe is closed - which releases a feeder
   still waiting for a reader - and the thread is joined. */
static void feed_end(DropTarget* target)
{
    app_assert(target != NULL);

    if (target->_feed && target->_feed->_pipe) {
        HANDLE pipe = target->_feed->_pipe;
        target->_feed->_pipe = NULL;
        gle_warnif(!CloseHandle(pipe));
    }

    if (target->_feeder) {
        if (WaitForSingleObject(target->_feeder, 2000) == WAIT_TIMEOUT)
            util_set_error("the drop feeder did not finish in time");
        gle_warnif(!CloseHandle(target->_feeder));
        target->_feeder = NULL;
    }

    if (target->_feed) {
        buf_free(&target->_feed->_bits);       /* a no-op once the feeder has run */
        free(target->_feed);
        target->_feed = NULL;
    }
}

/* The pipe of a drop: the dropped file's own name, under a per-process pipe
   directory (pipe names may contain `\`). */
static char* pipe_name_of(const char* name)
{
    if (!name || !name[0]) return NULL;

    char* clean = heap_strdup(name);
    if (!clean) return NULL;
    sanitize_name(clean);

    char* path = heap_format("\\\\.\\pipe\\media-viewer-%lu\\%s",
                             (unsigned long)GetCurrentProcessId(), clean);
    free(clean);
    return path;
}

/* The fallback for a data object that names a file but gives no path: its
   contents are taken here - the data object belongs to this thread - and pushed
   through a named pipe whose path is returned, so nothing is written to disk.
   NULL when the object has nothing readable. */
static char* pipe_drop_path(DropTarget* target, IDataObject* data,
                            const DropItem* item, int index)
{
    app_assert(target != NULL);
    app_assert(data != NULL);
    feed_end(target);

    STGMEDIUM medium;
    if (!data_object_get(data, shell_format(CFSTR_FILECONTENTS), (LONG)index,
                         TYMED_ISTREAM | TYMED_HGLOBAL, &medium)) {
        char* why = win_error_text(GetLastError());
        util_set_error("the dropped file has no readable contents (%s)", why);
        free(why);
        return NULL;
    }

    Buf bits;
    if (!medium_bits(&medium, &bits)) {
        ReleaseStgMedium(&medium);
        util_set_error("the dropped file has no readable contents");
        return NULL;
    }
    ReleaseStgMedium(&medium);

    char* path = pipe_name_of(item->name);
    wchar_t* wide = path ? wide_from_utf8(path) : NULL;
    HANDLE pipe = wide ? CreateNamedPipeW(wide, PIPE_ACCESS_OUTBOUND,
                                          PIPE_TYPE_BYTE | PIPE_READMODE_BYTE,
                                          PIPE_UNLIMITED_INSTANCES, 65536, 0, INFINITE, NULL)
                       : INVALID_HANDLE_VALUE;
    free(wide);

    if (pipe == INVALID_HANDLE_VALUE) {
        char* why = win_error_text(GetLastError());
        util_set_error("the dropped file could not be piped (%s)", why);
        free(why);
        buf_free(&bits);
        free(path);
        return NULL;
    }

    DropFeed* feed = (DropFeed*)heap_alloc_zero(sizeof(DropFeed));
    if (!feed) {
        gle_warnif(!CloseHandle(pipe));
        buf_free(&bits);
        free(path);
        return NULL;
    }
    feed->_pipe = pipe;
    feed->_bits = bits;

    target->_feed   = feed;
    target->_feeder = CreateThread(NULL, 0, feed_thread, feed, 0, NULL);

    if (!target->_feeder) {
        feed_end(target);                      /* the pipe and the bytes go with the feed */
        free(path);
        return NULL;
    }
    return path;
}

/* ------------------------------------------------------- the IDropTarget methods */

static DropTarget* target_of(IDropTarget* iface) { return (DropTarget*)iface; }

static HRESULT STDMETHODCALLTYPE drop_query_interface(IDropTarget* iface, REFIID riid, void** out)
{
    app_assert(iface != NULL);
    app_assert(out != NULL);
    if (!riid) { *out = NULL; return E_INVALIDARG; }
    if (InlineIsEqualGUID(riid, &IID_IUnknown) || InlineIsEqualGUID(riid, &IID_IDropTarget)) {
        *out = iface;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE drop_add_ref(IDropTarget* iface)
{
    return (ULONG)(++target_of(iface)->_ref_count);
}

static ULONG STDMETHODCALLTYPE drop_release(IDropTarget* iface)
{
    DropTarget* t = target_of(iface);
    if (t->_ref_count > 0) --t->_ref_count;
    return (ULONG)t->_ref_count;
}

/* What a drag over this window may do: a file may be copied in, anything else
   cannot. */
static bool offers_a_file(IDataObject* data, CLIPFORMAT format)
{
    if (!format) return false;

    FORMATETC fmt;
    memset(&fmt, 0, sizeof(fmt));
    fmt.cfFormat = format;
    fmt.ptd      = NULL;
    fmt.tymed    = TYMED_HGLOBAL;
    fmt.lindex   = -1;
    fmt.dwAspect = DVASPECT_CONTENT;

    return data->lpVtbl->QueryGetData(data, &fmt) == S_OK;
}

static DWORD drop_effect(IDataObject* data)
{
    if (offers_a_file(data, (CLIPFORMAT)CF_HDROP) ||
        offers_a_file(data, shell_format(CFSTR_FILEDESCRIPTORW)))
        return DROPEFFECT_COPY;
    return DROPEFFECT_NONE;
}

static HRESULT STDMETHODCALLTYPE drop_drag_enter(IDropTarget* iface, IDataObject* data,
                                                DWORD key_state, POINTL pt, DWORD* effect)
{
    (void)key_state; (void)pt;
    app_assert(iface != NULL);
    app_assert(effect != NULL);

    DropTarget* target = target_of(iface);
    target->_effect = data ? drop_effect(data) : DROPEFFECT_NONE;
    *effect = target->_effect;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE drop_drag_over(IDropTarget* iface,
                                               DWORD key_state, POINTL pt, DWORD* effect)
{
    (void)key_state; (void)pt;
    app_assert(iface != NULL);
    app_assert(effect != NULL);
    *effect = target_of(iface)->_effect;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE drop_drag_leave(IDropTarget* iface)
{
    app_assert(iface != NULL);
    target_of(iface)->_effect = DROPEFFECT_NONE;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE drop_drop(IDropTarget* iface, IDataObject* data,
                                          DWORD key_state, POINTL pt, DWORD* effect)
{
    (void)key_state; (void)pt;
    app_assert(iface != NULL);
    app_assert(effect != NULL);

    DropTarget* target = target_of(iface);
    app_assert(target->_owner_window != NULL);

    *effect = DROPEFFECT_NONE;
    if (!data) return S_OK;

    /* The shell lists the dropped files with their real paths: that is the file
       the view order has to walk, so it is used as it is. */
    char* path = hdrop_path_of(data);
    if (path) {
        window_open_file(target->_owner_window, path);
        free(path);
        *effect = DROPEFFECT_COPY;
        return S_OK;
    }

    /* Without the shell list only the names and the bytes are available, so the
       contents are streamed through a named pipe of their own. */
    int count = 0;
    DropItem* items = data_object_items(data, &count);
    if (!items) return S_OK;

    int index = first_dropped_file(items, count);
    if (index >= 0) {
        path = pipe_drop_path(target, data, &items[index], index);
        if (path) {
            window_open_file(target->_owner_window, path);
            free(path);
            *effect = DROPEFFECT_COPY;
        }
    }
    drop_items_free(items, count);
    return S_OK;
}

static IDropTargetVtbl g_drop_vtable = {
    drop_query_interface,
    drop_add_ref,
    drop_release,
    drop_drag_enter,
    drop_drag_over,
    drop_drag_leave,
    drop_drop
};

/* ------------------------------------------------------------- init / fini */

bool drop_target_init(DropTarget* target, Window* window)
{
    app_assert(target != NULL);
    app_assert(window != NULL);

    memset(target, 0, sizeof(*target));
    target->_iface.lpVtbl  = &g_drop_vtable;
    target->_owner_window  = window;

    HWND hwnd = window_handle(window);
    if (!hwnd) { util_set_error("the window is gone: it cannot accept dropped files"); return false; }

    /* The shell sends WM_DROPFILES to windows registered this way. */
    DragAcceptFiles(hwnd, TRUE);

    HRESULT hr = RegisterDragDrop(hwnd, &target->_iface);
    if (FAILED(hr)) {
        char* why = win_error_text((DWORD)hr);
        util_set_error("the window could not be registered as a drop target (%s)", why);
        free(why);
        return false;
    }
    target->_registered = true;
    target->_ref_count  = 1;   /* RegisterDragDrop holds one reference */
    return true;
}

void drop_target_fini(DropTarget* target)
{
    app_assert(target != NULL);

    feed_end(target);                          /* the drop's pipe and its feeder go with the window */

    HWND hwnd = window_handle(target->_owner_window);
    if (target->_registered && hwnd)
        gle_warnif(FAILED(RevokeDragDrop(hwnd)));

    target->_registered = false;
    DBG_memset(target, sizeof(DropTarget));
}

/* --------------------------------------------------------- the shell's file list */

void drop_shell_files(Window* window, HDROP hdrop)
{
    app_assert(window != NULL);
    if (!hdrop) return;

    char* path = hdrop_first_file(hdrop);
    if (path) {
        window_open_file(window, path);
        free(path);
    }
    DragFinish(hdrop);
}

#ifndef WITHOUT_TESTS
IDropTarget* test_window_drop_target(Window* window)
{
    app_assert(window != NULL);
    DropTarget* target = window_drop_target(window);
    return target && target->_registered ? &target->_iface : NULL;
}
#endif // !WITHOUT_TESTS
