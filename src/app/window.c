#include "window.h"
#include "render.h"
#include "ui_bar.h"
#include "input.h"
#include "util.h"
#include "stubs.h"

#include <stdio.h>

/* --------------------------------------------------------------------------
   window.c - the top-level GDI window.

   Sizes are in device pixels; DPI awareness is set before anything is
   measured so no blurry up-scaling ever happens.
   -------------------------------------------------------------------------- */

static HWND g_hwnd = NULL;
static int  g_fullscreen = 0;

static int  g_saved_x = 0, g_saved_y = 0, g_saved_w = 0, g_saved_h = 0;
static LONG g_saved_style = 0;
static int  g_logical_w = 800;
static int  g_logical_h = 600;

static const wchar_t WINDOW_CLASS[] = L"ImageViewerWindowClass";

HWND window_handle(void) { return g_hwnd; }

UINT window_dpi(void)
{
    if (!g_hwnd) return 96;
    return GetDpiForWindow(g_hwnd);
}

void window_get_client_size(int* w, int* h)
{
    if (!g_hwnd) { if (w) *w = 0; if (h) *h = 0; return; }
    RECT rc;
    GetClientRect(g_hwnd, &rc);
    if (w) *w = rc.right - rc.left;
    if (h) *h = rc.bottom - rc.top;
}

void window_monitor_size(int* w, int* h)
{
    HMONITOR mon = g_hwnd ? MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTONEAREST)
                         : MonitorFromPoint((POINT){0, 0}, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi;
    mi.cbSize = sizeof(mi);
    if (mon && GetMonitorInfoW(mon, &mi)) {
        if (w) *w = mi.rcMonitor.right - mi.rcMonitor.left;
        if (h) *h = mi.rcMonitor.bottom - mi.rcMonitor.top;
    } else {
        if (w) *w = 0;
        if (h) *h = 0;
    }
}

/* Make the *client* area exactly w x h device pixels. The non-client
   (borders/title) size is measured rather than assumed. */
void window_set_client_size(int w, int h)
{
    if (!g_hwnd || w <= 0 || h <= 0) return;

    for (int attempt = 0; attempt < 3; ++attempt) {
        RECT outer, client;
        GetWindowRect(g_hwnd, &outer);
        GetClientRect(g_hwnd, &client);

        int nc_w = (outer.right - outer.left) - (client.right - client.left);
        int nc_h = (outer.bottom - outer.top) - (client.bottom - client.top);

        SetWindowPos(g_hwnd, NULL, outer.left, outer.top,
                     w + nc_w, h + nc_h, SWP_NOZORDER | SWP_NOACTIVATE);

        int cw, ch;
        window_get_client_size(&cw, &ch);
        if (cw == w && ch == h) break;
    }
}

void window_set_fullscreen(int on)
{
    if (!g_hwnd || on == g_fullscreen) return;

    if (on) {
        RECT outer;
        GetWindowRect(g_hwnd, &outer);
        g_saved_x = outer.left;
        g_saved_y = outer.top;
        g_saved_w = outer.right - outer.left;
        g_saved_h = outer.bottom - outer.top;
        g_saved_style = (LONG)GetWindowLongPtrW(g_hwnd, GWL_STYLE);

        int mw = 0, mh = 0;
        window_monitor_size(&mw, &mh);

        /* True fullscreen means no caption, no borders: swap the style so the
           client area really is the whole monitor. */
        LONG popup = (g_saved_style & ~WS_OVERLAPPEDWINDOW) | WS_POPUP;
        SetWindowLongPtrW(g_hwnd, GWL_STYLE, popup);
        ui_bar_set_visible(0);
        SetWindowPos(g_hwnd, NULL, 0, 0, mw, mh,
                     SWP_NOZORDER | SWP_FRAMECHANGED);
    } else {
        SetWindowLongPtrW(g_hwnd, GWL_STYLE, g_saved_style);
        ui_bar_set_visible(1);
        SetWindowPos(g_hwnd, NULL, g_saved_x, g_saved_y, g_saved_w, g_saved_h,
                     SWP_NOZORDER | SWP_FRAMECHANGED);
    }

    g_fullscreen = on;
    ui_invalidate();
}

int window_is_fullscreen(void) { return g_fullscreen; }
void window_toggle_fullscreen(void) { window_set_fullscreen(!g_fullscreen); }

static LRESULT on_message(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
        case WM_SIZE:
            render_resize((int)(lp & 0xFFFF), (int)((lp >> 16) & 0xFFFF));
            ui_invalidate();
            return 0;

        case WM_ERASEBKGND:
            return 1;   /* we paint the whole client area ourselves: no flicker */

        case WM_PAINT:
            {
                PAINTSTRUCT ps;
                BeginPaint(hwnd, &ps);
                render_paint(ps.hdc);
                EndPaint(hwnd, &ps);
                ui_bar_repaint();
            }
            return 0;

        case WM_KEYDOWN:
            input_handle_key((int)wp);
            return 0;

        case WM_COMMAND:
            /* LOWORD(wp) is the control's id (its hMenu), HIWORD the notification. */
            input_handle_command((int)LOWORD(wp), (int)HIWORD(wp));
            return 0;

        case WM_MOUSEMOVE:
            input_handle_mouse_move((int)(lp & 0xFFFF), (int)((lp >> 16) & 0xFFFF));
            return 0;

        case WM_MOUSEWHEEL:
            input_handle_mouse_wheel((int)(lp & 0xFFFF), (int)((lp >> 16) & 0xFFFF),
                                     (int)(short)HIWORD(wp));
            return 0;

        case WM_LBUTTONDOWN:
            input_handle_mouse_down((int)(lp & 0xFFFF), (int)((lp >> 16) & 0xFFFF));
            return 0;

        case WM_LBUTTONUP:
            input_handle_mouse_up((int)(lp & 0xFFFF), (int)((lp >> 16) & 0xFFFF));
            return 0;

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void window_create(void)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = on_message;
    wc.hInstance     = GetModuleHandleW(NULL);
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = NULL;          /* painted by us, never by the system */
    wc.lpszClassName = WINDOW_CLASS;

    if (!RegisterClassExW(&wc)) {
        util_set_error("RegisterClassExW failed (%lu)", (unsigned long)GetLastError());
        return;
    }

    UINT dpi = 96;
    DWORD logical_w = (DWORD)g_logical_w;
    DWORD logical_h = (DWORD)g_logical_h;

    /* Create with a rough outer size, then correct the client area exactly. */
    RECT r = { 0, 0, (LONG)logical_w, (LONG)logical_h };
    AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);

    g_hwnd = CreateWindowExW(0, WINDOW_CLASS, L"Image Viewer",
                             WS_OVERLAPPEDWINDOW,
                             CW_USEDEFAULT, CW_USEDEFAULT,
                             r.right - r.left, r.bottom - r.top,
                             NULL, NULL, GetModuleHandleW(NULL), NULL);

    if (!g_hwnd) {
        util_set_error("CreateWindowExW failed (%lu)", (unsigned long)GetLastError());
        return;
    }

    dpi = GetDpiForWindow(g_hwnd);
    ui_bar_create();
    window_set_client_size((int)logical_w, (int)logical_h);
    render_init();

    /* In self-test mode the window is never shown: the harness drives the
       real window and captures its real client area, and nothing pops up on
       the desktop that a human has to close. */
    if (!selftest_mode()) ShowWindow(g_hwnd, SW_SHOW);
    ui_invalidate();
}

void window_close(void)
{
    if (!g_hwnd) return;
    DestroyWindow(g_hwnd);
    g_hwnd = NULL;
}
