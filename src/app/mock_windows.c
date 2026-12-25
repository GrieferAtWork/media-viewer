#include "definc.h"
#include "mock_windows.h"

#include <commctrl.h>
#include <psapi.h>
#include <string.h>

#include "pixel.h"         /* pixel_bgra */
#include "util.h"          /* heap_alloc, heap_alloc_zero, DBG_memset */
#include "test_context.h"  /* the app of the test a thread is running */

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
    int         lo, hi, pos;      /* track bar and spin button: range and thumb */
    int         line, page;       /* track bar line and page steps */
    wchar_t**   items;            /* [1..1] [owned] [0..item_count] [owned] combo box strings */
    int         item_count;
    int         item_sel;
    HWND        buddy;            /* [0..1] a spin button's buddy */

    SCROLLINFO  scroll[2];        /* [SBI_HORZ], [SBI_VERT] */
};

struct MockWindows {
    SRWLOCK      lock;            /* guards the window list and the message queue */
    MockWindow** windows;         /* [1..1] [owned] [0..count] [owned]: handle = index + 1 */
    size_t       count, space;
    MockMsg*     head, *tail;     /* [0..1] [owned] posted messages, oldest first */
    HWND         focus;           /* [0..1] the window holding the keyboard */
    HWND         capture;         /* [0..1] the window owning the pointer */
    bool         quit;            /* a WM_QUIT is waiting */
    size_t       created, freed;  /* [dbg] mock window bookkeeping */
    size_t       queued, dequeued, released; /* [dbg] message bookkeeping */
};

/* -------------------------------------------------------------- the table */

static MockWindow* mock_at(MockWindows* table, HWND hwnd)
{
    uintptr_t index = (uintptr_t)hwnd;
    if (!table || index == 0 || index > table->count) return NULL;
    return table->windows[index - 1];
}

static MockWindows* mock_table(Application* app)
{
    if (!app) return NULL;
    if (app->mock) return app->mock;

    MockWindows* table = (MockWindows*)heap_alloc_zero(sizeof(MockWindows));
    if (!table) return NULL;
    InitializeSRWLock(&table->lock);
    printf("[dbg] mock_table for app %p (sizeof MockWindow=%zu MockMsg=%zu MockWindows=%zu)\n",
           (void*)app, sizeof(MockWindow), sizeof(MockMsg), sizeof(MockWindows));
    app->mock = table;
    return table;
}

Application* mock_app(Application* app) // TODO: Remove function -- instead, assert that "app != NULL"
{
    if (app) return app;
    TestContext* ctx = test_try_getcontext(); // TODO: Can't use this -- doesn't work in child threads of tests
    return ctx ? test_context_app(ctx) : NULL;
}

bool mock_on(Application* app)
{
    Application* owner = mock_app(app);
    return owner && owner->fake_windows;
}

MockWindow* mock_window(Application* app, HWND hwnd)
{
    if (!mock_on(app)) return NULL;
    return mock_at(mock_app(app)->mock, hwnd);
}

bool mock_here(Application* app, HWND hwnd) // TODO: when mocking is on, **all** HWNDs must be mocked for that test -- no hybrid behavior!
{
    if (!mock_on(app)) return false;
    /* The dispatch is taken: last error starts clean, as the system's calls do. */
    SetLastError(ERROR_SUCCESS);
    if (!hwnd) return true;                        /* queue and creation calls name no window */

    /* A handle inside the table's range is a mock handle even when its slot is
       empty: a destroyed window stays a handle the system rejects. */
    MockWindows* table = mock_app(app)->mock;
    uintptr_t index = (uintptr_t)hwnd;
    return index != 0 && index <= table->count;
}

static LRESULT CALLBACK mock_defproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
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
    return mock_defproc;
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

    if (m->dib) { gle_warnif(!SelectObject(m->dc, NULL)); gle_warnif(!DeleteObject(m->dib)); m->dib = NULL; }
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
        MockWindow* last = own->first_child; // FIXME: HWND != MockWindow* -- see compiler warning
        while (last && last->next) last = mock_at(table, last->next);
        if (last) { last->next = m->self; m->prev = last; return; }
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

    AcquireSRWLockExclusive(&table->lock);
    if (table->tail) table->tail->next = node;
    else             table->head = node;
    table->tail = node;
    ReleaseSRWLockExclusive(&table->lock);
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

/* The next message of the queue, paint requests included. false when nothing is
   waiting: a mock queue never blocks. */
static bool mock_next(MockWindows* table, MSG* out, HWND hwnd, UINT lo, UINT hi, bool remove)
{
    AcquireSRWLockExclusive(&table->lock);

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
            ReleaseSRWLockExclusive(&table->lock);
            return true;
        }
        prev = node;
        node = node->next;
    }

    /* The system generates paint requests instead of having them posted: a
       window with a dirty client area asks for WM_PAINT when nothing else waits. */
    for (size_t i = 0; i < table->count; ++i) {
        MockWindow* m = table->windows[i];
        if (!m || !m->paint) continue;
        if (hwnd && m->self != hwnd && !mock_descendant(table, hwnd, m->self)) continue;
        out->hwnd    = m->self;
        out->message = WM_PAINT;
        out->wParam  = 0;
        out->lParam  = 0;
        if (remove) m->paint = false;
        ReleaseSRWLockExclusive(&table->lock);
        return true;
    }

    if (table->quit) {
        table->quit = false;
        out->hwnd    = NULL;
        out->message = WM_QUIT;
        out->wParam  = 0;
        out->lParam  = 0;
        ReleaseSRWLockExclusive(&table->lock);
        return true;
    }

    ReleaseSRWLockExclusive(&table->lock);
    SetLastError(ERROR_SUCCESS);
    return false;
}

static LRESULT mock_deliver(MockWindow* m, UINT msg, WPARAM wp, LPARAM lp)
{
    return m->proc(m->self, msg, wp, lp);
}

/* The answers the system itself gives to messages a window does not handle,
   stock controls included. */
static LRESULT CALLBACK mock_defproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    MockWindow* m = mock_window(NULL, hwnd);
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
            m->title = wide_copy((LPCWSTR)wp);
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

        case BM_SETCHECK: m->check = (int)wp; return 0;
        case BM_GETCHECK: return (LRESULT)m->check;
        case BM_GETSTATE: return 0;
        case BM_CLICK:
            if (m->parent) mock_queue(table, m->parent, WM_COMMAND, MAKEWPARAM(m->id, BN_CLICKED), 0);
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
            /* An arrow key steps a track bar by its line size and reports the
               move to the window that owns the control. */
            if (m->cls && wcscmp(m->cls, TRACKBAR_CLASSW) == 0 && m->hi > m->lo) {
                int step = m->line ? m->line : 1;
                int pos = m->pos;
                if ((int)wp == VK_LEFT || (int)wp == VK_UP)        pos -= step;
                else if ((int)wp == VK_RIGHT || (int)wp == VK_DOWN) pos += step;
                else return 0;
                if (pos < m->lo) pos = m->lo;
                if (pos > m->hi) pos = m->hi;
                m->pos = pos;
                if (m->parent) mock_queue(table, m->parent, WM_HSCROLL,
                                         MAKEWORD(SB_THUMBPOSITION, (WORD)pos), 0);
            }
            return 0;
        }

        case WM_LBUTTONUP: {
            /* A click on a track bar pulls the thumb to the pointer. */
            if (m->cls && wcscmp(m->cls, TRACKBAR_CLASSW) == 0 && m->hi > m->lo) {
                int cw = mock_client_width(m);
                if (cw > 0) {
                    int px = (int)(short)LOWORD(lp);
                    if (px < 0) px = 0;
                    if (px > cw - 1) px = cw - 1;
                    int pos = m->lo + (int)((long long)px * (m->hi - m->lo) / cw);
                    m->pos = pos;
                    if (m->parent) mock_queue(table, m->parent, WM_HSCROLL,
                                             MAKEWORD(SB_THUMBPOSITION, (WORD)pos), 0);
                }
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
    if (m->dib) { gle_warnif(!SelectObject(m->dc, NULL)); gle_warnif(!DeleteObject(m->dib)); }
    if (m->dc)  { gle_warnif(!DeleteDC(m->dc)); }
    for (int i = 0; i < m->item_count; ++i) free(m->items[i]);
    free(m->items);
    free(m->title);
    free(m->cls);
    DBG_memset(m, sizeof(*m));
    free(m);
}

static BOOL mock_destroy(MockWindows* table, MockWindow* m)
{
    HWND self = m->self;
    mock_deliver(m, WM_DESTROY, 0, 0);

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
    MockWindows* table = app->mock;
    if (!table) return;

    printf("[dbg] mock_release created=%zu freed=%zu queued=%zu dequeued=%zu\n",
           table->created, table->freed, table->queued, table->dequeued);
    fflush(stdout);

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
    free(table->windows);
    free(table);
    app->mock = NULL;
}

/* ------------------------------------------------------- wrapped calls */

HWND mock_CreateWindowExW(Application* app, DWORD exstyle, LPCWSTR cls, LPCWSTR title,
                          DWORD style, int X, int Y, int W, int H, HWND parent,
                          HMENU menu, HINSTANCE instance, LPVOID param)
{
    (void)instance;
    Application* owner = mock_app(app);
    MockWindows* table = mock_table(owner);
    if (!owner || !table) { SetLastError(ERROR_OUTOFMEMORY); return NULL; }

    WNDPROC proc = mock_class_proc(cls);

    MockWindow* m = (MockWindow*)heap_alloc_zero(sizeof(MockWindow));
    if (!m) { SetLastError(ERROR_OUTOFMEMORY); return NULL; }

    m->app     = owner;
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

    AcquireSRWLockExclusive(&table->lock);
    if (table->space <= table->count) {
        size_t want = table->space ? table->space * 2 : 16;
        MockWindow** grown = (MockWindow**)realloc(table->windows, want * sizeof(MockWindow*));
        if (!grown) {
            ReleaseSRWLockExclusive(&table->lock);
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
    ReleaseSRWLockExclusive(&table->lock);

    mock_rebuffer(m);

    mock_deliver(m, WM_CREATE, 0, (LPARAM)param);
    if ((style & WS_VISIBLE) || m->parent) {
        mock_deliver(m, WM_SIZE, 0, MAKELONG(mock_client_width(m), mock_client_height(m)));
    }
    return m->self;
}

BOOL mock_DestroyWindow(Application* app, HWND hwnd)
{
    MockWindow* m = mock_window(app, hwnd);
    if (!m) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    return mock_destroy(m->app->mock, m);
}

BOOL mock_ShowWindow(Application* app, HWND hwnd, int cmd)
{
    MockWindow* m = mock_window(app, hwnd);
    if (!m) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }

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
    if (!was_visible && (m->style & WS_VISIBLE)) {
        mock_deliver(m, WM_SIZE, 0, MAKELONG(mock_client_width(m), mock_client_height(m)));
    }
    return was_visible ? TRUE : FALSE;
}

LONG_PTR mock_GetWindowLongPtrW(Application* app, HWND hwnd, int index)
{
    MockWindow* m = mock_window(app, hwnd);
    if (!m) { SetLastError(ERROR_INVALID_HANDLE); return 0; }

    switch (index) {
        case GWL_STYLE:       return (LONG_PTR)m->style;
        case GWL_EXSTYLE:     return (LONG_PTR)m->exstyle;
        case GWLP_WNDPROC:    return (LONG_PTR)m->proc;
        case GWLP_USERDATA:   return m->userdata;
        case GWL_ID:          return (LONG_PTR)m->id;
        default:              SetLastError(ERROR_INVALID_PARAMETER); return 0;
    }
}

LONG_PTR mock_SetWindowLongPtrW(Application* app, HWND hwnd, int index, LONG_PTR value)
{
    MockWindow* m = mock_window(app, hwnd);
    if (!m) { SetLastError(ERROR_INVALID_HANDLE); return 0; }

    LONG_PTR old = 0;
    switch (index) {
        case GWL_STYLE:
            old = (LONG_PTR)m->style;
            m->style = (DWORD)value;
            m->enabled = !(m->style & WS_DISABLED);
            mock_measure_frame(m);
            mock_rebuffer(m);
            return old;
        case GWL_EXSTYLE:
            old = (LONG_PTR)m->exstyle;
            m->exstyle = (DWORD)value;
            return old;
        case GWLP_WNDPROC:
            old = (LONG_PTR)m->proc;
            m->proc = (WNDPROC)value;
            return old;
        case GWLP_USERDATA:
            old = m->userdata;
            m->userdata = value;
            return old;
        case GWL_ID:
            old = (LONG_PTR)m->id;
            m->id = (UINT)value;
            return old;
        default:
            SetLastError(ERROR_INVALID_PARAMETER);
            return 0;
    }
}

BOOL mock_SetWindowPos(Application* app, HWND hwnd, HWND after, int X, int Y,
                       int W, int H, UINT flags)
{
    MockWindow* m = mock_window(app, hwnd);
    if (!m) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    MockWindows* table = m->app->mock;

    int old_x = m->x, old_y = m->y, old_w = m->w, old_h = m->h;
    if (!(flags & SWP_NOMOVE)) { m->x = X; m->y = Y; }
    if (!(flags & SWP_NOSIZE)) { m->w = W; m->h = H; }
    if (flags & SWP_SHOWWINDOW)  m->style |= WS_VISIBLE;
    if (flags & SWP_HIDEWINDOW)  m->style &= ~(DWORD)WS_VISIBLE;
    if (flags & SWP_FRAMECHANGED) mock_measure_frame(m);
    mock_clamp_size(m);

    if (!(flags & SWP_NOZORDER) && m->parent) {
        AcquireSRWLockExclusive(&table->lock);
        mock_reorder(table, m, after);
        ReleaseSRWLockExclusive(&table->lock);
    }

    mock_rebuffer(m);

    if (m->w != old_w || m->h != old_h)
        mock_deliver(m, WM_SIZE, 0, MAKELONG(mock_client_width(m), mock_client_height(m)));
    if (m->x != old_x || m->y != old_y)
        mock_deliver(m, WM_MOVE, 0, MAKELONG(m->x, m->y));
    if (!(flags & SWP_NOREDRAW)) mock_invalidate(m, NULL);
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
    MockWindow* m = mock_window(app, hwnd);
    if (!m || !rect) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    mock_outer_rect(m, rect);
    return TRUE;
}

BOOL mock_GetClientRect(Application* app, HWND hwnd, LPRECT rect)
{
    MockWindow* m = mock_window(app, hwnd);
    if (!m || !rect) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    rect->left = 0;
    rect->top  = 0;
    rect->right = mock_client_width(m);
    rect->bottom = mock_client_height(m);
    return TRUE;
}

BOOL mock_SetWindowTextW(Application* app, HWND hwnd, LPCWSTR text)
{
    MockWindow* m = mock_window(app, hwnd);
    if (!m) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    free(m->title);
    m->title = wide_copy(text);
    return TRUE;
}

int mock_GetWindowTextW(Application* app, HWND hwnd, LPWSTR out, int max)
{
    MockWindow* m = mock_window(app, hwnd);
    if (!m || !out || max <= 0) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
    int taken = m->title ? (int)wcslen(m->title) : 0;
    if (taken > max - 1) taken = max - 1;
    if (taken > 0) memcpy(out, m->title, (size_t)taken * sizeof(wchar_t));
    out[taken] = 0;
    return taken;
}

int mock_GetWindowTextLengthW(Application* app, HWND hwnd)
{
    MockWindow* m = mock_window(app, hwnd);
    if (!m) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
    return (int)(m->title ? wcslen(m->title) : 0);
}

BOOL mock_InvalidateRect(Application* app, HWND hwnd, CONST RECT* rect, BOOL erase)
{
    MockWindow* m = mock_window(app, hwnd);
    if (!m) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    mock_invalidate(m, rect);
    (void)erase;
    return TRUE;
}

BOOL mock_RedrawWindow(Application* app, HWND hwnd, CONST RECT* update, HRGN region, UINT flags)
{
    MockWindow* m = mock_window(app, hwnd);
    if (!m) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    (void)region;

    if (flags & RDW_INVALIDATE) mock_invalidate(m, update);
    if (flags & RDW_ALLCHILDREN) {
        MockWindows* table = m->app->mock;
        for (HWND child = m->first_child; child; ) {
            MockWindow* c = mock_at(table, child);
            if (!c) break;
            mock_invalidate(c, update);
            child = c->next;
        }
    }
    if (flags & RDW_UPDATENOW) {
        m->paint = false;
        mock_deliver(m, WM_PAINT, 0, 0);
    }
    return TRUE;
}

HDC mock_BeginPaint(Application* app, HWND hwnd, PAINTSTRUCT* paint)
{
    MockWindow* m = mock_window(app, hwnd);
    if (!m || !paint) { SetLastError(ERROR_INVALID_HANDLE); return NULL; }

    mock_rebuffer(m);
    paint->hdc     = m->dc;
    paint->fErase  = FALSE;
    paint->rcPaint = m->paint ? m->paint_rect : (RECT){ 0, 0, 0, 0 };
    paint->fRestore = paint->fIncUpdate = 0;
    m->paint = false;
    if (!m->dc) { SetLastError(ERROR_INVALID_HANDLE); return NULL; }
    return m->dc;
}

BOOL mock_EndPaint(Application* app, HWND hwnd, CONST PAINTSTRUCT* paint)
{
    (void)paint;
    if (!mock_window(app, hwnd)) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    return TRUE;
}

LRESULT mock_DefWindowProcW(Application* app, HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    (void)app;
    return mock_defproc(hwnd, msg, wp, lp);
}

LRESULT mock_CallWindowProcW(Application* app, WNDPROC proc, HWND hwnd, UINT msg,
                             WPARAM wp, LPARAM lp)
{
    if (!proc) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
    (void)app;
    return proc(hwnd, msg, wp, lp);
}

BOOL mock_PostMessageW(Application* app, HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    MockWindows* table = mock_table(mock_app(app));
    if (!table) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    if (hwnd && !mock_window(app, hwnd)) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    if (msg == WM_QUIT) table->quit = true;
    mock_queue(table, hwnd, msg, wp, lp);
    return TRUE;
}

LRESULT mock_SendMessageW(Application* app, HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    MockWindow* m = mock_window(app, hwnd);
    if (!m) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
    return mock_deliver(m, msg, wp, lp);
}

BOOL mock_GetMessageW(Application* app, MSG* msg, HWND hwnd, UINT lo, UINT hi)
{
    MockWindows* table = mock_table(mock_app(app));
    if (!table || !msg) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    return mock_next(table, msg, hwnd, lo, hi, true) ? TRUE : FALSE;
}

BOOL mock_PeekMessageW(Application* app, MSG* msg, HWND hwnd, UINT lo, UINT hi, UINT remove)
{
    MockWindows* table = mock_table(mock_app(app));
    if (!table || !msg) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    return mock_next(table, msg, hwnd, lo, hi, (remove & PM_NOREMOVE) == 0) ? TRUE : FALSE;
}

LRESULT mock_DispatchMessageW(Application* app, CONST MSG* msg)
{
    if (!msg) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
    MockWindow* m = mock_window(app, msg->hwnd);
    if (!m) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
    return mock_deliver(m, msg->message, msg->wParam, msg->lParam);
}

HWND mock_GetWindow(Application* app, HWND hwnd, UINT cmd)
{
    MockWindow* m = mock_window(app, hwnd);
    if (!m) return NULL;

    switch (cmd) {
        case GW_CHILD:     return m->first_child;
        case GW_HWNDNEXT:  return m->next;
        case GW_HWNDPREV:  return m->prev;
        case GW_HWNDFIRST: {
            MockWindows* table = m->app->mock;
            HWND cur = m->self;
            while (mock_at(table, cur)->prev) cur = mock_at(table, cur)->prev;
            return cur;
        }
        case GW_HWNDLAST: {
            MockWindows* table = m->app->mock;
            HWND cur = m->self;
            while (mock_at(table, cur)->next) cur = mock_at(table, cur)->next;
            return cur;
        }
        default:           return NULL;
    }
}

HWND mock_GetParent(Application* app, HWND hwnd)
{
    MockWindow* m = mock_window(app, hwnd);
    return m ? m->parent : NULL;
}

BOOL mock_IsWindow(Application* app, HWND hwnd)
{
    return mock_window(app, hwnd) != NULL;
}

BOOL mock_IsWindowVisible(Application* app, HWND hwnd)
{
    MockWindow* m = mock_window(app, hwnd);
    if (!m) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    return (m->style & WS_VISIBLE) ? TRUE : FALSE;
}

BOOL mock_IsWindowEnabled(Application* app, HWND hwnd)
{
    MockWindow* m = mock_window(app, hwnd);
    if (!m) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    return m->enabled ? TRUE : FALSE;
}

BOOL mock_EnableWindow(Application* app, HWND hwnd, BOOL enable)
{
    MockWindow* m = mock_window(app, hwnd);
    if (!m) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    BOOL was = m->enabled ? TRUE : FALSE;
    m->enabled = enable ? true : false;
    if (enable) m->style &= ~(DWORD)WS_DISABLED;
    else        m->style |= WS_DISABLED;
    return was;
}

BOOL mock_IsChild(Application* app, HWND parent, HWND child)
{
    MockWindow* p = mock_window(app, parent);
    MockWindow* c = mock_window(app, child);
    if (!p || !c) return FALSE;
    return mock_descendant(p->app->mock, parent, child) ? TRUE : FALSE;
}

BOOL mock_IsIconic(Application* app, HWND hwnd)
{
    MockWindow* m = mock_window(app, hwnd);
    if (!m) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    return m->iconic ? TRUE : FALSE;
}

BOOL mock_GetWindowPlacement(Application* app, HWND hwnd, WINDOWPLACEMENT* place)
{
    MockWindow* m = mock_window(app, hwnd);
    if (!m || !place) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }

    memset(place, 0, sizeof(*place));
    place->length = sizeof(WINDOWPLACEMENT);
    place->flags  = 0;
    place->showCmd = m->iconic ? SW_SHOWMINIMIZED : (m->maximized ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL);
    mock_outer_rect(m, &place->rcNormalPosition);
    return TRUE;
}

HWND mock_GetFocus(Application* app)
{
    MockWindows* table = mock_table(mock_app(app));
    return table ? table->focus : NULL;
}

HWND mock_SetFocus(Application* app, HWND hwnd)
{
    MockWindows* table = mock_table(mock_app(app));
    if (!table) { SetLastError(ERROR_INVALID_HANDLE); return NULL; }
    HWND old = table->focus;
    table->focus = mock_window(app, hwnd) ? hwnd : NULL;
    if (table->focus) mock_deliver(mock_window(app, table->focus), WM_SETFOCUS, 0, 0);
    return old;
}

HWND mock_SetCapture(Application* app, HWND hwnd)
{
    MockWindows* table = mock_table(mock_app(app));
    if (!table) { SetLastError(ERROR_INVALID_HANDLE); return NULL; }
    HWND old = table->capture;
    table->capture = mock_window(app, hwnd) ? hwnd : NULL;
    return old;
}

DWORD mock_GetWindowThreadProcessId(Application* app, HWND hwnd, LPDWORD process)
{
    if (!mock_window(app, hwnd)) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
    if (process) *process = GetCurrentProcessId();
    return GetCurrentThreadId();
}

BOOL mock_ClientToScreen(Application* app, HWND hwnd, LPPOINT point)
{
    MockWindow* m = mock_window(app, hwnd);
    if (!m || !point) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    int ox, oy;
    mock_client_origin(m, &ox, &oy);
    point->x = ox + point->x;
    point->y = oy + point->y;
    return TRUE;
}

BOOL mock_ScreenToClient(Application* app, HWND hwnd, LPPOINT point)
{
    MockWindow* m = mock_window(app, hwnd);
    if (!m || !point) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    int ox, oy;
    mock_client_origin(m, &ox, &oy);
    point->x -= ox;
    point->y -= oy;
    return TRUE;
}

HWND mock_WindowFromPoint(Application* app, POINT point)
{
    MockWindows* table = mock_table(mock_app(app));
    if (!table) return NULL;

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
    return best;
}

int mock_MapWindowPoints(Application* app, HWND from, HWND to, LPPOINT points, UINT count)
{
    MockWindow* src = mock_window(app, from);
    MockWindow* dst = mock_window(app, to);
    if (!dst || !points) { SetLastError(ERROR_INVALID_HANDLE); return 0; }

    int sx = 0, sy = 0;
    if (src) mock_client_origin(src, &sx, &sy);

    int tx = 0, ty = 0;
    mock_client_origin(dst, &tx, &ty);

    for (UINT i = 0; i < count; ++i) {
        points[i].x += sx - tx;
        points[i].y += sy - ty;
    }
    return (int)count;
}

BOOL mock_SetForegroundWindow(Application* app, HWND hwnd)
{
    if (!mock_window(app, hwnd)) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    return TRUE;
}

int mock_ScrollWindowEx(Application* app, HWND hwnd, int dx, int dy,
                        CONST RECT* scroll, CONST RECT* clip, HRGN region,
                        LPRECT update, UINT flags)
{
    (void)region; (void)flags;
    MockWindow* m = mock_window(app, hwnd);
    if (!m) { SetLastError(ERROR_INVALID_HANDLE); return 0; }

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
    return 1;
}

int mock_SetScrollInfo(Application* app, HWND hwnd, int bar, CONST SCROLLINFO* info, BOOL redraw)
{
    MockWindow* m = mock_window(app, hwnd);
    if (!m || !info || bar < 0 || bar > 1) { SetLastError(ERROR_INVALID_HANDLE); return 0; }

    SCROLLINFO* slot = &m->scroll[bar];
    if (info->fMask & SIF_RANGE)   { slot->nMin = info->nMin; slot->nMax = info->nMax; }
    if (info->fMask & SIF_PAGE)    slot->nPage = info->nPage;
    if (info->fMask & SIF_POS)     slot->nPos  = info->nPos;
    if ((info->fMask & SIF_RANGE) && !info->nPage && !info->nMax) slot->nMax = 0;
    (void)redraw;
    return 1;
}

BOOL mock_GetScrollInfo(Application* app, HWND hwnd, int bar, SCROLLINFO* info)
{
    MockWindow* m = mock_window(app, hwnd);
    if (!m || !info || bar < 0 || bar > 1) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }

    const SCROLLINFO* slot = &m->scroll[bar];
    info->cbSize = sizeof(SCROLLINFO);
    info->fMask  = SIF_ALL;
    info->nMin   = slot->nMin;
    info->nMax   = slot->nMax;
    info->nPage  = slot->nPage;
    info->nPos   = slot->nPos;
    info->nTrackPos = slot->nPos;
    return TRUE;
}

/* The scroll bars a style asks for, as rectangles and a thumb position. */
BOOL mock_GetScrollBarInfo(Application* app, HWND hwnd, LONG object, SCROLLBARINFO* info)
{
    MockWindow* m = mock_window(app, hwnd);
    if (!m || !info) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }

    bool vertical = (object == OBJID_VSCROLL);
    if (!vertical && object != OBJID_HSCROLL) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    if (vertical ? !(m->style & WS_VSCROLL) : !(m->style & WS_HSCROLL)) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }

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
    return TRUE;
}

UINT mock_GetDpiForWindow(Application* app, HWND hwnd)
{
    (void)hwnd;
    if (!mock_app(app)) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
    return GetDpiForSystem();
}

HDC mock_GetDC(Application* app, HWND hwnd)
{
    MockWindow* m = mock_window(app, hwnd);
    if (!m) { SetLastError(ERROR_INVALID_HANDLE); return NULL; }
    mock_rebuffer(m);
    if (!m->dc) { SetLastError(ERROR_INVALID_HANDLE); return NULL; }
    return m->dc;
}

int mock_ReleaseDC(Application* app, HWND hwnd, HDC dc)
{
    MockWindow* m = mock_window(app, hwnd);
    if (!m || m->dc != dc) return 0;
    return 1;
}

HMONITOR mock_MonitorFromWindow(Application* app, HWND hwnd, DWORD flags)
{
    MockWindow* m = mock_window(app, hwnd);
    if (!m) { SetLastError(ERROR_INVALID_HANDLE); return NULL; }
    POINT at = { m->x, m->y };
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
    if (!mock_window(app, hwnd)) { SetLastError(ERROR_INVALID_HANDLE); return NULL; }
    mock_SetWindowPos(app, hwnd, after, x, y, cx, cy, flags);
    return defer;
}

int mock_GetClassNameW(Application* app, HWND hwnd, LPWSTR out, int max)
{
    MockWindow* m = mock_window(app, hwnd);
    if (!m || !out || max <= 0) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
    int taken = m->cls ? (int)wcslen(m->cls) : 0;
    if (taken > max - 1) taken = max - 1;
    if (taken > 0) memcpy(out, m->cls, (size_t)taken * sizeof(wchar_t));
    out[taken] = 0;
    return taken;
}

int mock_MessageBoxW(Application* app, HWND hwnd, LPCWSTR text, LPCWSTR caption, UINT type)
{
    (void)type;
    Application* owner = mock_app(app);
    if (!owner) { SetLastError(ERROR_INVALID_HANDLE); return IDOK; }
    (void)hwnd;

    char* note = heap_format("%s: %s", caption ? caption : L"", text ? text : L"");
    if (!note) { SetLastError(ERROR_OUTOFMEMORY); return IDOK; }
    free(owner->last_confirm);
    owner->last_confirm = note;
    owner->confirm_count++;
    return owner->confirm_answer ? IDYES : IDNO;
}

#endif // !WITHOUT_TESTS
