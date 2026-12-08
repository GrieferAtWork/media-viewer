#include "../definc.h"
//

#include "test_frame.h"

#include <string.h>
#include "../render.h"
#include "../window.h"
#include "../scale.h"   /* fill_bgra */
#include "../util.h"

/* The viewport's first pixel inside the world buffer. */
static const unsigned char* viewport_bits(const Render* r)
{
    return r->_scene_bits + (size_t)r->_viewport_y * (size_t)r->_world_width * 4
                           + (size_t)r->_viewport_x * 4;
}

/* The composited *visible* buffer *is* the client-area content: ui_invalidate()
   copies it to the window with a single BitBlt. Reading it back is both
   flicker-free and works for a window the harness never shows. */
Frame* test_frame_capture(Window* win, Render* r)
{
    HWND hwnd = window_handle(win);
    if (!hwnd) {
        util_set_error("test_frame_capture: no window");
        return NULL;
    }

    RECT rc;
    GetClientRect(hwnd, &rc);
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

    Frame* f = (Frame*)heap_alloc(sizeof(Frame));
    if (!f) return NULL;
    f->w = w;
    f->h = h;
    f->bgra = (unsigned char*)heap_alloc((size_t)w * h * 4);
    if (!f->bgra) {
        free(f);
        util_set_error("test_frame_capture: out of memory for a %dx%d frame", w, h);
        return NULL;
    }

    const unsigned char* src = viewport_bits(r);
    for (int y = 0; y < h; ++y)
        memcpy(f->bgra + (size_t)y * (size_t)w * 4,
               src + (size_t)y * (size_t)r->_world_width * 4, (size_t)w * 4);

    return f;
}

/* A plain window's client area: its own painting plus the child controls on
   top of it. PrintWindow only has content once the window is on screen, so a
   window the harness never shows is shown just for the capture. */
/* Paint everything the window and its controls have queued, so the capture sees
   content rather than a client area whose WM_PAINT has not run yet. RDW_UPDATENOW
   delivers WM_PAINT to the window and - with RDW_ALLCHILDREN - to every control
   before the call returns. */
static void force_paint(HWND hwnd)
{
    if (!hwnd) return;
    RedrawWindow(hwnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
}

Frame* test_window_capture(HWND hwnd)
{
    if (!hwnd) {
        util_set_error("test_window_capture: no window");
        return NULL;
    }

    RECT rc;
    if (!GetClientRect(hwnd, &rc)) {
        util_set_error("test_window_capture: no client area");
        return NULL;
    }
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) {
        util_set_error("test_window_capture: client area is %dx%d", w, h);
        return NULL;
    }

    bool was_visible = IsWindowVisible(hwnd);
    if (!was_visible) ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    force_paint(hwnd);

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
        if (bmp) DeleteObject(bmp);
        DeleteDC(dc);
        util_set_error("test_window_capture: out of memory for a %dx%d capture", w, h);
        return NULL;
    }

    HBITMAP old = SelectObject(dc, bmp);
    bool ok = PrintWindow(hwnd, dc, PW_CLIENTONLY | PW_RENDERFULLCONTENT) != FALSE;
    /* A freshly resized or freshly shown window renders its right-hand content
       into the DIB only on the second pass. */
    if (ok) ok = PrintWindow(hwnd, dc, PW_CLIENTONLY | PW_RENDERFULLCONTENT) != FALSE;
    SelectObject(dc, old);

    Frame* f = NULL;
    if (ok) {
        f = (Frame*)heap_alloc(sizeof(Frame));
        if (f) {
            f->w = w;
            f->h = h;
            f->bgra = (unsigned char*)heap_alloc((size_t)w * h * 4);
            if (!f->bgra) { free(f); f = NULL; }
            else memcpy(f->bgra, bits, (size_t)w * h * 4);
        }
    } else {
        util_set_error("test_window_capture: PrintWindow failed (%s)", win_error_text(GetLastError()));
    }

    DeleteObject(bmp);
    DeleteDC(dc);
    if (!was_visible) ShowWindow(hwnd, SW_HIDE);
    return f;
}

void test_frame_free(Frame* f)
{
    if (!f) return;
    free(f->bgra);
    free(f);
}

bool test_frame_px(const Frame* f, int x, int y, int* r, int* g, int* b, int* a)
{
    if (!f || x < 0 || y < 0 || x >= f->w || y >= f->h) return false;
    size_t i = ((size_t)y * (size_t)f->w + (size_t)x) * 4;
    if (r) *r = f->bgra[i + 2];
    if (g) *g = f->bgra[i + 1];
    if (b) *b = f->bgra[i + 0];
    if (a) *a = f->bgra[i + 3];
    return true;
}

void test_frame_paint(Render* render, int x0, int y0, int x1, int y1,
                      int r, int g, int b)
{
    if (!render || !render->_scene_bits) return;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > render->_viewport_width) x1 = render->_viewport_width;
    if (y1 > render->_viewport_height) y1 = render->_viewport_height;
    if (x1 <= x0 || y1 <= y0) return;

    for (int y = y0; y < y1; ++y) {
        unsigned char* row = render->_scene_bits +
                             (size_t)(render->_viewport_y + y) * (size_t)render->_world_width * 4 +
                             (size_t)(render->_viewport_x + x0) * 4;
        fill_bgra(row, x1 - x0, r, g, b, 255);
    }
}
