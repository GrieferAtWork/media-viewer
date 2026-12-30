#include "../application_windows.h"
#include "../definc.h"

#include "ui_about.h"

#include <string.h>
#include <stdlib.h>

#include "../window.h"
#include "../icons.h"
#include "../config.h"
#include "../util.h"
#include "../stubs.h"

/* --------------------------------------------------------------------------
 * The About window: the application icon, the application name, the build stamp
 * and the third-party notices in a scrollable text area. Only the header band
 * (icon + name + stamp) is composited, into an off-screen DIB the size of the
 * band, and blitted on WM_PAINT; the rest of the client area is filled with the
 * display background. The notices sit in a standard read-only multiline edit
 * control with a vertical scrollbar, so every resize re-flows them. Geometry
 * follows the window's DPI, colours and fonts come from the config.
 * doc/rendering.md.
 * -------------------------------------------------------------------------- */

static const wchar_t ABOUT_CLASS[] = L"MediaViewerAboutWindowClass";

/* Header geometry in logical (96 dpi) pixels. */
#define ABOUT_CLIENT_W_LOGICAL 480   /* client size the window opens at */
#define ABOUT_CLIENT_H_LOGICAL 360
#define ABOUT_ICON_LOGICAL     64    /* the icon's box */
#define ABOUT_PAD_LOGICAL      12    /* clearance at every window edge */
#define ABOUT_GAP_LOGICAL      10    /* between the icon and the header text */
#define ABOUT_LINE_LOGICAL     4     /* between the name and the stamp */
#define ABOUT_NAME_EXTRA       4     /* the name is the ui font plus this */

struct AboutWindow {
    HWND           _hwnd;         /* [1..1] the About window */
    HWND           _notices;      /* [0..1] [owned] the scrollable notice area */
    WNDPROC        _notices_proc; /* [1..1] original window proc for _notices */
    Application*   _app;          /* [1..1] [const] the app this window belongs to */
    HFONT          _name_font;    /* [1..1] [owned] remade when the DPI changes */
    HFONT          _stamp_font;   /* [1..1] [owned] */
    HFONT          _notice_font;  /* [1..1] [owned] */
    HBRUSH         _bg_brush;     /* [1..1] [owned] the display background */
    COLORREF       _bg;           /* the colour _bg_brush paints */
    HDC            _band_dc;      /* [1..1] [owned] the DC that selects _band_dib */
    HBITMAP        _band_dib;     /* [0..1] [owned] the composited header band */
    unsigned char* _band_bits;    /* [valid_if(_band_dib)] _band_w * _band_h * 4 bytes, DIB-owned */
    int            _band_w;       /* [valid_if(_band_dib)] the band's size */
    int            _band_h;
    int            _icon_size;    /* device px the icon occupies */
    int            _pad;          /* device px between window edge and content */
};

static int smaller(int a, int b) { return a < b ? a : b; }
static int larger(int a, int b)  { return a > b ? a : b; }

#define WIDEN2(x) L##x
#define WIDEN(x) WIDEN2(x)

static const wchar_t about_name[]  = L"Media Viewer";
static const wchar_t about_stamp[] =
L"built " WIDEN(__DATE__) L" " WIDEN(__TIME__) L"\r\n"
L"\r\n"
L"Copyright (C) 2026 Griefer@Work";

static HFONT make_font(UINT dpi, int logical_size, const char* name)
{
    wchar_t* wide = wide_from_utf8(name ? name : "Segoe UI");
    HFONT font = CreateFontW(-dpi_scale(logical_size, dpi), 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                             wide ? wide : L"Segoe UI");
    free(wide);
    return font;
}

/* The notices: the TEXT resource res.rc folds into the executable. */
static wchar_t* notice_text(void)
{
    HMODULE    exe = GetModuleHandleW(NULL);
    HRSRC      res = FindResourceW(exe, MAKEINTRESOURCEW(RID_ABOUT_NOTICES), L"TEXT");
    HGLOBAL    data = res ? LoadResource(exe, res) : NULL;
    const char* src = data ? (const char*)LockResource(data) : NULL;
    DWORD      len  = data ? SizeofResource(exe, res) : 0;

    if (!src || len == 0) {
        util_set_error("the third-party notices embedded in the executable are missing or empty");
        return NULL;
    }
    char* nul_terminated = heap_dup_n(src, (size_t)len);
    if (!nul_terminated) {
        util_set_error("out of memory for the third-party notices");
        return NULL;
    }
    wchar_t* wide = wide_from_utf8(nul_terminated);
    free(nul_terminated);
    if (!wide) util_set_error("the third-party notices are not valid UTF-8");
    return wide;
}

/* Fonts depend on DPI and config only: made once, remade when the DPI changes. */
static bool make_fonts(AboutWindow* a)
{
    app_assert(a->_hwnd != NULL);
    app_assert(a->_notices != NULL);

    const Config* c = app_config(a->_app);
    UINT dpi = app_GetDpiForWindow(a->_app, a->_hwnd);

    if (a->_name_font)   gle_warnif(!DeleteObject(a->_name_font));
    if (a->_stamp_font)  gle_warnif(!DeleteObject(a->_stamp_font));
    if (a->_notice_font) gle_warnif(!DeleteObject(a->_notice_font));

    a->_name_font   = make_font(dpi, c->ui_font_size + ABOUT_NAME_EXTRA, c->ui_font_name);
    a->_stamp_font  = make_font(dpi, c->ui_font_size, c->ui_font_name);
    a->_notice_font = make_font(dpi, c->font_size, c->font_name);

    if (!a->_name_font || !a->_stamp_font || !a->_notice_font) {
        util_set_error("could not create the About window's fonts");
        return false;
    }
    app_SendMessageW(a->_app, a->_notices, WM_SETFONT, (WPARAM)a->_notice_font, TRUE);
    return true;
}

/* Height `text` needs when wrapped into a column `text_w` wide, with the font
 * currently selected in `dc`. Nothing is drawn. */
static int wrapped_text_height(HDC dc, const wchar_t* text, int text_w)
{
    RECT r = { 0, 0, text_w, 0 };
    int h = DrawTextW(dc, text, -1, &r, DT_LEFT | DT_WORDBREAK | DT_CALCRECT);
    return h > 0 ? h : 1;
}

/* Recompute everything for the current client size: the icon's box, the header
 * band, the band's contents and the notice area below it. */
static void about_layout(AboutWindow* a)
{
    app_assert(a != NULL);
    app_assert(a->_band_dc != NULL);
    app_assert(a->_name_font != NULL);
    app_assert(a->_notice_font != NULL);

    RECT client;
    if (!app_GetClientRect(a->_app, a->_hwnd, &client)) return;
    int w = client.right - client.left;
    int h = client.bottom - client.top;
    if (w < 1 || h < 1) return;

    const Config* c = app_config(a->_app);
    UINT dpi = app_GetDpiForWindow(a->_app, a->_hwnd);
    a->_pad = dpi_scale(ABOUT_PAD_LOGICAL, dpi);

    COLORREF bg = RGB(color_bgr_getr(c->display_bg), color_bgr_getg(c->display_bg),
                      color_bgr_getb(c->display_bg));
    if (bg != a->_bg || !a->_bg_brush) {
        if (a->_bg_brush) gle_warnif(!DeleteObject(a->_bg_brush));
        a->_bg_brush = CreateSolidBrush(bg);
        gle_warnif(!a->_bg_brush);
        a->_bg = bg;
    }

    /* The icon never takes more than a third of either dimension. */
    int icon = smaller(dpi_scale(ABOUT_ICON_LOGICAL, dpi), smaller(w, h) / 3);
    a->_icon_size = icon > 0 ? icon : 1;

    int text_x   = a->_pad + a->_icon_size + dpi_scale(ABOUT_GAP_LOGICAL, dpi);
    int text_w   = larger(1, w - text_x - a->_pad);
    int line_gap = dpi_scale(ABOUT_LINE_LOGICAL, dpi);

    gle_warnif(SelectObject(a->_band_dc, a->_name_font) == HGDI_ERROR);
    int name_h  = wrapped_text_height(a->_band_dc, about_name, text_w);
    gle_warnif(SelectObject(a->_band_dc, a->_stamp_font) == HGDI_ERROR);
    int stamp_h = wrapped_text_height(a->_band_dc, about_stamp, text_w);

    /* The band is as tall as the taller of icon and text plus the padding, but
     * never so tall that the notice area leaves the client area. */
    int band_w = w;
    int band_h = smaller(a->_pad + larger(a->_icon_size, name_h + line_gap + stamp_h) + a->_pad,
                         larger(1, h - a->_pad));

    if (a->_band_dib) {
        gle_warnif(!DeleteObject(a->_band_dib));
        a->_band_dib = NULL;
    }
    DBG_memset(&a->_band_bits, sizeof a->_band_bits);
    DBG_memset(&a->_band_w,    sizeof a->_band_w);
    DBG_memset(&a->_band_h,    sizeof a->_band_h);

    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = band_w;
    bmi.bmiHeader.biHeight      = -band_h;   /* top-down */
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    unsigned char* bits = NULL;
    a->_band_dib = CreateDIBSection(NULL, &bmi, DIB_RGB_COLORS, (void**)&bits, NULL, 0);
    if (!a->_band_dib) {
        util_set_error("could not create the About window's header band (%dx%d)", w, h);
    } else {
        a->_band_bits = bits;
        a->_band_w    = band_w;
        a->_band_h    = band_h;
        gle_warnif(SelectObject(a->_band_dc, a->_band_dib) == HGDI_ERROR);

        RECT band = { 0, 0, a->_band_w, a->_band_h };
        gle_warnif(!FillRect(a->_band_dc, &band, a->_bg_brush));

        HICON icon_handle = app_icon_handle(a->_icon_size);
        if (icon_handle)
            DrawIconEx(a->_band_dc, a->_pad, a->_pad, icon_handle,
                       a->_icon_size, a->_icon_size, 0, NULL, DI_NORMAL);

        gle_warnif(SetTextColor(a->_band_dc, RGB(color_bgr_getr(c->text_fg),
                                                 color_bgr_getg(c->text_fg),
                                                 color_bgr_getb(c->text_fg))) == CLR_INVALID);
        gle_warnif(!SetBkMode(a->_band_dc, TRANSPARENT));

        RECT name_rc  = { text_x, a->_pad, text_x + text_w, a->_pad + name_h };
        RECT stamp_rc = { text_x, a->_pad + name_h + line_gap, text_x + text_w, a->_band_h };

        gle_warnif(SelectObject(a->_band_dc, a->_name_font) == HGDI_ERROR);
        gle_warnif(!DrawTextW(a->_band_dc, about_name, -1, &name_rc, DT_LEFT | DT_WORDBREAK));
        gle_warnif(SelectObject(a->_band_dc, a->_stamp_font) == HGDI_ERROR);
        gle_warnif(!DrawTextW(a->_band_dc, about_stamp, -1, &stamp_rc, DT_LEFT | DT_WORDBREAK));
    }

    int notice_w = larger(1, w - 2 * a->_pad);
    int notice_h = larger(1, h - a->_band_h - a->_pad);
    gle_warnif(!app_MoveWindow(a->_app, a->_notices, a->_pad, a->_band_h, notice_w, notice_h, TRUE));
}

/* ---------------------------------------------------------------- open/close */

static LRESULT CALLBACK about_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
static LRESULT CALLBACK notice_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

static bool about_register(void)
{
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = about_proc;
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    gle_warnif(!wc.hCursor);
    wc.hIcon         = app_icon_handle(32);
    wc.lpszClassName = ABOUT_CLASS;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        util_set_error("could not register the About window class");
        return false;
    }
    return true;
}

/* The object behind an About window handle. */
static AboutWindow* about_object(HWND hwnd)
{
    if (!hwnd) return NULL;
    return (AboutWindow*)app_GetWindowLongPtrW(mainthread_try_getapp(), hwnd, GWLP_USERDATA);
}

/* The windows of the dialog, made once: the notice area, the band's DC, the
 * fonts and the first layout. */
static bool create_content(HWND hwnd, AboutWindow* a)
{
    wchar_t* notices = notice_text();
    a->_notices = notices ? app_CreateWindowExW(a->_app, 0, L"EDIT", notices,
                                           WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY,
                                           0, 0, 1, 1, a->_hwnd, NULL, NULL, NULL)
                          : NULL;
    free(notices);

    a->_band_dc = CreateCompatibleDC(NULL);

    if (!a->_notices || !a->_band_dc) {
        util_set_error(a->_notices ? "could not create a DC for the About window's header band"
                                   : "could not create the About window's text area");
        return false;
    }

    (void)app_SetWindowLongPtrW(a->_app, a->_notices, GWLP_USERDATA, (LONG_PTR)a);
    a->_notices_proc = (WNDPROC)app_GetWindowLongPtrW(a->_app, a->_notices, GWLP_WNDPROC);
    (void)app_SetWindowLongPtrW(a->_app, a->_notices, GWLP_WNDPROC, (LONG_PTR)notice_proc);

    if (!make_fonts(a)) return false;

    about_layout(a);

    app_SendMessageW(a->_app, a->_hwnd, WM_SETICON, ICON_SMALL, (WPARAM)app_icon_handle(16));
    app_SendMessageW(a->_app, a->_hwnd, WM_SETICON, ICON_BIG,   (WPARAM)app_icon_handle(32));
    return true;
}

/* The object behind the window: made in WM_CREATE, freed in WM_DESTROY. */
static void about_object_free(AboutWindow* a)
{
    if (!a) return;

    if (a->_band_dc)  gle_warnif(!DeleteDC(a->_band_dc));
    if (a->_band_dib) gle_warnif(!DeleteObject(a->_band_dib));   /* releases _band_bits with it */
    if (a->_bg_brush) gle_warnif(!DeleteObject(a->_bg_brush));
    if (a->_name_font)   gle_warnif(!DeleteObject(a->_name_font));
    if (a->_stamp_font)  gle_warnif(!DeleteObject(a->_stamp_font));
    if (a->_notice_font) gle_warnif(!DeleteObject(a->_notice_font));

    DBG_memset(a, sizeof(*a));
    free(a);
}

/* ESC and F1 close the About window, also while the notice area holds the focus. */
static LRESULT CALLBACK notice_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    AboutWindow* a = (AboutWindow*)app_GetWindowLongPtrW(mainthread_try_getapp(), hwnd, GWLP_USERDATA);
    if (!a) return app_DefWindowProcW(mainthread_try_getapp(), hwnd, msg, wp, lp);
    if (msg == WM_KEYDOWN && (wp == VK_ESCAPE || wp == VK_F1)) {
        about_window_close(a);
        return 0;
    }
    return app_CallWindowProcW(a->_app, a->_notices_proc, hwnd, msg, wp, lp);
}

static LRESULT CALLBACK about_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    /* WM_CREATE carries a CREATESTRUCT, not the lpParam itself: the app this
     * window belongs to is its lpCreateParams member. */
    if (msg == WM_CREATE) {
        const CREATESTRUCTW* cs = (const CREATESTRUCTW*)lp;
        AboutWindow* me = (AboutWindow*)calloc(1, sizeof(AboutWindow));
        if (!me) { util_set_error("out of memory for the About window"); return -1; }
        me->_hwnd = hwnd;
        me->_app  = (Application*)cs->lpCreateParams;
        if (!me->_app) { util_set_error("the About window has no app"); about_object_free(me); return -1; }
        (void)app_SetWindowLongPtrW(me->_app, hwnd, GWLP_USERDATA, (LONG_PTR)me);
        if (!create_content(hwnd, me)) { about_object_free(me); return -1; }
        return 0;
    }

    AboutWindow* a = (AboutWindow*)app_GetWindowLongPtrW(mainthread_try_getapp(), hwnd, GWLP_USERDATA);

    switch (msg) {
        case WM_SIZE:
            if (a) about_layout(a);
            return 0;

        case WM_DPICHANGED: {
            if (!a) return 0;
            const RECT* suggested = (const RECT*)lp;
            make_fonts(a);                       /* the new DPI needs new fonts */
            gle_warnif(!app_SetWindowPos(mainthread_try_getapp(), hwnd, NULL, suggested->left, suggested->top,
                                     suggested->right - suggested->left,
                                     suggested->bottom - suggested->top,
                                     SWP_NOZORDER | SWP_NOACTIVATE));   /* -> WM_SIZE -> layout */
            about_layout(a);                     /* also when the size stayed put */
            return 0;
        }

        case WM_ERASEBKGND:
            return 1;   /* WM_PAINT fills the client area itself */

        case WM_PAINT: {
            if (!a) return app_DefWindowProcW(mainthread_try_getapp(), hwnd, msg, wp, lp);
            PAINTSTRUCT ps;
            HDC dc = app_BeginPaint(mainthread_try_getapp(), hwnd, &ps);
            gle_warnif(!dc);

            if (a->_bg_brush) gle_warnif(!FillRect(dc, &ps.rcPaint, a->_bg_brush));
            if (a->_band_dib) gle_warnif(!BitBlt(dc, 0, 0, a->_band_w, a->_band_h, a->_band_dc, 0, 0, SRCCOPY));

            app_EndPaint(mainthread_try_getapp(), hwnd, &ps);
            return 0;
        }

        /* The notice area is a read-only control: paint it in the window's own
         * colours instead of the system's white. */
        case WM_CTLCOLORSTATIC: {
            if (a && a->_bg_brush) {
                const Config* c = app_config(a->_app);
                gle_warnif(SetTextColor((HDC)wp, RGB(color_bgr_getr(c->text_fg),
                                                     color_bgr_getg(c->text_fg),
                                                     color_bgr_getb(c->text_fg))) == CLR_INVALID);
                gle_warnif(SetBkColor((HDC)wp, a->_bg) == CLR_INVALID);
                return (LRESULT)a->_bg_brush;
            }
            break;
        }

        case WM_KEYDOWN:
            if (a && (wp == VK_ESCAPE || wp == VK_F1)) {
                about_window_close(a);
                return 0;
            }
            break;

        case WM_CLOSE:
            /* Closing goes through the object, which owns this window. */
            if (a) about_window_close(a);
            else   gle_warnif(!app_DestroyWindow(mainthread_try_getapp(), hwnd));
            return 0;

        case WM_DESTROY:
            /* The object the window was built from goes with it; the notice area
             * loses its handle first, so its own WM_DESTROY cannot use a freed
             * object. The message loop belongs to the main window. */
            if (a) {
                (void)app_SetWindowLongPtrW(mainthread_try_getapp(), a->_notices, GWLP_USERDATA, 0);
                about_object_free(a);
            }
            (void)app_SetWindowLongPtrW(mainthread_try_getapp(), hwnd, GWLP_USERDATA, 0);
            return 0;
    }
    return app_DefWindowProcW(mainthread_try_getapp(), hwnd, msg, wp, lp);
}

HWND about_window_create(Application* app, Window* owner)
{
    app_assert(app != NULL);
    app_assert(owner != NULL);

    HWND parent = window_handle(owner);
    if (!parent) {
        util_set_error("the About window has no owner window");
        return NULL;
    }

    if (!about_register()) return NULL;

    UINT dpi = window_dpi(owner);

    HWND h = app_CreateWindowExW(app, 0, ABOUT_CLASS, about_name,
                             WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                             CW_USEDEFAULT, CW_USEDEFAULT,
                             dpi_scale(ABOUT_CLIENT_W_LOGICAL, dpi),
                             dpi_scale(ABOUT_CLIENT_H_LOGICAL, dpi),
                             parent, NULL, NULL, app);
    if (!h) {
        char* why = win_error_text(GetLastError());
        util_set_error("could not create the About window (%s)", why);
        free(why);
        return NULL;
    }
    return h;
}

AboutWindow* about_window_current(Application* app)
{
    app_assert(app != NULL);
    return about_object(app_about_window(app));
}

void about_window_close(AboutWindow* about)
{
    app_assert(about != NULL);
    if (about->_hwnd) gle_warnif(!app_DestroyWindow(about->_app, about->_hwnd));
}

HWND about_window_handle(const AboutWindow* a)  { return a ? a->_hwnd : NULL; }
HWND about_window_notices(const AboutWindow* a) { return a ? a->_notices : NULL; }


#ifndef WITHOUT_TESTS
static bool client_rect(Application* app, HWND hwnd, int* w, int* h)
{
    RECT r;
    if (!hwnd || !app_GetClientRect(app, hwnd, &r)) return false;
    *w = r.right - r.left;
    *h = r.bottom - r.top;
    return true;
}

bool test_about_notice_rect(const AboutWindow* a, int* x, int* y, int* w, int* h)
{
    app_assert(a != NULL);
    if (!a->_notices) return false;

    RECT child;
    if (!app_GetClientRect(a->_app, a->_notices, &child)) return false;

    /* The control's client origin equals its position inside the parent. */
    POINT origin = { 0, 0 };
    POINT parent = { 0, 0 };
    if (!app_ClientToScreen(a->_app, a->_notices, &origin)) return false;
    if (!app_ClientToScreen(a->_app, a->_hwnd, &parent))   return false;

    *x = origin.x - parent.x;
    *y = origin.y - parent.y;
    *w = child.right - child.left;
    *h = child.bottom - child.top;
    return true;
}

bool test_about_header(const AboutWindow* a, int* icon_size,
                       int* header_height, int* band_width)
{
    app_assert(a != NULL);
    if (!a->_hwnd) return false;
    *icon_size      = a->_icon_size;
    *header_height  = a->_band_h;
    *band_width     = a->_band_w;
    return true;
}

pixel_bgra test_about_pixel(const AboutWindow* a, int x, int y)
{
    app_assert(a != NULL);
    if (!a->_band_bits) return 0;
    if (x < 0 || y < 0 || x >= a->_band_w || y >= a->_band_h) return 0;

    return pixel_bgra_rd(a->_band_bits +
                         ((size_t)y * (size_t)a->_band_w + (size_t)x) * 4);
}

char* test_about_notice_text(const AboutWindow* a)
{
    app_assert(a != NULL);
    wchar_t buf[8192];
    if (!a->_notices) return heap_strdup("");
    gle_warnif(!app_GetWindowTextW(a->_app, a->_notices, buf, (int)countof(buf)));
    char* utf8 = heap_dup_w(buf);
    return utf8 ? utf8 : heap_strdup("");
}

void test_about_set_size_logical(AboutWindow* a, int logical_w, int logical_h)
{
    app_assert(a != NULL);
    UINT dpi = app_GetDpiForWindow(a->_app, a->_hwnd);

    /* Grow the frame until the client area measures what was asked for. */
    for (int attempt = 0; attempt < 3; ++attempt) {
        int cw, ch;
        if (client_rect(a->_app, a->_hwnd, &cw, &ch) && cw == dpi_scale(logical_w, dpi)
            && ch == dpi_scale(logical_h, dpi)) return;

        RECT frame;
        gle_warnif(!app_GetWindowRect(a->_app, a->_hwnd, &frame));
        int border_w = (frame.right - frame.left) - cw;
        int border_h = (frame.bottom - frame.top) - ch;

        gle_warnif(!app_SetWindowPos(a->_app, a->_hwnd, NULL, frame.left, frame.top,
                                 dpi_scale(logical_w, dpi) + border_w,
                                 dpi_scale(logical_h, dpi) + border_h,
                                 SWP_NOZORDER));
    }
}
#endif // !WITHOUT_TESTS
