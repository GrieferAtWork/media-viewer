#include "../application_windows.h"
#include "../definc.h"
//

#include "test_frame.h"

#include <string.h>
#include "../render.h"
#include "../window.h"
#include "../scale.h"   /* fill_bgra */
#include "../util.h"

/* The viewport's first pixel inside the world buffer. */
static const pixel_bgra* viewport_bits(const Render* r)
{
    return r->_scene_bits + (size_t)r->_viewport_y * (size_t)r->_world_width
                          + (size_t)r->_viewport_x;
}

/* The composited *visible* buffer *is* the client-area content: ui_invalidate()
 * copies it to the window with a single BitBlt. Reading it back is both
 * flicker-free and works for a window the harness never shows. */
Frame* test_frame_capture(Window* win, Render* r)
{
    HWND hwnd = window_handle(win);
    if (!hwnd) {
        util_set_error("test_frame_capture: no window");
        return NULL;
    }

    RECT rc;
    gle_warnif(!app_GetClientRect(test_app(), hwnd, &rc));
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) {
        util_set_error("test_frame_capture: client area is %dx%d", w, h);
        return NULL;
    }

    if (w != r->_viewport_width || h != r->_viewport_height) render_resize(r, w, h);
    if (!r->_scene_bits) {
        util_set_error("test_frame_capture: no composite buffer for %dx%d", w, h);
        return NULL;
    }

    Frame* f = (Frame*)malloc(sizeof(Frame));
    if (!f) return NULL;
    f->w = w;
    f->h = h;
    f->bgra = (pixel_bgra*)malloc((size_t)w * h * sizeof(pixel_bgra));
    if (!f->bgra) {
        free(f);
        util_set_error("test_frame_capture: out of memory for a %dx%d frame", w, h);
        return NULL;
    }

    const pixel_bgra* src = viewport_bits(r);
    for (int y = 0; y < h; ++y)
        memcpy(f->bgra + (size_t)y * (size_t)w,
               src + (size_t)y * (size_t)r->_world_width, (size_t)w * sizeof(pixel_bgra));

    return f;
}

/* A plain window's client area: its own painting plus the child controls on top
 * of it. A window renders itself into a device context when it is asked to with
 * WM_PRINTCLIENT, so nothing has to be shown on screen: every window is printed
 * into the capture DIB at the place it sits in its parent. An owner-drawn control
 * has no painting of its own - the owner answers WM_DRAWITEM, so the harness
 * hands it the capture DC the way the system hands a control its own. */
static void print_owner_drawn(HWND owner, HWND child, HDC dc, int ox, int oy)
{
    if (!(app_GetWindowLongPtrW(test_app(), child, GWL_STYLE) & BS_OWNERDRAW)) return;

    RECT face;
    if (!app_GetClientRect(test_app(), child, &face)) return;

    DRAWITEMSTRUCT dis;
    memset(&dis, 0, sizeof(dis));
    dis.CtlType   = ODT_BUTTON;
    dis.CtlID     = (UINT)(UINT_PTR)app_GetWindowLongPtrW(test_app(), child, GWL_ID);
    dis.itemState = app_IsWindowEnabled(test_app(), child) ? 0 : ODS_DISABLED;
    dis.hDC       = dc;
    dis.hwndItem  = child;
    dis.rcItem    = face;

    SaveDC(dc);
    gle_warnif(!SetWindowOrgEx(dc, -ox, -oy, NULL));
    app_SendMessageW(test_app(), owner, WM_DRAWITEM, (WPARAM)child, (LPARAM)&dis);
    RestoreDC(dc, -1);
}

static void print_window_tree(HWND hwnd, HDC dc, int ox, int oy)
{
    SaveDC(dc);
    gle_warnif(!SetWindowOrgEx(dc, -ox, -oy, NULL));

    /* The window paints itself; a clip it sets (the page band, say) also bounds
     * every control printed on top of it. */
    app_SendMessageW(test_app(), hwnd, WM_PRINTCLIENT, (WPARAM)dc, PRF_CLIENT);

    for (HWND child = app_GetWindow(test_app(), hwnd, GW_CHILD); child; child = app_GetWindow(test_app(), child, GW_HWNDNEXT)) {
        /* A control hidden from the page is not painted. */
        if (!(app_GetWindowLongPtrW(test_app(), child, GWL_STYLE) & WS_VISIBLE)) continue;

        RECT box;
        if (!app_GetWindowRect(test_app(), child, &box)) continue;
        POINT tl = { box.left, box.top };
        if (!app_ScreenToClient(test_app(), hwnd, &tl)) continue;

        /* A control outside the parent's client area is clipped away entirely. */
        RECT local = { tl.x, tl.y,
                       tl.x + (box.right - box.left),
                       tl.y + (box.bottom - box.top) };
        RECT client;
        if (app_GetClientRect(test_app(), hwnd, &client) &&
            (local.right <= client.left || local.left >= client.right ||
             local.bottom <= client.top || local.top >= client.bottom))
            continue;

        print_window_tree(child, dc, ox + tl.x, oy + tl.y);
        print_owner_drawn(hwnd, child, dc, ox + tl.x, oy + tl.y);
    }

    RestoreDC(dc, -1);
}

Frame* test_window_capture(HWND hwnd)
{
    if (!hwnd) {
        util_set_error("test_window_capture: no window");
        return NULL;
    }

    RECT rc;
    if (!app_GetClientRect(test_app(), hwnd, &rc)) {
        util_set_error("test_window_capture: no client area");
        return NULL;
    }
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) {
        util_set_error("test_window_capture: client area is %dx%d", w, h);
        return NULL;
    }

    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = w;
    bmi.bmiHeader.biHeight      = -h;          /* top-down */
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = NULL;
    HDC  dc    = CreateCompatibleDC(NULL);
    if (!dc) { util_set_error("test_window_capture: no memory DC"); return NULL; }

    HBITMAP bmp = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!bmp || !bits) {
        if (bmp) gle_warnif(!DeleteObject(bmp));
        gle_warnif(!DeleteDC(dc));
        util_set_error("test_window_capture: out of memory for a %dx%d capture", w, h);
        return NULL;
    }

    HBITMAP old = SelectObject(dc, bmp);
    gle_warnif(old == HGDI_ERROR);
    print_window_tree(hwnd, dc, 0, 0);
    gle_warnif(SelectObject(dc, old) == HGDI_ERROR);

    Frame* f = (Frame*)malloc(sizeof(Frame));
    if (f) {
        f->w = w;
        f->h = h;
        f->bgra = (pixel_bgra*)malloc((size_t)w * h * sizeof(pixel_bgra));
        if (!f->bgra) { free(f); f = NULL; }
        else {
            /* GDI writes the three colour channels only: a DIB it painted into
             * has a zero alpha, which would make the failure dumps invisible. */
            const pixel_bgra* src = (const pixel_bgra*)bits;
            size_t count = (size_t)w * (size_t)h;
            for (size_t i = 0; i < count; ++i) f->bgra[i] = src[i] | 0xFF000000u;
        }
    } else {
        util_set_error("test_window_capture: out of memory for a %dx%d capture", w, h);
    }

    gle_warnif(!DeleteObject(bmp));
    gle_warnif(!DeleteDC(dc));
    return f;
}

void test_frame_free(Frame* f)
{
    if (!f) return;
    free(f->bgra);
    free(f);
}

pixel_bgra test_frame_px(const Frame* f, int x, int y)
{
    if (!f || x < 0 || y < 0 || x >= f->w || y >= f->h) return 0;
    return f->bgra[(size_t)y * (size_t)f->w + (size_t)x];
}

static int channel_delta(pixel_channel a, pixel_channel b)
{
    int d = (int)a - (int)b;
    return d < 0 ? -d : d;
}

bool test_channels_close(pixel_bgra a, pixel_bgra b, int tolerance)
{
    return channel_delta(pixel_bgra_getb(a), pixel_bgra_getb(b)) <= tolerance &&
           channel_delta(pixel_bgra_getg(a), pixel_bgra_getg(b)) <= tolerance &&
           channel_delta(pixel_bgra_getr(a), pixel_bgra_getr(b)) <= tolerance &&
           channel_delta(pixel_bgra_geta(a), pixel_bgra_geta(b)) <= tolerance;
}

bool test_colours_close(color_bgr a, color_bgr b, int tolerance)
{
    return channel_delta(color_bgr_getb(a), color_bgr_getb(b)) <= tolerance &&
           channel_delta(color_bgr_getg(a), color_bgr_getg(b)) <= tolerance &&
           channel_delta(color_bgr_getr(a), color_bgr_getr(b)) <= tolerance;
}

void test_frame_paint(Render* render, int x0, int y0, int x1, int y1,
                      color_bgr colour)
{
    if (!render || !render->_scene_bits) return;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > render->_viewport_width) x1 = render->_viewport_width;
    if (y1 > render->_viewport_height) y1 = render->_viewport_height;
    if (x1 <= x0 || y1 <= y0) return;

    for (int y = y0; y < y1; ++y) {
        pixel_bgra* row = render->_scene_bits +
                          (size_t)(render->_viewport_y + y) * (size_t)render->_world_width +
                          (size_t)(render->_viewport_x + x0);
        fill_bgra(row, x1 - x0, color_bgr_aspixel(colour, 255));
    }
}
