#include "../application_windows.h"
#include "../definc.h"

#include "test_phase2_shell.h"
#include "test_core.h"
#include "fixtures.h"

#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <ole2.h>
#include <oleidl.h>
#include <shlobj.h>

#include "../window.h"
#include "../render.h"
#include "../vieworder.h"
#include "../drop.h"
#include "../config.h"
#include "../util.h"
#include "../ui_bar.h"

/* --------------------------------------------------------------------------
   Drops: the window is a drop target for the shell (WM_DROPFILES) and for an
   OLE drag (IDropTarget). A dropped file replaces what is on screen the way a
   command-line file does. These tests build their own data object and hand it
   to the window's target.
   -------------------------------------------------------------------------- */
/* A one-file data object: a descriptor plus contents, as a block or a stream,
   or the shell's CF_HDROP list of real paths. */
typedef struct TestDropObject {
    IDataObject          _iface;          /* the COM interface: must be first */
    const wchar_t*       _name;           /* [const] name in the descriptor */
    DWORD                _attributes;     /* attributes the descriptor reports */
    const unsigned char* _contents;       /* [0..1] the file's bytes */
    size_t               _contents_size;
    bool                 _has_contents;   /* CFSTR_FILECONTENTS is answered */
    bool                 _as_stream;      /* contents come out as an IStream */
    const char*          _hdrop;          /* [0..1] [const] a CF_HDROP block */
    size_t               _hdrop_size;
    int                  _ref_count;
} TestDropObject;

/* An in-memory stream over the dropped bytes. */
typedef struct TestStream {
    IStream              _iface;
    const unsigned char* _data;
    size_t               _size;
    size_t               _pos;
    int                  _ref_count;
} TestStream;

static CLIPFORMAT format_of(const char* name)
{
    return (CLIPFORMAT)RegisterClipboardFormat(name);
}

/* ------------------------------------------------------------- the data object */

static HRESULT STDMETHODCALLTYPE object_query_interface(IDataObject* iface, REFIID riid, void** out)
{
    if (!out) return E_INVALIDARG;
    if (InlineIsEqualGUID(riid, &IID_IUnknown) || InlineIsEqualGUID(riid, &IID_IDataObject)) {
        *out = iface;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE object_add_ref(IDataObject* iface)
{
    return (ULONG)(++((TestDropObject*)iface)->_ref_count);
}

static ULONG STDMETHODCALLTYPE object_release(IDataObject* iface)
{
    TestDropObject* o = (TestDropObject*)iface;
    if (o->_ref_count > 0) --o->_ref_count;
    return (ULONG)o->_ref_count;
}

static bool object_has(CLIPFORMAT format, TestDropObject* o)
{
    if (format == format_of(CFSTR_FILEDESCRIPTORW)) return o->_name != NULL;
    if (format == format_of(CFSTR_FILECONTENTS))    return o->_has_contents;
    return format == (CLIPFORMAT)CF_HDROP && o->_hdrop != NULL;
}

static HRESULT STDMETHODCALLTYPE object_query_get_data(IDataObject* iface, FORMATETC* fmt)
{
    return object_has(fmt ? fmt->cfFormat : 0, (TestDropObject*)iface) ? S_OK : DV_E_FORMATETC;
}

/* Only Read is used: the target drains the stream, Release frees it. */
static HRESULT STDMETHODCALLTYPE stream_read(IStream* iface, void* buffer, ULONG want, ULONG* got)
{
    TestStream* s = (TestStream*)iface;
    if (!buffer || !got) return E_INVALIDARG;

    size_t available = s->_size > s->_pos ? s->_size - s->_pos : 0;
    size_t take = (size_t)want < available ? (size_t)want : available;
    memcpy(buffer, s->_data + s->_pos, take);
    s->_pos += take;
    *got = (ULONG)take;
    return take > 0 ? S_OK : S_FALSE;
}

static ULONG STDMETHODCALLTYPE stream_add_ref(IStream* iface)
{
    return (ULONG)(++((TestStream*)iface)->_ref_count);
}

static ULONG STDMETHODCALLTYPE stream_release(IStream* iface)
{
    TestStream* s = (TestStream*)iface;
    if (s->_ref_count > 0) --s->_ref_count;
    if (s->_ref_count == 0) free(s);
    return (ULONG)s->_ref_count;
}

static IStreamVtbl g_stream_vtable;   /* filled in below */

static HRESULT STDMETHODCALLTYPE object_get_data(IDataObject* iface, FORMATETC* fmt, STGMEDIUM* out)
{
    TestDropObject* o = (TestDropObject*)iface;
    if (!fmt || !out) return E_INVALIDARG;
    memset(out, 0, sizeof(*out));
    if (!object_has(fmt->cfFormat, o)) return DV_E_FORMATETC;

    if (fmt->cfFormat == (CLIPFORMAT)CF_HDROP) {
        HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, o->_hdrop_size);
        if (!h) return E_OUTOFMEMORY;

        char* block = (char*)GlobalLock(h);
        if (!block) { GlobalFree(h); return E_OUTOFMEMORY; }
        memcpy(block, o->_hdrop, o->_hdrop_size);
        GlobalUnlock(h);

        out->tymed   = TYMED_HGLOBAL;
        out->hGlobal = h;
        return S_OK;
    }

    if (fmt->cfFormat == format_of(CFSTR_FILEDESCRIPTORW)) {
        size_t size = sizeof(FILEGROUPDESCRIPTORW);
        HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, size);
        if (!h) return E_OUTOFMEMORY;

        FILEGROUPDESCRIPTORW* g = (FILEGROUPDESCRIPTORW*)GlobalLock(h);
        memset(g, 0, size);
        g->cItems = 1;
        g->fgd[0].dwFileAttributes = o->_attributes;
        wcsncpy(g->fgd[0].cFileName, o->_name, MAX_PATH - 1);
        GlobalUnlock(h);

        out->tymed   = TYMED_HGLOBAL;
        out->hGlobal = h;
        return S_OK;
    }

    if (o->_as_stream) {
        TestStream* s = (TestStream*)heap_alloc_zero(sizeof(TestStream));
        if (!s) return E_OUTOFMEMORY;
        s->_iface.lpVtbl = &g_stream_vtable;
        s->_data      = o->_contents;
        s->_size      = o->_contents_size;
        s->_ref_count = 1;

        out->tymed = TYMED_ISTREAM;
        out->pstm  = &s->_iface;
        return S_OK;
    }

    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, o->_contents_size ? o->_contents_size : 1);
    if (!h) return E_OUTOFMEMORY;
    void* bits = GlobalLock(h);
    if (o->_contents && o->_contents_size) memcpy(bits, o->_contents, o->_contents_size);
    GlobalUnlock(h);

    out->tymed   = TYMED_HGLOBAL;
    out->hGlobal = h;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE object_ignored(IDataObject* iface)
{
    (void)iface;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE object_get_data_here(IDataObject* iface, FORMATETC* fmt, STGMEDIUM* out)
{
    return object_get_data(iface, fmt, out);
}

static HRESULT STDMETHODCALLTYPE object_canonical(IDataObject* iface, FORMATETC* in, FORMATETC* out)
{
    (void)iface;
    if (out) *out = *in;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE object_set_data(IDataObject* iface, FORMATETC* fmt,
                                                STGMEDIUM* medium, BOOL release)
{
    (void)iface; (void)fmt; (void)medium; (void)release;
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE object_enum_formats(IDataObject* iface, DWORD direction,
                                                   IEnumFORMATETC** out)
{
    (void)iface; (void)direction;
    if (out) *out = NULL;
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE object_advise(IDataObject* iface, FORMATETC* fmt, DWORD effect,
                                             IAdviseSink* sink, DWORD* out)
{
    (void)iface; (void)fmt; (void)effect; (void)sink;
    if (out) *out = 0;
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE object_unadvise(IDataObject* iface, DWORD connection)
{
    (void)iface; (void)connection;
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE object_enum_advise(IDataObject* iface, IEnumSTATDATA** out)
{
    (void)iface;
    if (out) *out = NULL;
    return E_NOTIMPL;
}

static IDataObjectVtbl g_object_vtable = {
    object_query_interface,
    object_add_ref,
    object_release,
    object_get_data,
    object_get_data_here,
    object_query_get_data,
    object_canonical,
    object_set_data,
    object_enum_formats,
    object_advise,
    object_unadvise,
    object_enum_advise
};

static HRESULT STDMETHODCALLTYPE stream_query_interface(IStream* iface, REFIID riid, void** out)
{
    if (!out) return E_INVALIDARG;
    if (InlineIsEqualGUID(riid, &IID_IUnknown) || InlineIsEqualGUID(riid, &IID_IStream)) {
        *out = iface;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static HRESULT STDMETHODCALLTYPE stream_write(IStream* iface, const void* data, ULONG size, ULONG* out)
{
    (void)iface; (void)data; (void)size;
    if (out) *out = 0;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE stream_seek(IStream* iface, LARGE_INTEGER move, DWORD origin,
                                           ULARGE_INTEGER* out)
{
    TestStream* s = (TestStream*)iface;
    if (origin == 0 /* STREAM_SET */) s->_pos = (size_t)move.QuadPart;
    if (out) out->QuadPart = (unsigned long long)s->_pos;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE stream_set_size(IStream* iface, ULARGE_INTEGER size)
{
    (void)iface; (void)size;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE stream_copy_to(IStream* iface, IStream* target, ULARGE_INTEGER size,
                                               ULARGE_INTEGER* read, ULARGE_INTEGER* written)
{
    (void)iface; (void)target; (void)size;
    if (read) read->QuadPart = 0;
    if (written) written->QuadPart = 0;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE stream_commit(IStream* iface, DWORD flags)
{
    (void)iface; (void)flags;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE stream_revert(IStream* iface) { (void)iface; return S_OK; }

static HRESULT STDMETHODCALLTYPE stream_lock(IStream* iface, ULARGE_INTEGER offset,
                                            ULARGE_INTEGER size, DWORD type)
{
    (void)iface; (void)offset; (void)size; (void)type;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE stream_stat(IStream* iface, STATSTG* out, DWORD flags)
{
    TestStream* s = (TestStream*)iface;
    (void)flags;
    if (out) {
        memset(out, 0, sizeof(*out));
        out->cbSize.QuadPart = (unsigned long long)s->_size;
    }
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE stream_clone(IStream* iface, IStream** out)
{
    (void)iface;
    if (out) *out = NULL;
    return E_NOTIMPL;
}

static IStreamVtbl g_stream_vtable = {
    stream_query_interface,
    stream_add_ref,
    stream_release,
    stream_read,
    stream_write,
    stream_seek,
    stream_set_size,
    stream_copy_to,
    stream_commit,
    stream_revert,
    stream_lock,
    stream_lock,
    stream_stat,
    stream_clone
};

static TestDropObject make_drop_object(const wchar_t* name, DWORD attributes,
                                       const unsigned char* contents, size_t size,
                                       bool as_stream)
{
    TestDropObject o;
    memset(&o, 0, sizeof(o));
    o._iface.lpVtbl  = &g_object_vtable;
    o._name          = name;
    o._attributes    = attributes;
    o._contents      = contents;
    o._contents_size = size;
    o._has_contents  = contents != NULL;
    o._as_stream     = as_stream;
    return o;
}

/* A data object that only offers CF_HDROP: the shell's list of real paths. */
static TestDropObject make_hdrop_object(const char* block, size_t size)
{
    TestDropObject o;
    memset(&o, 0, sizeof(o));
    o._iface.lpVtbl  = &g_object_vtable;
    o._hdrop         = block;
    o._hdrop_size    = size;
    return o;
}

/* Drag the object onto the window and let go of it. */
static DWORD drop_on_window(Window* win, TestDropObject* obj)
{
    IDropTarget* target = test_window_drop_target(win);
    expect(target != NULL, "the window is not registered as a drop target");
    if (!target) return DROPEFFECT_NONE;

    POINTL pt = { 0, 0 };
    DWORD effect = DROPEFFECT_NONE;
    target->lpVtbl->DragEnter(target, &obj->_iface, MK_LBUTTON, pt, &effect);
    target->lpVtbl->DragOver(target, MK_LBUTTON, pt, &effect);
    target->lpVtbl->Drop(target, &obj->_iface, MK_LBUTTON, pt, &effect);
    return effect;
}

/* A CF_HDROP block: the header followed by `count` NUL-terminated wide names and
   a final empty name. Heap-allocated; `*out_size` is its length. */
static char* make_hdrop_block(const wchar_t* const* names, int count, size_t* out_size)
{
    size_t chars = 1;   /* the terminating empty name */
    for (int i = 0; i < count; ++i) chars += wcslen(names[i]) + 1;

    DROPFILES header;
    memset(&header, 0, sizeof(header));
    header.pFiles = (DWORD)sizeof(DROPFILES);
    header.pt.x   = 10;
    header.pt.y   = 10;
    header.fNC    = FALSE;
    header.fWide  = TRUE;

    size_t size = sizeof(header) + chars * sizeof(wchar_t);
    char* block = (char*)heap_alloc(size);
    if (!block) { *out_size = 0; return NULL; }

    memcpy(block, &header, sizeof(header));
    wchar_t* out = (wchar_t*)(block + header.pFiles);
    for (int i = 0; i < count; ++i) {
        size_t len = wcslen(names[i]);
        memcpy(out, names[i], len * sizeof(wchar_t));
        out[len] = 0;
        out += len + 1;
    }

    *out_size = size;
    return block;
}

/* A CF_HDROP block as a moveable global memory handle, for WM_DROPFILES. */
static HGLOBAL hdrop_handle(const wchar_t* const* names, int count)
{
    size_t size = 0;
    char* block = make_hdrop_block(names, count, &size);
    if (!block) return NULL;

    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, size);
    if (!h) { free(block); return NULL; }

    char* locked = (char*)GlobalLock(h);
    if (!locked) { GlobalFree(h); free(block); return NULL; }
    memcpy(locked, block, size);
    GlobalUnlock(h);

    free(block);
    return h;
}

static unsigned char* fixture_bytes(const char* name, size_t* out_size)
{
    char* path = fixture_path(name);
    size_t size = 0;
    char* data = heap_read_file(path, &size);
    free(path);
    *out_size = size;
    return (unsigned char*)data;
}

/* The pipe path a drop of `name` is opened as. */
static char* expected_pipe(const char* name)
{
    return heap_format("\\\\.\\pipe\\media-viewer-%lu\\%s",
                       (unsigned long)GetCurrentProcessId(), name);
}

/* The bytes the drop's feeder has pushed into the pipe. */
static size_t feed_written(Window* win)
{
    DropTarget* target = window_drop_target(win);
    return target && target->_feed ? target->_feed->_written : 0;
}

/* --------------------------------------------------------------- T2.19 */

/* An OLE drop shows the file: DROPEFFECT_COPY, its contents come through a named
   pipe under the dropped name, the title names it, and it is loaded. */
static void t2_19_ole_drop_shows_file(Window* win)
{
    test_real_windows();   /* the drop target is a real system registration */
    require_fixture_seed16_png();
    require_fixture_seed64_png();
    Frame* scene = test_scene(win, "seed16.png", 640, 480);
    if (!scene) return;
    test_frame_free(scene);

    size_t size = 0;
    unsigned char* bytes = fixture_bytes("seed64.png", &size);
    expect(bytes != NULL && size > 0, "the dropped file's bytes could not be read");

    TestDropObject obj = make_drop_object(L"dropped64.png", 0, bytes, size, false);
    DWORD effect = drop_on_window(win, &obj);
    expect(effect == DROPEFFECT_COPY, "the drop reported %u instead of DROPEFFECT_COPY", effect);

    ViewOrder* vo = window_view_order(win);
    expect(test_vo_wait_complete(vo, 1000), "the view order never settled after the drop");
    expect(test_render_wait_idle(window_render(win), 1000), "the dropped media never finished loading");

    const char* current = vo_current_path(vo);
    expect(current != NULL, "the view order has no current file after the drop");
    if (current) {
        char* pipe = expected_pipe("dropped64.png");
        expect(strcmp(current, pipe) == 0,
               "the dropped file was opened as '%s', expected the pipe '%s'", current, pipe);
        free(pipe);

        expect(feed_written(win) == size, "the pipe fed %lu of the %lu dropped bytes",
               (unsigned long)feed_written(win), (unsigned long)size);
    }

    char* title = test_window_title(win);
    char* pipe = expected_pipe("dropped64.png");
    expect(title && strcmp(title, path_basename(pipe)) == 0,
           "the title bar reads '%s' after a drop", title ? title : "");
    free(pipe);
    free(title);

    free(bytes);
}

/* --------------------------------------------------------------- T2.20 */

/* The drop re-initializes the view order: a seeded order of three is replaced by
   the dropped file, the cursor starts at it, the window keeps its size and bar. */
static void t2_20_drop_reinitializes_view_order(Window* win)
{
    test_real_windows();
    require_fixture_seed16_png();
    require_fixture_seed64_png();
    require_fixture_seed8_png();
    Config* cfg = window_config(win);
    /* The bar rule hides the band for a still image; the shell itself is what a
       drop must keep. */
    config_set(cfg, "control-bar-visibility", "always");

    Frame* scene = test_scene(win, "seed16.png", 640, 480);
    if (!scene) return;
    test_frame_free(scene);

    char* first  = fixture_path("seed64.png");
    char* second = fixture_path("seed8.png");
    char* third  = fixture_path("seed16.png");
    const char* order[3] = { first, second, third };
    vo_seed(window_view_order(win), order, 3, second);

    expect(vo_count(window_view_order(win)) == 3, "the seeded order holds %d entries",
           vo_count(window_view_order(win)));
    expect(vo_index(window_view_order(win)) == 1, "the seeded cursor is at %d",
           vo_index(window_view_order(win)));

    size_t size = 0;
    unsigned char* bytes = fixture_bytes("seed8.png", &size);
    expect(bytes != NULL && size > 0, "the dropped file's bytes could not be read");

    TestDropObject obj = make_drop_object(L"dropped8.png", 0, bytes, size, false);
    drop_on_window(win, &obj);

    ViewOrder* vo = window_view_order(win);
    expect(test_vo_wait_resolved(vo, 0, 1000), "the dropped file is not resolved in the order");
    expect(vo_index(vo) == 0, "the cursor is at %d after the drop", vo_index(vo));
    char* pipe = expected_pipe("dropped8.png");
    expect(vo_current_path(vo) != NULL && strcmp(vo_current_path(vo), pipe) == 0,
           "the order points at '%s' after the drop, expected '%s'",
           vo_current_path(vo) ? vo_current_path(vo) : "", pipe);
    free(pipe);

    int cw = 0, ch = 0;
    window_get_client_size(win, &cw, &ch);
    expect(cw > 0 && ch > 0, "the window lost its client size during the drop");
    expect(ui_bar_is_visible(window_bar(win)), "the control bar vanished with the drop");

    free(first); free(second); free(third);
    free(bytes);
}

/* --------------------------------------------------------------- T2.21 */

/* Contents handed over as a stream reach the pipe byte for byte. */
static void t2_21_drop_contents_as_stream(Window* win)
{
    test_real_windows();
    require_fixture_seed16_png();
    Frame* scene = test_scene(win, "seed16.png", 640, 480);
    if (!scene) return;
    test_frame_free(scene);

    size_t size = 0;
    unsigned char* bytes = fixture_bytes("seed16.png", &size);
    expect(bytes != NULL && size > 0, "the dropped file's bytes could not be read");

    TestDropObject obj = make_drop_object(L"stream16.png", 0, bytes, size, true);
    DWORD effect = drop_on_window(win, &obj);
    expect(effect == DROPEFFECT_COPY, "the streamed drop reported %u", effect);

    expect(test_vo_wait_complete(window_view_order(win), 1000), "the view order never settled after the streamed drop");
    expect(test_render_wait_idle(window_render(win), 1000), "the streamed media never finished loading");

    const char* current = vo_current_path(window_view_order(win));
    char* pipe = expected_pipe("stream16.png");
    expect(current != NULL && strcmp(current, pipe) == 0,
           "the stream was piped as '%s', expected '%s'", current ? current : "", pipe);
    free(pipe);

    expect(feed_written(win) == size, "the pipe fed %lu of the %lu bytes",
           (unsigned long)feed_written(win), (unsigned long)size);

    free(bytes);
}

/* --------------------------------------------------------------- T2.22 */

/* A dropped directory changes nothing on screen. */
static void t2_22_dropped_directory_is_ignored(Window* win)
{
    test_real_windows();
    require_fixture_seed64_png();
    Frame* before = test_scene(win, "seed64.png", 640, 480);
    if (!before) return;

    int composites = test_render_composite_count(window_render(win));
    int entries    = vo_count(window_view_order(win));

    TestDropObject obj = make_drop_object(L"a-directory", FILE_ATTRIBUTE_DIRECTORY, NULL, 0, false);
    DWORD effect = drop_on_window(win, &obj);
    expect(effect == DROPEFFECT_NONE, "a dropped directory reported %u", effect);

    expect(vo_count(window_view_order(win)) == entries,
           "the order went from %d entries to %d on a directory drop", entries,
           vo_count(window_view_order(win)));
    expect(test_render_composite_count(window_render(win)) == composites,
           "the screen was rebuilt for a refused drop");

    test_frame_free(before);
}

/* --------------------------------------------------------------- T2.23 */

/* A descriptor without contents leaves the window alone. */
static void t2_23_drop_without_contents(Window* win)
{
    test_real_windows();
    require_fixture_empty_png();
    require_fixture_seed16_png();
    Frame* before = test_scene(win, "seed16.png", 640, 480);
    if (!before) return;

    int composites = test_render_composite_count(window_render(win));

    TestDropObject obj = make_drop_object(L"empty.png", 0, NULL, 0, false);
    DWORD effect = drop_on_window(win, &obj);
    expect(effect == DROPEFFECT_NONE, "a file without contents reported %u", effect);
    expect(test_render_composite_count(window_render(win)) == composites,
           "the screen changed for a drop that carried nothing");

    test_frame_free(before);
}

/* --------------------------------------------------------------- T2.24 */

/* The shell route: WM_DROPFILES with a CF_HDROP block opens the first entry that
   is a file; a directory listed first is skipped. */
static void t2_24_shell_drop_files(Window* win)
{
    test_real_windows();
    require_fixture_seed16_png();
    require_fixture_seed8_png();
    Frame* scene = test_scene(win, "seed16.png", 640, 480);
    if (!scene) return;
    test_frame_free(scene);

    char* temp     = heap_temp_path();
    char* dir_name = heap_format("media-viewer-dropdir-%lu", (unsigned long)GetCurrentThreadId());
    char* dir_path = heap_join_path(temp, dir_name);
    free(dir_name);
    char* seed     = fixture_path("seed8.png");
    char* copy     = heap_join_path(dir_path, "shell-drop.png");

    wchar_t* dir_w  = wide_from_utf8(dir_path);
    wchar_t* seed_w = wide_from_utf8(seed);
    wchar_t* copy_w = wide_from_utf8(copy);

    gle_warnif(!CreateDirectoryW(dir_w, NULL));
    expect(CopyFileW(seed_w, copy_w, FALSE), "the dropped file could not be copied");

    const wchar_t* listed[2] = { dir_w, copy_w };
    HGLOBAL h = hdrop_handle(listed, 2);
    expect(h != NULL, "the CF_HDROP block could not be built");

    app_SendMessageW(test_app(), window_handle(win), WM_DROPFILES, (WPARAM)(HDROP)h, 0);

    ViewOrder* vo = window_view_order(win);
    expect(test_vo_wait_complete(vo, 1000), "the view order never settled after the shell drop");
    expect(test_render_wait_idle(window_render(win), 1000), "the shell drop never finished loading");

    const char* current = vo_current_path(vo);
    expect(current && _stricmp(path_basename(current), "shell-drop.png") == 0,
           "the shell drop opened '%s'", current ? current : "");

    /* The dropped file is on screen: the display area carries it. */
    MediaRect area = test_display_rect(win);
    expect(area.dw > 0 && area.dh > 0, "the dropped file shows as a %dx%d area",
           area.dw, area.dh);
    expect(test_render_composite_count(window_render(win)) > 0,
           "the shell drop did not redraw the window");

    gle_warnif(!DeleteFileW(copy_w));
    gle_warnif(!RemoveDirectoryW(dir_w));

    free(seed);
    free(copy);
    free(dir_path);
    free(temp);
    free(dir_w);
    free(seed_w);
    free(copy_w);
}

/* --------------------------------------------------------------- T2.25 */

/* An OLE drop that carries the shell's CF_HDROP list opens the file under its
   original path: nothing is staged, the directory listed first is skipped. */
static void t2_25_ole_hdrop_keeps_original_path(Window* win)
{
    test_real_windows();
    require_fixture_seed16_png();
    require_fixture_seed64_png();
    Frame* scene = test_scene(win, "seed16.png", 640, 480);
    if (!scene) return;
    test_frame_free(scene);

    char* media_dir = fixture_path("");          /* the folder the fixtures live in */
    char* file      = fixture_path("seed64.png");

    wchar_t* dir_w  = wide_from_utf8(media_dir);
    wchar_t* file_w = wide_from_utf8(file);
    expect(dir_w && file_w, "the fixture paths could not be widened");

    const wchar_t* listed[2] = { dir_w, file_w };
    size_t size = 0;
    char* block = make_hdrop_block(listed, 2, &size);
    expect(block != NULL, "the CF_HDROP block could not be built");

    TestDropObject obj = make_hdrop_object(block, size);
    DWORD effect = drop_on_window(win, &obj);
    expect(effect == DROPEFFECT_COPY, "the drop reported %u instead of DROPEFFECT_COPY", effect);

    expect(test_render_wait_idle(window_render(win), 1000), "the dropped media never finished loading");

    /* The walk the drop starts clears the seeded list before the Explorer entries
       arrive: the order is read once that walk has closed. */
    expect(test_vo_wait_complete(window_view_order(win), 2000), "the dropped order never closed");

    const char* current = vo_current_path(window_view_order(win));
    expect(current != NULL && strcmp(current, file) == 0,
           "the dropped file was opened as '%s' instead of '%s'",
           current ? current : "", file);
    char* title = test_window_title(win);
    expect(title != NULL && strcmp(title, "seed64.png") == 0,
           "the title bar shows '%s'", title ? title : "");
    free(title);

    /* The order walks the folder the file came from, not a staging folder. */
    char* temp = heap_temp_path();
    expect(current != NULL && temp != NULL && strstr(current, temp) == NULL,
           "the dropped file was staged in the temp directory");
    expect(test_vo_wait_resolved(window_view_order(win), 0, 2000), "the dropped file is not resolved in the order");
    expect(vo_index(window_view_order(win)) == 0, "the order's cursor is at %d",
           vo_index(window_view_order(win)));

    free(media_dir);
    free(file);
    free(block);
    free(dir_w);
    free(file_w);
    free(temp);
}

/* --------------------------------------------------------------- T2.26 */

/* The DropTarget owns the feeder: a second drop ends the first feed and holds
   exactly one of its own. */
static void t2_26_second_drop_replaces_the_feed(Window* win)
{
    test_real_windows();
    require_fixture_seed16_png();
    require_fixture_seed64_png();
    require_fixture_seed8_png();
    Frame* scene = test_scene(win, "seed16.png", 640, 480);
    if (!scene) return;
    test_frame_free(scene);

    size_t first_size = 0;
    unsigned char* first_bytes = fixture_bytes("seed8.png", &first_size);
    size_t second_size = 0;
    unsigned char* second_bytes = fixture_bytes("seed64.png", &second_size);
    expect(first_bytes && second_bytes, "the fixtures could not be read");

    DropTarget* target = window_drop_target(win);

    TestDropObject first = make_drop_object(L"first.png", 0, first_bytes, first_size, false);
    drop_on_window(win, &first);
    expect(test_render_wait_idle(window_render(win), 1000), "the first pipe never finished loading");
    expect(feed_written(win) == first_size, "the first pipe fed %lu of %lu bytes",
           (unsigned long)feed_written(win), (unsigned long)first_size);

    TestDropObject second = make_drop_object(L"second.png", 0, second_bytes, second_size, false);
    drop_on_window(win, &second);
    expect(test_render_wait_idle(window_render(win), 1000), "the second pipe never finished loading");

    expect(target->_feed != NULL, "the second drop left no feed");
    expect(target->_feed->_pipe == NULL, "the second drop's pipe is still held by its feeder");
    expect(target->_feed->_written == second_size, "the second pipe fed %lu of %lu bytes",
           (unsigned long)target->_feed->_written, (unsigned long)second_size);

    char* pipe = expected_pipe("second.png");
    const char* current = vo_current_path(window_view_order(win));
    expect(current != NULL && strcmp(current, pipe) == 0,
           "the order points at '%s', expected '%s'", current ? current : "", pipe);
    free(pipe);

    free(first_bytes);
    free(second_bytes);
}

const Test phase2_drop_tests[] = {
    INTEGRATION_TEST("T2.19", "an OLE drop shows the dropped file",        t2_19_ole_drop_shows_file),
    INTEGRATION_TEST("T2.20", "a drop re-initializes the view order",      t2_20_drop_reinitializes_view_order),
    INTEGRATION_TEST("T2.21", "drop contents delivered as a stream",       t2_21_drop_contents_as_stream),
    INTEGRATION_TEST("T2.22", "a dropped directory is ignored",            t2_22_dropped_directory_is_ignored),
    INTEGRATION_TEST("T2.23", "a drop without contents changes nothing",   t2_23_drop_without_contents),
    INTEGRATION_TEST("T2.24", "WM_DROPFILES opens the first dropped file", t2_24_shell_drop_files),
    INTEGRATION_TEST("T2.25", "an OLE CF_HDROP drop keeps the original path", t2_25_ole_hdrop_keeps_original_path),
    INTEGRATION_TEST("T2.26", "a second drop replaces the pipe feed",        t2_26_second_drop_replaces_the_feed),
    TEST_TABLE_END
};
