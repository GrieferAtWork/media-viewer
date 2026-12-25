#include "definc.h"
#include "mock_windows.h"

#include <commctrl.h>
#include <psapi.h>
#include <string.h>

#include "pixel.h"         /* pixel_bgra */
#include "util.h"          /* heap_alloc, heap_alloc_zero, DBG_memset */
#include "test_context.h"  /* the app of the test a thread is running */
#include "application_windows.h" /* mainthread_try_getapp */

#ifndef WITHOUT_TESTS

/* --------------------------------------------------------------------------
   A fake window: everything about a real one this app can observe - geometry,
   style, title, children, messages and a client-area pixel buffer. Handles are
   1-based indices into the app's table, so a handle the table does not know is
   never taken for a fake one: a real HWND is a pointer, never a small number.
   doc/win-wrappers.md.
   -------------------------------------------------------------------------- */

typedef struct MockMsg {
    struct MockMsg* next;
    HWND   hwnd;
    UINT   message;
    WPARAM wParam;
    LPARAM lParam;
} MockMsg;

struct MockWindow {
    Application* app;         /* [1..1] [const] the app whose table holds it */
    HWND        self;         /* [const] its own handle */
    HWND        parent;       /* [0..1] the window it sits on: NULL for a top-level one */
    HWND        first_child;  /* [0..1] [0..1] its children, topmost first */
    HWND        prev, next;   /* [0..1] siblings, in z-order */

    DWORD       style, exstyle;   /* WS_* and WS_EX_* bits */
    WNDPROC     proc;             /* [1..1] the message procedure in use */
    LONG_PTR    userdata;         /* GWLP_USERDATA */
    UINT        id;               /* GWL_ID: the hMenu handed at creation */
    wchar_t*    title;            /* [0..1] [owned] the window text */
    wchar_t*    cls;              /* [0..1] [owned] the class it was created from */
    HBRUSH      background;       /* [0..1] the class background brush, owned by the system */
    HFONT       font;             /* [0..1] the font WM_SETFONT handed it */
    HICON       icon_small;       /* [0..1] the icons WM_SETICON handed it */
    HICON       icon_big;

    int x, y, w, h;               /* outer rect: screen coordinates for a top-level window,
                                   a spot inside the parent's client area for a child */
    int frame, caption;           /* non-client border thickness and caption height */
    int pw, ph;                   /* [valid_if(pixels)] size of the client buffer */

    pixel_bgra* pixels;           /* [0..1] [owned] the client area, top-down BGRA */
    HDC         dc;               /* [0..1] memory DC bound to `dib` */
    HBITMAP     dib;              /* [0..1] [owned] the bitmap `pixels` points into */

    bool        paint;            /* a WM_PAINT is owed */
    RECT        paint_rect;       /* the part of the client area that needs it */

    bool        enabled;          /* the WS_DISABLED bit, mirrored */
    bool        iconic;           /* minimized */
    bool        maximized;

    int         check;            /* BST_CHECKED / BST_UNCHECKED of a checkbox */
    int         sel_start, sel_end; /* an edit control's selection: caret when empty */
    int         lo, hi, pos;      /* track bar and spin button: range and thumb */
    int         line, page;       /* track bar line and page steps */
    bool        dragging;         /* the pointer is holding a track bar thumb */
    wchar_t**   items;            /* [1..1] [owned] [0..item_count] [owned] combo box strings */
    int         item_count;
    int         item_sel;
    HWND        buddy;            /* [0..1] a spin button's buddy */

    SCROLLINFO  scroll[2];        /* [SBI_HORZ], [SBI_VERT] */
};

struct MockWindows {
    CRITICAL_SECTION lock;        /* guards every field below; reentrant, so a mock call
                                    that reaches another mock call is safe */
    MockWindow** windows;         /* [1..1] [owned] [0..count] [owned]: handle = index + 1 */
    size_t       count, space;
    MockMsg*     head, *tail;     /* [0..1] [owned] posted messages, oldest first */
    HWND         focus;           /* [0..1] the window holding the keyboard */
    HWND         capture;         /* [0..1] the window owning the pointer */
    bool         quit;            /* a WM_QUIT is waiting */
    size_t       created, freed;  /* [dbg] mock window bookkeeping */
    size_t       queued, dequeued, released; /* [dbg] message bookkeeping */
};

/* Every mock_* entry point below takes this lock for its whole duration; the
   static helpers assume it is already held. */

/* -------------------------------------------------------------- the table */

static MockWindow* mock_at(MockWindows* table, HWND hwnd)
{
    uintptr_t index = (uintptr_t)hwnd;
    if (!table || index == 0 || index > table->count) return NULL;
    return table->windows[index - 1];
}

/* The app's table, built on first use. Two threads can build one at the same
   time: the one whose table is installed stays, the other frees its own. The
   lock lives inside the table, so it exists before any call can take it. */
static MockWindows* mock_table(Application* app)
{
    app_assert(app != NULL);
    MockWindows* table = (MockWindows*)app->mock;
    if (table) return table;

    MockWindows* fresh = (MockWindows*)heap_alloc_zero(sizeof(MockWindows));
    if (!fresh) { SetLastError(ERROR_OUTOFMEMORY); return NULL; }
    InitializeCriticalSection(&fresh->lock);

    MockWindows* installed = (MockWindows*)InterlockedCompareExchangePointer(&app->mock, fresh, NULL);
    if (installed) {                 /* another thread got there first */
        DeleteCriticalSection(&fresh->lock);
        free(fresh);
        SetLastError(ERROR_SUCCESS);
        return installed;
    }
    SetLastError(ERROR_SUCCESS);
    return fresh;
}

/* The fake window a handle stands for: NULL when this app's table has no entry
   for it (a handle of 0, or one of a window that is gone). No table is built
   here: an app that has not created a window yet has no fake one either. */
MockWindow* mock_window_of(Application* app, HWND hwnd)
{
    app_assert(app != NULL);
    MockWindows* table = (MockWindows*)app->mock;
    if (!table) { SetLastError(ERROR_INVALID_HANDLE); return NULL; }

    EnterCriticalSection(&table->lock);
    MockWindow* m = mock_at(table, hwnd);
    LeaveCriticalSection(&table->lock);

    SetLastError(m ? ERROR_SUCCESS : ERROR_INVALID_HANDLE);
    return m;
}

static LRESULT mock_defproc(Application* app, HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
static LRESULT CALLBACK mock_stock_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
static LRESULT mock_deliver(MockWindow* m, UINT msg, WPARAM wp, LPARAM lp);
static BOOL mock_destroy(MockWindows* table, MockWindow* m);

/* A window class belongs to this app when its procedure lives in the exe image;
   stock control procedures live in system modules and are never called with a
   fake handle. */
static bool mock_proc_is_mine(WNDPROC proc)
{
    MODULEINFO info;
    if (!GetModuleInformation(GetCurrentProcess(), GetModuleHandleW(NULL), &info, sizeof(info)))
        return false;
    uintptr_t lo = (uintptr_t)info.lpBaseOfDll;
    uintptr_t hi = lo + info.SizeOfImage;
    return (uintptr_t)proc >= lo && (uintptr_t)proc < hi;
}

static WNDPROC mock_class_proc(LPCWSTR cls)
{
    WNDCLASSEXW wc;
    if (cls && GetClassInfoExW(GetModuleHandleW(NULL), cls, &wc) && mock_proc_is_mine(wc.lpfnWndProc))
        return wc.lpfnWndProc;
    return mock_stock_proc;
}

static wchar_t* wide_copy(LPCWSTR text)
{
    if (!text) return NULL;
    size_t len = wcslen(text);
    wchar_t* out = (wchar_t*)heap_alloc((len + 1) * sizeof(wchar_t));
    if (!out) { SetLastError(ERROR_OUTOFMEMORY); return NULL; }
    memcpy(out, text, (len + 1) * sizeof(wchar_t));
    return out;
}

/* -------------------------------------------------------------- geometry */

int mock_client_width(const MockWindow* m)  { return m->w - 2 * m->frame; }
int mock_client_height(const MockWindow* m) { return m->h - m->caption - 2 * m->frame; }

/* The thumb of a track bar: one sixth of the track, at least one pixel. */
static int mock_thumb_width(const MockWindow* m)
{
    int thumb = mock_client_width(m) / 6;
    return thumb < 1 ? 1 : thumb;
}

/* The rect the thumb occupies: it travels over the client width minus its own. */
static RECT mock_thumb_rect(const MockWindow* m)
{
    int thumb = mock_thumb_width(m);
    int span  = mock_client_width(m) - thumb;
    int left  = (m->hi > m->lo && span > 0)
                ? (int)((long long)(m->pos - m->lo) * span / (m->hi - m->lo)) : 0;
    return (RECT){ left, 0, left + thumb, mock_client_height(m) };
}

/* The position whose thumb centre sits under a client x coordinate. */
static int mock_thumb_pos(const MockWindow* m, int px)
{
    int span = mock_client_width(m) - mock_thumb_width(m);
    if (span <= 0 || m->hi <= m->lo) return m->lo;
    int pos = m->lo + (int)((long long)(px - mock_thumb_width(m) / 2) * (m->hi - m->lo) / span);
    if (pos < m->lo) pos = m->lo;
    if (pos > m->hi) pos = m->hi;
    return pos;
}

static void mock_invalidate(MockWindow* m, CONST RECT* rect);

/* The top-left pixel of a window's client area, in screen coordinates. */
static void mock_client_origin(MockWindow* m, int* x, int* y)
{
    if (!m->parent) {
        *x = m->x + m->frame;
        *y = m->y + m->frame + m->caption;
        return;
    }
    MockWindow* p = mock_at(m->app->mock, m->parent);
    if (!p) { *x = m->x; *y = m->y; return; }
    mock_client_origin(p, x, y);
    *x += m->x;
    *y += m->y;
}

static void mock_outer_rect(MockWindow* m, RECT* out)
{
    int ox = m->x, oy = m->y;
    if (m->parent) {
        int px, py;
        mock_client_origin(mock_at(m->app->mock, m->parent), &px, &py);
        ox += px; oy += py;
    }
    out->left   = ox;
    out->top    = oy;
    out->right  = ox + m->w;
    out->bottom = oy + m->h;
}

/* The border a style asks for. The app measures the non-client area instead of
   assuming it, so only the difference between outer and client size matters. */
static void mock_measure_frame(MockWindow* m)
{
    if (m->style & WS_CHILD) { m->frame = 0; m->caption = 0; return; }
    m->frame   = (m->style & WS_THICKFRAME) ? 4 : ((m->style & WS_BORDER) ? 1 : 0);
    m->caption = (m->style & WS_CAPTION) ? 31 : 0;
}

/* The non-client area cannot eat the whole window: a top-level window keeps at
   least one client pixel, as the system's smallest window does. */
static void mock_clamp_size(MockWindow* m)
{
    if (m->style & WS_CHILD) return;
    int min_w = GetSystemMetrics(SM_CXMIN);
    int min_h = GetSystemMetrics(SM_CYMIN);
    if (m->w < min_w) m->w = min_w;
    if (m->h < min_h) m->h = min_h;
    if (m->w < 2 * m->frame + 1) m->w = 2 * m->frame + 1;
    if (m->h < m->caption + 2 * m->frame + 1) m->h = m->caption + 2 * m->frame + 1;
}

static void mock_invalidate(MockWindow* m, CONST RECT* rect)
{
    int cw = mock_client_width(m), ch = mock_client_height(m);
    if (cw <= 0 || ch <= 0) return;

    RECT r = { 0, 0, cw, ch };
    if (rect) {
        r = *rect;
        if (r.left   < 0) r.left   = 0;
        if (r.top    < 0) r.top    = 0;
        if (r.right  > cw) r.right = cw;
        if (r.bottom > ch) r.bottom = ch;
        if (r.right <= r.left || r.bottom <= r.top) return;
    }
    if (!m->paint) { m->paint_rect = r; m->paint = true; return; }
    if (r.left   < m->paint_rect.left)   m->paint_rect.left   = r.left;
    if (r.top    < m->paint_rect.top)    m->paint_rect.top    = r.top;
    if (r.right  > m->paint_rect.right)  m->paint_rect.right  = r.right;
    if (r.bottom > m->paint_rect.bottom) m->paint_rect.bottom = r.bottom;
}

/* The client-area pixel buffer, rebuilt whenever the client size changes. */
static void mock_rebuffer(MockWindow* m)
{
    int cw = mock_client_width(m), ch = mock_client_height(m);
    if (m->dib && m->pw == cw && m->ph == ch) return;

    if (m->dib) { gle_warnif(!DeleteObject(m->dib)); m->dib = NULL; }
    if (m->dc)  { gle_warnif(!DeleteDC(m->dc));     m->dc  = NULL; }
    m->pixels = NULL;
    m->pw = m->ph = 0;
    if (cw <= 0 || ch <= 0) return;

    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = cw;
    bmi.bmiHeader.biHeight      = -ch;              /* top-down */
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = NULL;
    HDC  dc    = CreateCompatibleDC(NULL);
    if (!dc) return;
    HBITMAP bmp = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!bmp || !bits) {
        gle_warnif(!DeleteDC(dc));
        if (bmp) gle_warnif(!DeleteObject(bmp));
        return;
    }
    gle_warnif(SelectObject(dc, bmp) == HGDI_ERROR);

    m->dc     = dc;
    m->dib    = bmp;
    m->pixels = (pixel_bgra*)bits;
    m->pw     = cw;
    m->ph     = ch;
    mock_invalidate(m, NULL);
}

/* Children stand topmost first; `after` is the sibling to slide in front of
   (NULL: on top of all of them). */
static void mock_reorder(MockWindows* table, MockWindow* m, HWND after)
{
    MockWindow* own = m->parent ? mock_at(table, m->parent) : NULL;
    MockWindow* up  = m->prev  ? mock_at(table, m->prev)  : NULL;
    MockWindow* nxt = m->next  ? mock_at(table, m->next)  : NULL;
    if (up)  up->next  = m->next;
    if (nxt) nxt->prev = m->prev;
    if (own && own->first_child == m->self) own->first_child = m->next;
    m->prev = m->next = NULL;

    if (!own) return;

    if (after == HWND_BOTTOM) {
        HWND last = own->first_child;                       /* the lowest child */
        while (last && mock_at(table, last)->next) last = mock_at(table, last)->next;
        if (last) {
            MockWindow* low = mock_at(table, last);
            low->next = m->self;
            m->prev   = low->self;
            return;
        }
        own->first_child = m->self;
        return;
    }

    m->next = own->first_child;
    if (m->next) mock_at(table, m->next)->prev = m->self;
    own->first_child = m->self;
}

/* -------------------------------------------------------------- messages */

static void mock_queue(MockWindows* table, HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    MockMsg* node = (MockMsg*)heap_alloc_zero(sizeof(MockMsg));
    if (!node) { SetLastError(ERROR_OUTOFMEMORY); return; }
    table->queued++;
    node->hwnd    = hwnd;
    node->message = msg;
    node->wParam  = wp;
    node->lParam  = lp;

    if (table->tail) table->tail->next = node;
    else             table->head = node;
    table->tail = node;
}

/* A control's notification reaches its parent window the way the system sends it:
   synchronously, so the parent's state is updated before the call that caused the
   notification returns. */
static void mock_notify(MockWindows* table, const MockWindow* m, UINT msg, WPARAM wp, LPARAM lp)
{
    MockWindow* parent = m->parent ? mock_at(table, m->parent) : NULL;
    if (parent) mock_deliver(parent, msg, wp, lp);
}

static bool mock_descendant(MockWindows* table, HWND parent, HWND child)
{
    for (HWND cur = child; cur; ) {
        MockWindow* m = mock_at(table, cur);
        if (!m) return false;
        if (m->parent == parent) return true;
        cur = m->parent;
    }
    return false;
}

static bool mock_match(MockWindows* table, const MockMsg* node, HWND hwnd, UINT lo, UINT hi)
{
    if (hwnd && node->hwnd != hwnd && !mock_descendant(table, hwnd, node->hwnd)) return false;
    if (lo == 0 && hi == 0) return true;
    return node->message >= lo && node->message <= hi;
}

/* A window is displayed only when it and every window it sits on are visible;
   only a displayed one has an update region. */
static bool mock_displayed(MockWindows* table, const MockWindow* m)
{
    for (const MockWindow* cur = m; cur; ) {
        if (!(cur->style & WS_VISIBLE)) return false;
        cur = cur->parent ? mock_at(table, cur->parent) : NULL;
    }
    return true;
}

/* The next message of the queue, paint requests included. false when nothing is
   waiting: a mock queue never blocks. */
static bool mock_next(MockWindows* table, MSG* out, HWND hwnd, UINT lo, UINT hi, bool remove)
{
    MockMsg* prev = NULL;
    MockMsg* node = table->head;
    while (node) {
        if (mock_match(table, node, hwnd, lo, hi)) {
            out->hwnd    = node->hwnd;
            out->message = node->message;
            out->wParam  = node->wParam;
            out->lParam  = node->lParam;
            if (remove) {
                if (prev) prev->next = node->next;
                else      table->head = node->next;
                if (!node->next) table->tail = prev;
                table->dequeued++;
                free(node);
            }
            if (out->message == WM_QUIT) table->quit = false;
            return true;
        }
        prev = node;
        node = node->next;
    }

    /* The system generates paint requests instead of having them posted: only a
       visible window has an update region, so an invisible one owes nothing. */
    for (size_t i = 0; i < table->count; ++i) {
        MockWindow* m = table->windows[i];
        if (!m || !m->paint) continue;
        if (!mock_displayed(table, m)) continue;
        if (hwnd && m->self != hwnd && !mock_descendant(table, hwnd, m->self)) continue;
        out->hwnd    = m->self;
        out->message = WM_PAINT;
        out->wParam  = 0;
        out->lParam  = 0;
        if (remove) m->paint = false;
        return true;
    }

    if (table->quit) {
        table->quit = false;
        out->hwnd    = NULL;
        out->message = WM_QUIT;
        out->wParam  = 0;
        out->lParam  = 0;
        return true;
    }

    SetLastError(ERROR_SUCCESS);
    return false;
}

/* A stock control has no procedure of its own: its messages run through the
   mock system's default procedure, which needs the app. */
static LRESULT mock_deliver(MockWindow* m, UINT msg, WPARAM wp, LPARAM lp)
{
    return m->proc(m->self, msg, wp, lp);
}

/* The window procedure of every mock window: the message reaches it without the
   app, which the main thread's test context supplies. */
static LRESULT CALLBACK mock_stock_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    return mock_defproc(mainthread_try_getapp(), hwnd, msg, wp, lp);
}

/* The answers the system itself gives to messages a window does not handle,
   stock controls included. */
static LRESULT mock_defproc(Application* app, HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    MockWindow* m = mock_window_of(app, hwnd);
    if (!m) return 0;
    MockWindows* table = m->app->mock;

    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps;
            mock_BeginPaint(m->app, m->self, &ps);
            if ((m->style & BS_OWNERDRAW) && m->parent) {
                MockWindow* owner = mock_at(table, m->parent);
                if (owner) {
                    DRAWITEMSTRUCT dis;
                    memset(&dis, 0, sizeof(dis));
                    dis.CtlType   = ODT_BUTTON;
                    dis.CtlID     = m->id;
                    dis.itemState = m->enabled ? 0 : ODS_DISABLED;
                    dis.itemID    = (UINT_PTR)m->id;
                    dis.hwndItem  = m->self;
                    dis.hDC       = m->dc;
                    dis.rcItem    = (RECT){ 0, 0, mock_client_width(m), mock_client_height(m) };
                    mock_deliver(owner, WM_DRAWITEM, (WPARAM)m->self, (LPARAM)&dis);
                }
            }
            mock_EndPaint(m->app, m->self, &ps);
            return 0;
        }

        case WM_ERASEBKGND: {
            if (m->pixels) {
                pixel_bgra fill = pixel_bgra_of(255, 255, 255, 255);
                for (int i = 0; i < m->pw * m->ph; ++i) m->pixels[i] = fill;
            }
            return 1;
        }

        case WM_GETMINMAXINFO: {
            PMINMAXINFO mmi = (PMINMAXINFO)lp;
            int ox, oy;
            mock_client_origin(m, &ox, &oy);
            mmi->ptMinTrackSize.x = ox;
            mmi->ptMinTrackSize.y = oy;
            mmi->ptMaxSize.x = m->w;
            mmi->ptMaxSize.y = m->h;
            return 0;
        }

        case WM_SETTEXT: {
            free(m->title);
            m->title = wide_copy((LPCWSTR)lp);
            m->sel_start = m->sel_end = m->title ? (int)wcslen(m->title) : 0;
            return 1;
        }
        case WM_GETTEXT: {
            LPWSTR buffer = (LPWSTR)lp;
            int max = (int)wp;
            if (!buffer || max <= 0) return 0;
            int taken = m->title ? (int)wcslen(m->title) : 0;
            if (taken > max - 1) taken = max - 1;
            if (taken > 0) memcpy(buffer, m->title, (size_t)taken * sizeof(wchar_t));
            buffer[taken] = 0;
            return taken;
        }
        case WM_GETTEXTLENGTH:
            return (LRESULT)(m->title ? wcslen(m->title) : 0);

        case WM_SETFONT: m->font = (HFONT)wp; return 0;
        case WM_GETFONT: return (LRESULT)m->font;

        case WM_SETICON:
            if ((int)wp == ICON_SMALL) m->icon_small = (HICON)lp;
            else                       m->icon_big   = (HICON)lp;
            return 0;
        case WM_GETICON:
            return (LRESULT)((int)wp == ICON_SMALL ? m->icon_small : m->icon_big);

        case BM_SETCHECK: m->check = (int)wp; return 0;
        case BM_GETCHECK: return (LRESULT)m->check;
        case BM_GETSTATE: return 0;

        /* An edit control's selection: the caret sits at the end of the text the
           control holds until a selection is made. */
        case EM_SETSEL: {
            int len = m->title ? (int)wcslen(m->title) : 0;
            int start = (int)wp, end = (int)lp;
            if (start == 0 && end == -1)      { start = 0;   end = len; }
            else if (start == -1)             { start = len; end = len; }
            else {
                if (start < 0) start = 0;
                if (end   < 0) end   = 0;
                if (start > len) start = len;
                if (end   > len) end   = len;
            }
            m->sel_start = start;
            m->sel_end   = end;
            return 0;
        }
        case EM_GETSEL: {
            int lo = m->sel_start < m->sel_end ? m->sel_start : m->sel_end;
            int hi = m->sel_start < m->sel_end ? m->sel_end   : m->sel_start;
            if (wp) *(DWORD*)wp = (DWORD)lo;
            if (lp) *(DWORD*)lp = (DWORD)hi;
            return (lo > 0xFFFF || hi > 0xFFFF) ? -1 : (LRESULT)MAKELONG(lo, hi);
        }
        /* A simulated click runs the press and the release of the pointer on the
           button itself; the notification to the parent comes out of the release. */
        case BM_CLICK:
            mock_deliver(m, WM_LBUTTONDOWN, 0, MAKELPARAM(0, 0));
            mock_deliver(m, WM_LBUTTONUP,  0, MAKELPARAM(0, 0));
            return 0;

        case TBM_SETRANGE:
            m->lo = LOWORD(lp); m->hi = HIWORD(lp);
            if (m->pos < m->lo) m->pos = m->lo;
            if (m->pos > m->hi) m->pos = m->hi;
            return 1;
        case TBM_SETRANGEMIN:
            if (wp && m->hi < (int)lp) return 0;
            m->lo = (int)lp;
            if (m->pos < m->lo) m->pos = m->lo;
            return 1;
        case TBM_SETRANGEMAX:
            if (wp && m->lo > (int)lp) return 0;
            m->hi = (int)lp;
            if (m->pos > m->hi) m->pos = m->hi;
            return 1;
        case TBM_GETRANGEMIN: return (LRESULT)m->lo;
        case TBM_GETRANGEMAX: return (LRESULT)m->hi;
        case TBM_SETPOS:
            m->pos = (int)lp;
            if (m->pos < m->lo) m->pos = m->lo;
            if (m->pos > m->hi) m->pos = m->hi;
            return 1;
        case TBM_GETPOS:      return (LRESULT)m->pos;
        case TBM_SETLINESIZE: m->line = (int)lp; return 1;
        case TBM_GETLINESIZE: return (LRESULT)m->line;
        case TBM_SETPAGESIZE: m->page = (int)lp; return 1;
        case TBM_GETPAGESIZE: return (LRESULT)m->page;

        case TBM_GETCHANNELRECT: {
            RECT* rect = (RECT*)lp;
            if (!rect) return 0;
            int cw = mock_client_width(m);
            int thumb = mock_thumb_width(m);
            rect->left   = thumb / 2;
            rect->top    = 0;
            rect->right  = cw - thumb / 2;
            rect->bottom = mock_client_height(m);
            return 1;
        }
        case TBM_GETTHUMBRECT: {
            RECT* rect = (RECT*)lp;
            if (!rect) return 0;
            int cw = mock_client_width(m), ch = mock_client_height(m);
            int thumb = mock_thumb_width(m);
            int span = cw - thumb;
            int left = (m->hi > m->lo) ? (int)((long long)(m->pos - m->lo) * span / (m->hi - m->lo)) : 0;
            rect->left   = left;
            rect->top    = 0;
            rect->right  = left + thumb;
            rect->bottom = ch;
            return 1;
        }

        case CB_ADDSTRING: {
            wchar_t* copy = wide_copy((LPCWSTR)wp);
            if (!copy) return (LRESULT)CB_ERR;
            wchar_t** grown = (wchar_t**)realloc(m->items,
                                                (size_t)(m->item_count + 1) * sizeof(wchar_t*));
            if (!grown) { free(copy); return (LRESULT)CB_ERR; }
            m->items = grown;
            m->items[m->item_count++] = copy;
            return (LRESULT)(m->item_count - 1);
        }
        case CB_GETCOUNT:  return (LRESULT)m->item_count;
        case CB_SETCURSEL: m->item_sel = (int)wp; return 1;
        case CB_GETCURSEL: return (LRESULT)m->item_sel;

        case UDM_SETRANGE: m->lo = (short)LOWORD(wp); m->hi = (short)HIWORD(wp); return 1;
        case UDM_SETPOS:   m->pos = (int)(short)LOWORD(wp); return 1;
        case UDM_GETPOS:   return (LRESULT)MAKEWORD(m->pos, 0);
        case UDM_SETPOS32: m->pos = (int)lp; return 1;
        case UDM_GETPOS32: return (LRESULT)m->pos;
        case UDM_SETBUDDY: m->buddy = (HWND)wp; return 1;
        case UDM_GETBUDDY: return (LRESULT)m->buddy;

        case WM_KEYDOWN: {
            /* An arrow key steps a track bar by its line size, Home/End jump it to
               the ends of its range, and the move is reported to the window that
               owns the control. */
            if (m->cls && wcscmp(m->cls, TRACKBAR_CLASSW) == 0 && m->hi > m->lo) {
                int step = m->line ? m->line : 1;
                int pos = m->pos;
                if ((int)wp == VK_LEFT || (int)wp == VK_UP)        pos -= step;
                else if ((int)wp == VK_RIGHT || (int)wp == VK_DOWN) pos += step;
                else if ((int)wp == VK_HOME) pos = m->lo;
                else if ((int)wp == VK_END)  pos = m->hi;
                else return 0;
                if (pos < m->lo) pos = m->lo;
                if (pos > m->hi) pos = m->hi;
                m->pos = pos;
                mock_notify(table, m, WM_HSCROLL, MAKEWPARAM(SB_THUMBPOSITION, (WORD)pos), (LPARAM)m->self);
            }
            return 0;
        }

        case WM_LBUTTONDOWN: {
            /* A press on a track bar grabs the thumb; a press on the bare channel
               pulls the thumb to the pointer. */
            if (m->cls && wcscmp(m->cls, TRACKBAR_CLASSW) == 0 && m->hi > m->lo) {
                int px = (int)(short)LOWORD(lp);
                RECT thumb = mock_thumb_rect(m);
                if (px >= thumb.left && px < thumb.right) m->dragging = true;
                else {
                    m->pos = mock_thumb_pos(m, px);
                    mock_notify(table, m, WM_HSCROLL, MAKEWPARAM(TB_THUMBPOSITION, (WORD)m->pos), (LPARAM)m->self);
                }
            }
            return 0;
        }

        case WM_MOUSEMOVE: {
            /* A thumb held by the pointer follows it. */
            if (m->cls && wcscmp(m->cls, TRACKBAR_CLASSW) == 0 && m->dragging && m->hi > m->lo) {
                int pos = mock_thumb_pos(m, (int)(short)LOWORD(lp));
                if (pos != m->pos) {
                    m->pos = pos;
                    mock_notify(table, m, WM_HSCROLL, MAKEWPARAM(TB_THUMBTRACK, (WORD)pos), (LPARAM)m->self);
                }
            }
            return 0;
        }

        case WM_LBUTTONUP: {
            /* A released button reports its click to the parent window. */
            if (m->cls && wcscmp(m->cls, L"BUTTON") == 0) {
                if ((m->style & BS_AUTOCHECKBOX) != 0)
                    m->check = (m->check == BST_CHECKED) ? BST_UNCHECKED : BST_CHECKED;
                if (m->parent)
                    mock_notify(table, m, WM_COMMAND, MAKEWPARAM(m->id, BN_CLICKED), (LPARAM)m->self);
                return 0;
            }
            /* A track bar releases its thumb: the position it ended at is reported. */
            if (m->cls && wcscmp(m->cls, TRACKBAR_CLASSW) == 0 && m->hi > m->lo) {
                if (!m->dragging) m->pos = mock_thumb_pos(m, (int)(short)LOWORD(lp));
                m->dragging = false;
                mock_notify(table, m, WM_HSCROLL, MAKEWPARAM(TB_THUMBPOSITION, (WORD)m->pos), (LPARAM)m->self);
            }
            return 0;
        }

        case WM_CLOSE:
            mock_destroy(m->app->mock, m);
            return 0;

        case WM_SIZE:
        case WM_MOVE:
        case WM_ACTIVATE:
        case WM_DESTROY:
        case WM_QUERYENDSESSION:
            return 0;

        default:
            return 0;
    }
}

/* ---------------------------------------------------------- window upkeep */

static void mock_free(MockWindow* m)
{
    if (m->dib) { gle_warnif(!DeleteObject(m->dib)); }
    if (m->dc)  { gle_warnif(!DeleteDC(m->dc)); }
    for (int i = 0; i < m->item_count; ++i) free(m->items[i]);
    free(m->items);
    free(m->title);
    free(m->cls);
    DBG_memset(m, sizeof(*m));
    free(m);
}

/* WM_DESTROY and then WM_NCDESTROY for a window and everything under it, deepest
   first. A window procedure frees what its creation left behind only on
   WM_NCDESTROY, so both messages are handed out. The table lock is not held: the
   procedures reached here call mock functions themselves. */
static void mock_destroy_tree(MockWindows* table, MockWindow* m)
{
    for (HWND child = m->first_child; child; ) {
        MockWindow* c = mock_at(table, child);
        HWND next = c ? c->next : NULL;
        if (c) mock_destroy_tree(table, c);
        child = next;
    }
    mock_deliver(m, WM_NCDESTROY, 0, 0);
    mock_deliver(m, WM_DESTROY, 0, 0);
}

static BOOL mock_destroy(MockWindows* table, MockWindow* m)
{
    HWND self = m->self;

    HWND child = m->first_child;
    while (child) {
        MockWindow* c = mock_at(table, child);
        if (!c) break;
        HWND next = c->next;
        mock_destroy(table, c);
        child = next;
    }

    MockWindow* up  = m->prev  ? mock_at(table, m->prev)  : NULL;
    MockWindow* nxt = m->next  ? mock_at(table, m->next)  : NULL;
    MockWindow* own = m->parent ? mock_at(table, m->parent) : NULL;
    if (up)  up->next  = m->next;
    if (own && own->first_child == m->self) own->first_child = m->next;
    if (nxt) nxt->prev = m->prev;
    m->prev = m->next = NULL;

    if (table->focus   == self) table->focus   = NULL;
    if (table->capture == self) table->capture = NULL;
    table->windows[(uintptr_t)self - 1] = NULL;
    table->freed++;
    mock_free(m);
    return TRUE;
}

void mock_release(Application* app)
{
    MockWindows* table = (MockWindows*)app->mock;
    if (!table) return;

    EnterCriticalSection(&table->lock);

    /* Every window still standing gets its destroy messages first: a procedure
       that opened something at creation frees it only on WM_NCDESTROY. */
    for (size_t i = 0; i < table->count; ++i) {
        MockWindow* root = table->windows[i];
        if (!root || root->parent) continue;
        HWND self = root->self;
        mock_destroy_tree(table, root);
        MockWindow* live = mock_at(table, self);
        if (live) mock_destroy(table, live);
    }

    for (size_t i = 0; i < table->count; ++i) {
        MockWindow* m = table->windows[i];
        table->windows[i] = NULL;
        if (m) { table->freed++; mock_free(m); }
    }
    for (MockMsg* node = table->head; node; ) {
        MockMsg* next = node->next;
        free(node);
        node = next;
    }

    LeaveCriticalSection(&table->lock);
    DeleteCriticalSection(&table->lock);
    app->mock = NULL;
    free(table->windows);
    free(table);
}

/* ------------------------------------------------------- wrapped calls */

HWND mock_CreateWindowExW(Application* app, DWORD exstyle, LPCWSTR cls, LPCWSTR title,
                          DWORD style, int X, int Y, int W, int H, HWND parent,
                          HMENU menu, HINSTANCE instance, LPVOID param)
{
    (void)instance;
    app_assert(app != NULL);

#ifndef WITHOUT_TESTS
    if (cls && wcscmp(cls, L"Scintilla") == 0) {
        TestContext* c = test_try_getcontext();
        printf("DBG scintilla pane in %s\n", c ? c->current_id : "(no test)");
    }
#endif

    MockWindows* table = mock_table(app);
    if (!table) return NULL;
    EnterCriticalSection(&table->lock);

    WNDPROC proc = mock_class_proc(cls);

    MockWindow* m = (MockWindow*)heap_alloc_zero(sizeof(MockWindow));
    if (!m) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_OUTOFMEMORY);
        return NULL;
    }

    m->app     = app;
    m->parent  = mock_at(table, parent) ? parent : NULL;
    m->style   = style;
    m->exstyle = exstyle;
    m->proc    = proc;
    m->id      = (UINT)(UINT_PTR)menu;
    m->title   = wide_copy(title);
    m->cls     = wide_copy(cls);
    m->enabled = !(style & WS_DISABLED);
    m->x = (X == CW_USEDEFAULT) ? 0 : X;
    m->y = (Y == CW_USEDEFAULT) ? 0 : Y;
    m->w = (W == CW_USEDEFAULT) ? 100 : W;
    m->h = (H == CW_USEDEFAULT) ? 100 : H;
    mock_measure_frame(m);
    mock_clamp_size(m);

    if (table->space <= table->count) {
        size_t want = table->space ? table->space * 2 : 16;
        MockWindow** grown = (MockWindow**)realloc(table->windows, want * sizeof(MockWindow*));
        if (!grown) {
            LeaveCriticalSection(&table->lock);
            mock_free(m);
            SetLastError(ERROR_OUTOFMEMORY);
            return NULL;
        }
        for (size_t i = table->space; i < want; ++i) grown[i] = NULL;
        table->windows = grown;
        table->space   = want;
    }
    table->windows[table->count++] = m;
    table->created++;
    m->self = (HWND)(uintptr_t)table->count;
    if (m->parent) mock_reorder(table, m, NULL);

    mock_rebuffer(m);

    LeaveCriticalSection(&table->lock);

    /* The system hands WM_CREATE a CREATESTRUCT whose lpCreateParams is the
       creation parameter; a window procedure reads it through that struct. */
    CREATESTRUCTW cs;
    memset(&cs, 0, sizeof(cs));
    cs.lpCreateParams = param;
    cs.hMenu      = menu;
    cs.hwndParent = m->parent;
    cs.x = m->x;
    cs.y = m->y;
    cs.cx = m->w;
    cs.cy = m->h;
    cs.style = m->style;
    cs.lpszClass = m->cls;

    mock_deliver(m, WM_CREATE, 0, (LPARAM)&cs);
    if ((style & WS_VISIBLE) || m->parent) {
        mock_deliver(m, WM_SIZE, 0, MAKELONG(mock_client_width(m), mock_client_height(m)));
    }
    return m->self;
}

BOOL mock_DestroyWindow(Application* app, HWND hwnd)
{
    MockWindows* table = mock_table(app);
    if (!table) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }

    EnterCriticalSection(&table->lock);
    MockWindow* m = mock_at(table, hwnd);
    LeaveCriticalSection(&table->lock);
    if (!m) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }

    mock_destroy_tree(table, m);

    EnterCriticalSection(&table->lock);
    m = mock_at(table, hwnd);               /* the app may have torn it down itself */
    BOOL ok = m ? mock_destroy(table, m) : FALSE;
    LeaveCriticalSection(&table->lock);
    return ok;
}

BOOL mock_ShowWindow(Application* app, HWND hwnd, int cmd)
{
    MockWindows* table = mock_table(app);
    if (!table) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    EnterCriticalSection(&table->lock);

    MockWindow* m = mock_at(table, hwnd);
    if (!m) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    bool was_visible = (m->style & WS_VISIBLE) != 0;
    switch (cmd) {
        case SW_HIDE:            m->style &= ~(DWORD)WS_VISIBLE; m->iconic = false; break;
        case SW_SHOWMINIMIZED:   m->style |= WS_VISIBLE; m->iconic = true;  break;
        case SW_SHOWMAXIMIZED:   m->style |= WS_VISIBLE; m->maximized = true; break;
        case SW_RESTORE:         m->style |= WS_VISIBLE; m->iconic = false; m->maximized = false; break;
        case SW_SHOW: case SW_SHOWNA: case SW_SHOWNORMAL:
            m->style |= WS_VISIBLE; m->iconic = false; break;
        default: break;
    }
    mock_measure_frame(m);
    mock_rebuffer(m);
    bool shown_now = (m->style & WS_VISIBLE) != 0;
    LONG size = MAKELONG(mock_client_width(m), mock_client_height(m));

    LeaveCriticalSection(&table->lock);

    if (!was_visible && shown_now) mock_deliver(m, WM_SIZE, 0, size);
    return was_visible ? TRUE : FALSE;
}

LONG_PTR mock_GetWindowLongPtrW(Application* app, HWND hwnd, int index)
{
    MockWindows* table = mock_table(app);
    if (!table) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
    EnterCriticalSection(&table->lock);

    MockWindow* m = mock_at(table, hwnd);
    if (!m) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return 0;
    }

    LONG_PTR value;
    switch (index) {
        case GWL_STYLE:     value = (LONG_PTR)m->style;   break;
        case GWL_EXSTYLE:   value = (LONG_PTR)m->exstyle; break;
        case GWLP_WNDPROC:  value = (LONG_PTR)m->proc;    break;
        case GWLP_USERDATA: value = m->userdata;          break;
        case GWL_ID:        value = (LONG_PTR)m->id;      break;
        default:
            LeaveCriticalSection(&table->lock);
            SetLastError(ERROR_INVALID_PARAMETER);
            return 0;
    }
    LeaveCriticalSection(&table->lock);
    SetLastError(ERROR_SUCCESS);
    return value;
}

LONG_PTR mock_SetWindowLongPtrW(Application* app, HWND hwnd, int index, LONG_PTR value)
{
    MockWindows* table = mock_table(app);
    if (!table) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
    EnterCriticalSection(&table->lock);

    MockWindow* m = mock_at(table, hwnd);
    if (!m) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return 0;
    }

    LONG_PTR old = 0;
    switch (index) {
        case GWL_STYLE:
            old = (LONG_PTR)m->style;
            m->style = (DWORD)value;
            m->enabled = !(m->style & WS_DISABLED);
            mock_measure_frame(m);
            mock_rebuffer(m);
            break;
        case GWL_EXSTYLE:
            old = (LONG_PTR)m->exstyle;
            m->exstyle = (DWORD)value;
            break;
        case GWLP_WNDPROC:
            old = (LONG_PTR)m->proc;
            m->proc = (WNDPROC)value;
            break;
        case GWLP_USERDATA:
            old = m->userdata;
            m->userdata = value;
            break;
        case GWL_ID:
            old = (LONG_PTR)m->id;
            m->id = (UINT)value;
            break;
        default:
            LeaveCriticalSection(&table->lock);
            SetLastError(ERROR_INVALID_PARAMETER);
            return 0;
    }
    LeaveCriticalSection(&table->lock);
    SetLastError(ERROR_SUCCESS);
    return old;
}

BOOL mock_SetWindowPos(Application* app, HWND hwnd, HWND after, int X, int Y,
                       int W, int H, UINT flags)
{
    MockWindows* table = mock_table(app);
    if (!table) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    EnterCriticalSection(&table->lock);

    MockWindow* m = mock_at(table, hwnd);
    if (!m) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    int old_x = m->x, old_y = m->y, old_w = m->w, old_h = m->h;
    if (!(flags & SWP_NOMOVE)) { m->x = X; m->y = Y; }
    if (!(flags & SWP_NOSIZE)) { m->w = W; m->h = H; }
    if (flags & SWP_SHOWWINDOW)  m->style |= WS_VISIBLE;
    if (flags & SWP_HIDEWINDOW)  m->style &= ~(DWORD)WS_VISIBLE;
    if (flags & SWP_FRAMECHANGED) mock_measure_frame(m);
    mock_clamp_size(m);

    if (!(flags & SWP_NOZORDER) && m->parent) mock_reorder(table, m, after);

    mock_rebuffer(m);

    bool resized = (m->w != old_w || m->h != old_h);
    bool moved   = (m->x != old_x || m->y != old_y);
    LONG size = MAKELONG(mock_client_width(m), mock_client_height(m));
    LONG pos  = MAKELONG(m->x, m->y);
    if (!(flags & SWP_NOREDRAW)) mock_invalidate(m, NULL);

    LeaveCriticalSection(&table->lock);

    if (resized) mock_deliver(m, WM_SIZE, 0, size);
    if (moved)   mock_deliver(m, WM_MOVE, 0, pos);
    return TRUE;
}

BOOL mock_MoveWindow(Application* app, HWND hwnd, int X, int Y, int W, int H, BOOL repaint)
{
    if (!mock_SetWindowPos(app, hwnd, NULL, X, Y, W, H, SWP_NOZORDER)) return FALSE;
    if (repaint) mock_RedrawWindow(app, hwnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    return TRUE;
}

BOOL mock_GetWindowRect(Application* app, HWND hwnd, LPRECT rect)
{
    MockWindows* table = mock_table(app);
    if (!table || !rect) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    EnterCriticalSection(&table->lock);

    MockWindow* m = mock_at(table, hwnd);
    if (!m) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    mock_outer_rect(m, rect);

    LeaveCriticalSection(&table->lock);
    return TRUE;
}

BOOL mock_GetClientRect(Application* app, HWND hwnd, LPRECT rect)
{
    MockWindows* table = mock_table(app);
    if (!table || !rect) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    EnterCriticalSection(&table->lock);

    MockWindow* m = mock_at(table, hwnd);
    if (!m) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    rect->left   = 0;
    rect->top    = 0;
    rect->right  = mock_client_width(m);
    rect->bottom = mock_client_height(m);

    LeaveCriticalSection(&table->lock);
    return TRUE;
}

BOOL mock_SetWindowTextW(Application* app, HWND hwnd, LPCWSTR text)
{
    MockWindows* table = mock_table(app);
    if (!table) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    EnterCriticalSection(&table->lock);

    MockWindow* m = mock_at(table, hwnd);
    if (!m) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    free(m->title);
    m->title = wide_copy(text);

    LeaveCriticalSection(&table->lock);
    return TRUE;
}

int mock_GetWindowTextW(Application* app, HWND hwnd, LPWSTR out, int max)
{
    MockWindows* table = mock_table(app);
    if (!table || !out || max <= 0) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
    EnterCriticalSection(&table->lock);

    MockWindow* m = mock_at(table, hwnd);
    if (!m) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return 0;
    }
    int taken = m->title ? (int)wcslen(m->title) : 0;
    if (taken > max - 1) taken = max - 1;
    if (taken > 0) memcpy(out, m->title, (size_t)taken * sizeof(wchar_t));
    out[taken] = 0;

    LeaveCriticalSection(&table->lock);
    return taken;
}

int mock_GetWindowTextLengthW(Application* app, HWND hwnd)
{
    MockWindows* table = mock_table(app);
    if (!table) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
    EnterCriticalSection(&table->lock);

    MockWindow* m = mock_at(table, hwnd);
    int length = m ? (int)(m->title ? wcslen(m->title) : 0) : 0;
    if (!m) SetLastError(ERROR_INVALID_HANDLE);

    LeaveCriticalSection(&table->lock);
    return length;
}

BOOL mock_InvalidateRect(Application* app, HWND hwnd, CONST RECT* rect, BOOL erase)
{
    MockWindows* table = mock_table(app);
    if (!table) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    EnterCriticalSection(&table->lock);

    MockWindow* m = mock_at(table, hwnd);
    if (!m) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    mock_invalidate(m, rect);
    (void)erase;

    LeaveCriticalSection(&table->lock);
    return TRUE;
}

BOOL mock_RedrawWindow(Application* app, HWND hwnd, CONST RECT* update, HRGN region, UINT flags)
{
    MockWindows* table = mock_table(app);
    if (!table) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    EnterCriticalSection(&table->lock);

    MockWindow* m = mock_at(table, hwnd);
    if (!m) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    (void)region;

    if (flags & RDW_INVALIDATE) mock_invalidate(m, update);
    if (flags & RDW_ALLCHILDREN) {
        for (HWND child = m->first_child; child; ) {
            MockWindow* c = mock_at(table, child);
            if (!c) break;
            mock_invalidate(c, update);
            child = c->next;
        }
    }
    m->paint = false;

    LeaveCriticalSection(&table->lock);
    if (flags & RDW_UPDATENOW) mock_deliver(m, WM_PAINT, 0, 0);
    return TRUE;
}

HDC mock_BeginPaint(Application* app, HWND hwnd, PAINTSTRUCT* paint)
{
    MockWindows* table = mock_table(app);
    if (!table || !paint) { SetLastError(ERROR_INVALID_HANDLE); return NULL; }
    EnterCriticalSection(&table->lock);

    MockWindow* m = mock_at(table, hwnd);
    if (!m) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return NULL;
    }

    mock_rebuffer(m);
    paint->hdc      = m->dc;
    paint->fErase   = FALSE;
    paint->rcPaint  = m->paint ? m->paint_rect : (RECT){ 0, 0, 0, 0 };
    paint->fRestore = paint->fIncUpdate = 0;
    m->paint = false;
    if (!m->dc) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return NULL;
    }

    LeaveCriticalSection(&table->lock);
    return m->dc;
}

BOOL mock_EndPaint(Application* app, HWND hwnd, CONST PAINTSTRUCT* paint)
{
    (void)paint;
    MockWindows* table = mock_table(app);
    if (!table) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    EnterCriticalSection(&table->lock);

    BOOL ok = mock_at(table, hwnd) != NULL;
    if (!ok) SetLastError(ERROR_INVALID_HANDLE);

    LeaveCriticalSection(&table->lock);
    return ok;
}

LRESULT mock_DefWindowProcW(Application* app, HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    MockWindows* table = mock_table(app);
    if (!table) return 0;
    EnterCriticalSection(&table->lock);
    LRESULT result = mock_defproc(app, hwnd, msg, wp, lp);
    LeaveCriticalSection(&table->lock);
    return result;
}

LRESULT mock_CallWindowProcW(Application* app, WNDPROC proc, HWND hwnd, UINT msg,
                             WPARAM wp, LPARAM lp)
{
    if (!proc) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
    MockWindows* table = mock_table(app);
    if (!table) return proc(hwnd, msg, wp, lp);

    bool mine = mock_proc_is_mine(proc);
    EnterCriticalSection(&table->lock);
    MockWindow* m = mock_at(table, hwnd);
    LeaveCriticalSection(&table->lock);

    /* A stock control procedure never sees a fake handle: the mock default
       procedure plays its role instead. */
    return mine ? proc(hwnd, msg, wp, lp)
                : (m ? mock_defproc(app, hwnd, msg, wp, lp) : 0);
}

BOOL mock_PostMessageW(Application* app, HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    MockWindows* table = mock_table(app);
    if (!table) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    EnterCriticalSection(&table->lock);

    if (hwnd && !mock_at(table, hwnd)) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (msg == WM_QUIT) table->quit = true;
    mock_queue(table, hwnd, msg, wp, lp);

    LeaveCriticalSection(&table->lock);
    return TRUE;
}

LRESULT mock_SendMessageW(Application* app, HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    MockWindows* table = mock_table(app);
    if (!table) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
    EnterCriticalSection(&table->lock);
    MockWindow* m = mock_at(table, hwnd);
    LeaveCriticalSection(&table->lock);

    if (!m) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
    return mock_deliver(m, msg, wp, lp);
}

BOOL mock_GetMessageW(Application* app, MSG* msg, HWND hwnd, UINT lo, UINT hi)
{
    MockWindows* table = mock_table(app);
    if (!table || !msg) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    EnterCriticalSection(&table->lock);
    BOOL ok = mock_next(table, msg, hwnd, lo, hi, true) ? TRUE : FALSE;
    LeaveCriticalSection(&table->lock);
    return ok;
}

BOOL mock_PeekMessageW(Application* app, MSG* msg, HWND hwnd, UINT lo, UINT hi, UINT remove)
{
    MockWindows* table = mock_table(app);
    if (!table || !msg) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    EnterCriticalSection(&table->lock);
    BOOL ok = mock_next(table, msg, hwnd, lo, hi, (remove & PM_REMOVE) != 0) ? TRUE : FALSE;
    LeaveCriticalSection(&table->lock);
    return ok;
}

LRESULT mock_DispatchMessageW(Application* app, CONST MSG* msg)
{
    if (!msg) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
    MockWindows* table = mock_table(app);
    if (!table) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
    EnterCriticalSection(&table->lock);
    MockWindow* m = mock_at(table, msg->hwnd);
    LeaveCriticalSection(&table->lock);

    if (!m) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
    return mock_deliver(m, msg->message, msg->wParam, msg->lParam);
}

HWND mock_GetWindow(Application* app, HWND hwnd, UINT cmd)
{
    MockWindows* table = mock_table(app);
    if (!table) return NULL;
    EnterCriticalSection(&table->lock);

    MockWindow* m = mock_at(table, hwnd);
    HWND result = NULL;
    if (!m) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return NULL;
    }

    switch (cmd) {
        case GW_CHILD:     result = m->first_child; break;
        case GW_HWNDNEXT:  result = m->next;        break;
        case GW_HWNDPREV:  result = m->prev;        break;
        case GW_HWNDFIRST: {
            HWND cur = m->self;
            while (mock_at(table, cur)->prev) cur = mock_at(table, cur)->prev;
            result = cur;
            break;
        }
        case GW_HWNDLAST: {
            HWND cur = m->self;
            while (mock_at(table, cur)->next) cur = mock_at(table, cur)->next;
            result = cur;
            break;
        }
        default: break;
    }

    LeaveCriticalSection(&table->lock);
    return result;
}

HWND mock_GetParent(Application* app, HWND hwnd)
{
    MockWindows* table = mock_table(app);
    if (!table) return NULL;
    EnterCriticalSection(&table->lock);
    MockWindow* m = mock_at(table, hwnd);
    HWND parent = m ? m->parent : NULL;
    LeaveCriticalSection(&table->lock);
    return parent;
}

BOOL mock_IsWindow(Application* app, HWND hwnd)
{
    return mock_window_of(app, hwnd) != NULL;
}

BOOL mock_IsWindowVisible(Application* app, HWND hwnd)
{
    MockWindows* table = mock_table(app);
    if (!table) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    EnterCriticalSection(&table->lock);

    MockWindow* m = mock_at(table, hwnd);
    if (!m) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    BOOL visible = (m->style & WS_VISIBLE) ? TRUE : FALSE;

    LeaveCriticalSection(&table->lock);
    return visible;
}

BOOL mock_IsWindowEnabled(Application* app, HWND hwnd)
{
    MockWindows* table = mock_table(app);
    if (!table) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    EnterCriticalSection(&table->lock);

    MockWindow* m = mock_at(table, hwnd);
    if (!m) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    BOOL enabled = m->enabled ? TRUE : FALSE;

    LeaveCriticalSection(&table->lock);
    return enabled;
}

BOOL mock_EnableWindow(Application* app, HWND hwnd, BOOL enable)
{
    MockWindows* table = mock_table(app);
    if (!table) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    EnterCriticalSection(&table->lock);

    MockWindow* m = mock_at(table, hwnd);
    if (!m) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    BOOL was = m->enabled ? TRUE : FALSE;
    m->enabled = enable ? true : false;
    if (enable) m->style &= ~(DWORD)WS_DISABLED;
    else        m->style |= WS_DISABLED;

    LeaveCriticalSection(&table->lock);
    return was;
}

BOOL mock_IsChild(Application* app, HWND parent, HWND child)
{
    MockWindows* table = mock_table(app);
    if (!table) return FALSE;
    EnterCriticalSection(&table->lock);
    BOOL ok = mock_at(table, parent) && mock_at(table, child)
              ? (mock_descendant(table, parent, child) ? TRUE : FALSE)
              : FALSE;
    LeaveCriticalSection(&table->lock);
    return ok;
}

BOOL mock_IsIconic(Application* app, HWND hwnd)
{
    MockWindows* table = mock_table(app);
    if (!table) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    EnterCriticalSection(&table->lock);

    MockWindow* m = mock_at(table, hwnd);
    if (!m) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    BOOL iconic = m->iconic ? TRUE : FALSE;

    LeaveCriticalSection(&table->lock);
    return iconic;
}

BOOL mock_GetWindowPlacement(Application* app, HWND hwnd, WINDOWPLACEMENT* place)
{
    MockWindows* table = mock_table(app);
    if (!table || !place) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    EnterCriticalSection(&table->lock);

    MockWindow* m = mock_at(table, hwnd);
    if (!m) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    memset(place, 0, sizeof(*place));
    place->length   = sizeof(WINDOWPLACEMENT);
    place->flags    = 0;
    place->showCmd  = m->iconic ? SW_SHOWMINIMIZED : (m->maximized ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL);
    mock_outer_rect(m, &place->rcNormalPosition);

    LeaveCriticalSection(&table->lock);
    return TRUE;
}

HWND mock_GetFocus(Application* app)
{
    MockWindows* table = mock_table(app);
    if (!table) return NULL;
    EnterCriticalSection(&table->lock);
    HWND focus = table->focus;
    LeaveCriticalSection(&table->lock);
    return focus;
}

HWND mock_SetFocus(Application* app, HWND hwnd)
{
    MockWindows* table = mock_table(app);
    if (!table) { SetLastError(ERROR_INVALID_HANDLE); return NULL; }
    EnterCriticalSection(&table->lock);

    HWND old = table->focus;
    MockWindow* m = mock_at(table, hwnd);
    table->focus = m ? hwnd : NULL;

    LeaveCriticalSection(&table->lock);

    if (m) mock_deliver(m, WM_SETFOCUS, 0, 0);
    return old;
}

/* A capture that moves hands WM_CAPTURECHANGED to the window that lost it. */
static void mock_capture_set(MockWindows* table, HWND next)
{
    HWND old = table->capture;
    if (old == next) return;
    table->capture = next;
    MockWindow* lost = mock_at(table, old);
    if (lost) mock_queue(table, lost->self, WM_CAPTURECHANGED, 0, (LPARAM)next);
}

HWND mock_SetCapture(Application* app, HWND hwnd)
{
    MockWindows* table = mock_table(app);
    if (!table) { SetLastError(ERROR_INVALID_HANDLE); return NULL; }
    EnterCriticalSection(&table->lock);

    HWND old = table->capture;
    mock_capture_set(table, mock_at(table, hwnd) ? hwnd : NULL);

    LeaveCriticalSection(&table->lock);
    SetLastError(ERROR_SUCCESS);
    return old;
}

HWND mock_GetCapture(Application* app)
{
    MockWindows* table = mock_table(app);
    if (!table) { SetLastError(ERROR_INVALID_HANDLE); return NULL; }
    EnterCriticalSection(&table->lock);
    HWND capture = table->capture;
    LeaveCriticalSection(&table->lock);
    SetLastError(ERROR_SUCCESS);
    return capture;
}

BOOL mock_ReleaseCapture(Application* app)
{
    MockWindows* table = mock_table(app);
    if (!table) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    EnterCriticalSection(&table->lock);
    mock_capture_set(table, NULL);
    LeaveCriticalSection(&table->lock);
    SetLastError(ERROR_SUCCESS);
    return TRUE;
}

DWORD mock_GetWindowThreadProcessId(Application* app, HWND hwnd, LPDWORD process)
{
    if (!mock_window_of(app, hwnd)) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
    if (process) *process = GetCurrentProcessId();
    return GetCurrentThreadId();
}

BOOL mock_ClientToScreen(Application* app, HWND hwnd, LPPOINT point)
{
    MockWindows* table = mock_table(app);
    if (!table || !point) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    EnterCriticalSection(&table->lock);

    MockWindow* m = mock_at(table, hwnd);
    if (!m) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    int ox, oy;
    mock_client_origin(m, &ox, &oy);
    point->x = ox + point->x;
    point->y = oy + point->y;

    LeaveCriticalSection(&table->lock);
    return TRUE;
}

BOOL mock_ScreenToClient(Application* app, HWND hwnd, LPPOINT point)
{
    MockWindows* table = mock_table(app);
    if (!table || !point) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    EnterCriticalSection(&table->lock);

    MockWindow* m = mock_at(table, hwnd);
    if (!m) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    int ox, oy;
    mock_client_origin(m, &ox, &oy);
    point->x -= ox;
    point->y -= oy;

    LeaveCriticalSection(&table->lock);
    return TRUE;
}

HWND mock_WindowFromPoint(Application* app, POINT point)
{
    MockWindows* table = mock_table(app);
    if (!table) return NULL;
    EnterCriticalSection(&table->lock);

    HWND best = NULL;
    for (size_t i = 0; i < table->count; ++i) {
        MockWindow* m = table->windows[i];
        if (!m || !(m->style & WS_VISIBLE)) continue;
        RECT outer;
        mock_outer_rect(m, &outer);
        if (point.x < outer.left || point.x >= outer.right) continue;
        if (point.y < outer.top || point.y >= outer.bottom) continue;
        if (!best) { best = m->self; continue; }
        /* A child covers its parent; between siblings the topmost one wins. */
        if (mock_descendant(table, best, m->self)) best = m->self;
    }

    LeaveCriticalSection(&table->lock);
    return best;
}

int mock_MapWindowPoints(Application* app, HWND from, HWND to, LPPOINT points, UINT count)
{
    MockWindows* table = mock_table(app);
    if (!table || !points) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
    EnterCriticalSection(&table->lock);

    MockWindow* src = mock_at(table, from);
    MockWindow* dst = mock_at(table, to);
    if (!dst) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return 0;
    }

    int sx = 0, sy = 0;
    if (src) mock_client_origin(src, &sx, &sy);

    int tx = 0, ty = 0;
    mock_client_origin(dst, &tx, &ty);

    for (UINT i = 0; i < count; ++i) {
        points[i].x += sx - tx;
        points[i].y += sy - ty;
    }

    LeaveCriticalSection(&table->lock);
    return (int)count;
}

BOOL mock_SetForegroundWindow(Application* app, HWND hwnd)
{
    MockWindows* table = mock_table(app);
    if (!table) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    EnterCriticalSection(&table->lock);
    BOOL ok = mock_at(table, hwnd) != NULL;
    if (!ok) SetLastError(ERROR_INVALID_HANDLE);
    LeaveCriticalSection(&table->lock);
    return ok;
}

int mock_ScrollWindowEx(Application* app, HWND hwnd, int dx, int dy,
                        CONST RECT* scroll, CONST RECT* clip, HRGN region,
                        LPRECT update, UINT flags)
{
    (void)region; (void)flags;
    MockWindows* table = mock_table(app);
    if (!table) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
    EnterCriticalSection(&table->lock);

    MockWindow* m = mock_at(table, hwnd);
    if (!m) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return 0;
    }

    int cw = mock_client_width(m), ch = mock_client_height(m);
    if (m->pixels && (dx || dy)) {
        RECT area = scroll ? *scroll : (RECT){ 0, 0, cw, ch };
        if (clip) {
            if (area.left < clip->left)   area.left = clip->left;
            if (area.top < clip->top)     area.top = clip->top;
            if (area.right > clip->right) area.right = clip->right;
            if (area.bottom > clip->bottom) area.bottom = clip->bottom;
        }
        if (area.left < 0) area.left = 0;
        if (area.top < 0)  area.top = 0;
        if (area.right > cw) area.right = cw;
        if (area.bottom > ch) area.bottom = ch;

        for (int y = area.bottom - 1; y >= area.top; --y) {
            int sy = y - dy;
            if (sy < area.top || sy >= area.bottom) continue;
            for (int x = area.right - 1; x >= area.left; --x) {
                int sx = x - dx;
                if (sx < area.left || sx >= area.right) continue;
                m->pixels[(size_t)y * (size_t)cw + (size_t)x] =
                    m->pixels[(size_t)sy * (size_t)cw + (size_t)sx];
            }
        }
    }
    mock_invalidate(m, NULL);
    if (update) { update->left = 0; update->top = 0; update->right = cw; update->bottom = ch; }

    LeaveCriticalSection(&table->lock);
    return 1;
}

int mock_SetScrollInfo(Application* app, HWND hwnd, int bar, CONST SCROLLINFO* info, BOOL redraw)
{
    MockWindows* table = mock_table(app);
    if (!table || !info || bar < 0 || bar > 1) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
    EnterCriticalSection(&table->lock);

    MockWindow* m = mock_at(table, hwnd);
    if (!m) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return 0;
    }

    SCROLLINFO* slot = &m->scroll[bar];
    if (info->fMask & SIF_RANGE)   { slot->nMin = info->nMin; slot->nMax = info->nMax; }
    if (info->fMask & SIF_PAGE)    slot->nPage = info->nPage;
    if (info->fMask & SIF_POS)     slot->nPos  = info->nPos;
    if ((info->fMask & SIF_RANGE) && !info->nPage && !info->nMax) slot->nMax = 0;
    (void)redraw;

    LeaveCriticalSection(&table->lock);
    return 1;
}

BOOL mock_GetScrollInfo(Application* app, HWND hwnd, int bar, SCROLLINFO* info)
{
    MockWindows* table = mock_table(app);
    if (!table || !info || bar < 0 || bar > 1) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    EnterCriticalSection(&table->lock);

    MockWindow* m = mock_at(table, hwnd);
    if (!m) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    const SCROLLINFO* slot = &m->scroll[bar];
    info->cbSize    = sizeof(SCROLLINFO);
    info->fMask     = SIF_ALL;
    info->nMin      = slot->nMin;
    info->nMax      = slot->nMax;
    info->nPage     = slot->nPage;
    info->nPos      = slot->nPos;
    info->nTrackPos = slot->nPos;

    LeaveCriticalSection(&table->lock);
    return TRUE;
}

/* The scroll bars a style asks for, as rectangles and a thumb position. */
BOOL mock_GetScrollBarInfo(Application* app, HWND hwnd, LONG object, SCROLLBARINFO* info)
{
    MockWindows* table = mock_table(app);
    if (!table || !info) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    EnterCriticalSection(&table->lock);

    MockWindow* m = mock_at(table, hwnd);
    if (!m) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    bool vertical = (object == OBJID_VSCROLL);
    if (!vertical && object != OBJID_HSCROLL) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (vertical ? !(m->style & WS_VSCROLL) : !(m->style & WS_HSCROLL)) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    RECT outer;
    mock_outer_rect(m, &outer);
    int thick = GetSystemMetrics(vertical ? SM_CXVSCROLL : SM_CYVSCROLL);
    int other = (m->style & (vertical ? WS_HSCROLL : WS_VSCROLL)) ? thick : 0;

    RECT bar;
    if (vertical) {
        bar.left   = outer.right - thick;
        bar.right  = outer.right;
        bar.top    = outer.top + m->frame + m->caption;
        bar.bottom = outer.bottom - other;
    } else {
        bar.left   = outer.left + m->frame;
        bar.right  = outer.right - other;
        bar.top    = outer.bottom - thick;
        bar.bottom = outer.bottom;
    }

    int span = vertical ? (bar.bottom - bar.top) : (bar.right - bar.left);
    const SCROLLINFO* slot = &m->scroll[vertical ? 1 : 0];
    int range = slot->nMax - slot->nMin;
    int thumb = span;
    if (range > 0 && slot->nPage > 0 && (int)slot->nPage < range) {
        thumb = (int)((long long)span * slot->nPage / range);
        if (thumb < 1) thumb = 1;
    }
    int off = 0;
    if (range > thumb) off = (int)((long long)(slot->nPos - slot->nMin) * (span - thumb) / (range - thumb));

    memset(info, 0, sizeof(*info));
    info->cbSize        = sizeof(SCROLLBARINFO);
    info->rcScrollBar   = bar;
    info->dxyLineButton = 16;
    info->xyThumbTop    = off;
    info->xyThumbBottom = off + thumb;
    info->rgstate[0]    = (m->style & WS_VISIBLE) ? 0 : (STATE_SYSTEM_OFFSCREEN | STATE_SYSTEM_INVISIBLE);

    LeaveCriticalSection(&table->lock);
    return TRUE;
}

UINT mock_GetDpiForWindow(Application* app, HWND hwnd)
{
    (void)hwnd;
    app_assert(app != NULL);
    return GetDpiForSystem();
}

HDC mock_GetDC(Application* app, HWND hwnd)
{
    MockWindows* table = mock_table(app);
    if (!table) { SetLastError(ERROR_INVALID_HANDLE); return NULL; }
    EnterCriticalSection(&table->lock);

    MockWindow* m = mock_at(table, hwnd);
    if (!m) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return NULL;
    }
    mock_rebuffer(m);
    if (!m->dc) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return NULL;
    }

    LeaveCriticalSection(&table->lock);
    return m->dc;
}

int mock_ReleaseDC(Application* app, HWND hwnd, HDC dc)
{
    MockWindows* table = mock_table(app);
    if (!table) return 0;
    EnterCriticalSection(&table->lock);
    MockWindow* m = mock_at(table, hwnd);
    int ok = (m && m->dc == dc) ? 1 : 0;
    LeaveCriticalSection(&table->lock);
    return ok;
}

HMONITOR mock_MonitorFromWindow(Application* app, HWND hwnd, DWORD flags)
{
    MockWindows* table = mock_table(app);
    if (!table) { SetLastError(ERROR_INVALID_HANDLE); return NULL; }
    EnterCriticalSection(&table->lock);

    MockWindow* m = mock_at(table, hwnd);
    if (!m) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return NULL;
    }
    POINT at = { m->x, m->y };

    LeaveCriticalSection(&table->lock);
    return MonitorFromPoint(at, flags);
}

HMONITOR mock_MonitorFromPoint(Application* app, POINT pt, DWORD flags)
{
    (void)app;
    return MonitorFromPoint(pt, flags);
}

HDWP mock_DeferWindowPos(Application* app, HDWP defer, HWND hwnd, HWND after,
                         int x, int y, int cx, int cy, UINT flags)
{
    if (!mock_window_of(app, hwnd)) { SetLastError(ERROR_INVALID_HANDLE); return NULL; }
    return mock_SetWindowPos(app, hwnd, after, x, y, cx, cy, flags) ? defer : NULL;
}

int mock_GetClassNameW(Application* app, HWND hwnd, LPWSTR out, int max)
{
    MockWindows* table = mock_table(app);
    if (!table || !out || max <= 0) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
    EnterCriticalSection(&table->lock);

    MockWindow* m = mock_at(table, hwnd);
    if (!m) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_INVALID_HANDLE);
        return 0;
    }
    int taken = m->cls ? (int)wcslen(m->cls) : 0;
    if (taken > max - 1) taken = max - 1;
    if (taken > 0) memcpy(out, m->cls, (size_t)taken * sizeof(wchar_t));
    out[taken] = 0;

    LeaveCriticalSection(&table->lock);
    return taken;
}

int mock_MessageBoxW(Application* app, HWND hwnd, LPCWSTR text, LPCWSTR caption, UINT type)
{
    (void)type;
    (void)hwnd;
    app_assert(app != NULL);

    MockWindows* table = mock_table(app);
    if (!table) return IDOK;
    EnterCriticalSection(&table->lock);

    char* note = heap_format("%s: %s", caption ? caption : L"", text ? text : L"");
    if (!note) {
        LeaveCriticalSection(&table->lock);
        SetLastError(ERROR_OUTOFMEMORY);
        return IDOK;
    }
    free(app->last_confirm);
    app->last_confirm = note;
    app->confirm_count++;
    int answer = app->confirm_answer ? IDYES : IDNO;

    LeaveCriticalSection(&table->lock);
    return answer;
}

#endif // !WITHOUT_TESTS
