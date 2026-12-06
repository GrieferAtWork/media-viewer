#include "definc.h"
//

#include "window.h"
#include "render.h"
#include "media.h"
#include "ui_bar.h"
#include "ui_menu.h"
#include "input.h"
#include "touchpad_motion.h"
#include "config.h"
#include "util.h"
#include "stubs.h"
#include "vieworder.h"
#include "textview.h"
#include "icons.h"
#include "icon_ids.h"

/* --------------------------------------------------------------------------
   window.c - the top-level GDI window.

    * DPI awareness is set before anything is measured, so no blurry
      up-scaling ever happens.
    * Sizes passed to window_set_size() are device pixels; the default
      geometry in config() is logical (96 dpi) and is scaled per window.
    * The window is created but not shown in self-test mode: the harness
      drives it through the same message handlers a real user would.
   -------------------------------------------------------------------------- */

static HWND  g_hwnd = NULL;
static UIMenu  g_menu;                 /* the right-click menu of this window  */
static UIBar   g_bar;                  /* the control bar of this window      */
static Render  g_render;                /* the display pipeline of this window  */
static TouchpadMotion g_pad;           /* the pad session this window owns    */
static ViewOrder g_view_order;         /* the order Prev/Next walks           */
static bool  g_fullscreen = false;
static bool  g_leave_tracked = false;   /* WM_MOUSELEAVE has been requested */

static int  g_saved_x = 0, g_saved_y = 0, g_saved_w = 0, g_saved_h = 0;
static LONG g_saved_style = 0;
static bool g_saved_bar_master = true;  /* bar master switch before fullscreen */
static bool g_sizing = false;           /* a resize is still being corrected */

static const wchar_t WINDOW_CLASS[] = L"ImageViewerWindowClass";

/* Mouse coordinates arrive packed as two signed 16-bit values. */
static int coord_x(LPARAM lp) { return (int)(short)LOWORD(lp); }
static int coord_y(LPARAM lp) { return (int)(short)HIWORD(lp); }

/* WM_MOUSELEAVE is posted once per request: arm it whenever the pointer is
   seen inside the window so the exit is reported even if the pointer stops
   moving after leaving. The self-test harness has no pointer on screen, so
   there it never arms one; tests post the leave message themselves. */
static void request_leave_tracking(HWND hwnd)
{
    if (selftest_mode() || g_leave_tracked) return;

    TRACKMOUSEEVENT tme;
    tme.cbSize      = sizeof(tme);
    tme.dwFlags     = TME_LEAVE;
    tme.hwndTrack   = hwnd;
    tme.dwHoverTime = HOVER_DEFAULT;
    if (TrackMouseEvent(&tme)) g_leave_tracked = true;
}

/* Device pixels back to logical (96 dpi) pixels, rounded to nearest, so a
   recorded size round-trips through dpi_scale() without drifting. */
static int device_to_logical(int device_px, UINT dpi)
{
    if (dpi == 0) return device_px;
    return (int)(((long long)device_px * 96 + (long long)dpi / 2) / (long long)dpi);
}

/* The window geometry is part of the config: a move or a resize is remembered
   so the next start opens the window exactly where it was left. Fullscreen
   sizes are not recorded - they belong to the monitor, not to the window. */
static void note_window_geometry(HWND hwnd)
{
    if (g_fullscreen) return;

    RECT outer, client;
    GetWindowRect(hwnd, &outer);
    GetClientRect(hwnd, &client);

    UINT dpi = GetDpiForWindow(hwnd);
    config_note_window_position(outer.left, outer.top);
    config_note_window_size(device_to_logical(client.right - client.left, dpi),
                            device_to_logical(client.bottom - client.top, dpi));
}

HWND window_handle(void) { return g_hwnd; }

/* The window owns its right-click menu. */
UIMenu* window_menu(void) { return &g_menu; }

/* The control bar this window owns: built with the window, emptied with it. */
UIBar* window_bar(void) { return &g_bar; }

/* The display pipeline this window owns: built with the window, emptied with it. */
Render* window_render(void) { return &g_render; }

TouchpadMotion* window_touchpad(void) { return &g_pad; }

/* The view order this window walks: created with the window, finished with it. */
ViewOrder* window_view_order(void) { return &g_view_order; }

void window_menu_show(int x, int y) { ui_menu_show(&g_menu, x, y); }

/* The title-bar text: the media item on screen by its basename, or the message
   the media area shows when there is no item. */
void window_set_title(const char* utf8)
{
    if (!g_hwnd) return;
    wchar_t* wide = wide_from_utf8(utf8 ? utf8 : "");
    if (!wide) return;
    SetWindowTextW(g_hwnd, wide);
    free(wide);
}

/* The "close app" command: the same path as the title bar's close button. */
void window_request_close(void)
{
    if (g_hwnd) PostMessageW(g_hwnd, WM_CLOSE, 0, 0);
}

/* Is the mouse pointer on this window, with nothing stacked on top of it?
   Self-test mode has no pointer on screen, so it reports true. */
bool window_pointer_is_over(void)
{
    if (!g_hwnd) return false;
    if (selftest_mode()) return true;

    POINT pt;
    if (!GetCursorPos(&pt)) return false;
    HWND top = WindowFromPoint(pt);           /* topmost window at the pointer */
    return top == g_hwnd || IsChild(g_hwnd, top);
}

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

void window_monitor_rect(RECT* out)
{
    if (!out) return;
    *out = (RECT){ 0, 0, 0, 0 };

    HMONITOR mon = g_hwnd ? MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTONEAREST)
                          : MonitorFromPoint((POINT){ 0, 0 }, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi;
    mi.cbSize = sizeof(mi);
    if (mon && GetMonitorInfoW(mon, &mi)) *out = mi.rcMonitor;
}

void window_monitor_size(int* w, int* h)
{
    RECT rc;
    window_monitor_rect(&rc);
    if (w) *w = rc.right - rc.left;
    if (h) *h = rc.bottom - rc.top;
}

/* Make the *client* area exactly w x h device pixels. The non-client
   (border/title) size is measured; degenerate values are clamped to 1.
   The correction attempts are shielded from rendering (g_sizing): every
   SetWindowPos delivers WM_SIZE. A render pass runs when the client area
   changed. */
void window_set_size(int w, int h)
{
    if (!g_hwnd) return;
    if (w < 1) w = 1;
    if (h < 1) h = 1;

    int before_w = 0, before_h = 0;
    window_get_client_size(&before_w, &before_h);

    g_sizing = true;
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
    g_sizing = false;

    /* A resize that changed nothing is a no-op: no WM_SIZE arrived, so there is
       no reason to repaint. */
    int after_w = 0, after_h = 0;
    window_get_client_size(&after_w, &after_h);
    if (after_w != before_w || after_h != before_h)
        ui_invalidate(window_render());
}

void test_window_set_size_logical(int logical_w, int logical_h)
{
    UINT dpi = window_dpi();
    window_set_size(dpi_scale(logical_w, dpi), dpi_scale(logical_h, dpi));
}

void window_set_fullscreen(bool on)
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
        /* The bar's master visibility switch, not its effective state. */
        g_saved_bar_master = ui_bar_master_visible(window_bar());

        int mw = 0, mh = 0;
        window_monitor_size(&mw, &mh);

        /* Set the flag before the geometry changes: the move/size messages
           that follow must not be recorded as the window's own geometry. */
        g_fullscreen = true;

        /* One render pass for the whole transition. */
        g_sizing = true;

        /* True fullscreen means no caption, no borders: swap the style so the
           client area really is the whole monitor. */
        LONG popup = (g_saved_style & ~WS_OVERLAPPEDWINDOW) | WS_POPUP;
        SetWindowLongPtrW(g_hwnd, GWL_STYLE, popup);
        if (config()->fullscreen_hides_bar) ui_bar_set_visible(window_bar(), false);
        SetWindowPos(g_hwnd, NULL, 0, 0, mw, mh,
                     SWP_NOZORDER | SWP_FRAMECHANGED);

        g_sizing = false;
    } else {
        /* g_fullscreen stays true while the restore runs, so the intermediate
           WM_SIZE does not overwrite the remembered geometry. */
        g_sizing = true;
        SetWindowLongPtrW(g_hwnd, GWL_STYLE, g_saved_style);
        ui_bar_set_visible(window_bar(), g_saved_bar_master);
        SetWindowPos(g_hwnd, NULL, g_saved_x, g_saved_y, g_saved_w, g_saved_h,
                     SWP_NOZORDER | SWP_FRAMECHANGED);
        g_sizing = false;
        g_fullscreen = false;   /* the restored geometry is the window's again */
    }

    ui_invalidate(window_render());
}

bool window_is_fullscreen(void) { return g_fullscreen; }
void window_toggle_fullscreen(void) { window_set_fullscreen(!g_fullscreen); }

static LRESULT on_message(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
        case WM_SIZE:
            render_resize(window_render(), (int)LOWORD(lp), (int)HIWORD(lp));
            note_window_geometry(hwnd);
            /* While a resize is still being corrected, the intermediate
               geometry is not worth a render pass: window_set_size() composites
               once the final size is reached. */
            if (!g_sizing) ui_invalidate(window_render());
            return 0;

        case WM_SETTINGCHANGE:
        case WM_SYSCOLORCHANGE:
            /* Scintilla keeps its own picture of the system: the pane is
               forwarded these messages, as its documentation asks. */
            textview_forward_message(render_textview(window_render()), msg, wp, lp);
            return 0;

        case WM_DPICHANGED:
            /* The OS proposes a window rect that keeps the same logical size on
               the new monitor. Applying it delivers WM_SIZE, which resizes the
               buffers and repaints - so the composite always matches the client
               area at the new DPI. */
            {
                const RECT* r = (const RECT*)lp;
                UINT dpi = HIWORD(wp);

                /* The window icon is reloaded at the icon size the new monitor
                   uses, so the shell never has to rescale it. */
                SendMessageW(hwnd, WM_SETICON, ICON_BIG,
                             (LPARAM)app_icon_handle(GetSystemMetricsForDpi(SM_CXICON, dpi)));
                SendMessageW(hwnd, WM_SETICON, ICON_SMALL,
                             (LPARAM)app_icon_handle(GetSystemMetricsForDpi(SM_CXSMICON, dpi)));

                SetWindowPos(hwnd, NULL, r->left, r->top,
                             r->right - r->left, r->bottom - r->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);

                /* The pane re-measures its fonts, caret and cursors at the new
                   DPI. */
                textview_forward_message(render_textview(window_render()), msg, wp, lp);
            }
            return 0;

        case WM_MOVE:
            note_window_geometry(hwnd);
            return 0;

        case WM_ERASEBKGND:
            return 1;   /* we paint the whole client area ourselves: no flicker */

        case WM_DRAWITEM:
            {
                const DRAWITEMSTRUCT* dis = (const DRAWITEMSTRUCT*)lp;
                if (dis->CtlType == ODT_MENU) ui_menu_draw_item(&g_menu, dis);
                else                          ui_bar_draw_item(window_bar(), dis);
            }
            return 0;

        case WM_MEASUREITEM:
            {
                MEASUREITEMSTRUCT* mis = (MEASUREITEMSTRUCT*)lp;
                if (mis->CtlType == ODT_MENU) ui_menu_measure_item(&g_menu, mis);
            }
            return 0;

        case WM_PAINT:
            {
                PAINTSTRUCT ps;
                BeginPaint(hwnd, &ps);
                render_paint(window_render(), ps.hdc);
                EndPaint(hwnd, &ps);
                ui_bar_repaint(window_bar());
            }
            return 0;

        case WM_APP:
            /* The loader thread posts this when a stage is ready, or when the
               "Loading..." overlay appeared or went away. The UI thread harvests
               and repaints; nothing is polled or waited on. */
            if (render_poll(window_render()) || wp != 0) ui_invalidate(window_render());
            return 0;

        case WM_INPUT:
            /* Raw input reports from the pad this window's session owns. */
            touchpad_motion_handle_input(&g_pad, (HRAWINPUT)lp);
            return 0;

        case WM_NOTIFY:
            /* The text pane reports the input it did not consume itself; keys
               it handled (caret movement, scrolling) never arrive here. */
            textview_handle_notify(render_textview(window_render()), lp);
            return 0;

        case WM_KEYDOWN:
            /* A focused text pane takes the keystroke itself: the application
               does not see it, so navigation never fights the caret. */
            if (!textview_is_focused(render_textview(window_render()))) input_handle_key((int)wp);
            return 0;

        case WM_KEYUP:
            if (!textview_is_focused(render_textview(window_render()))) input_handle_key_release((int)wp);
            return 0;

        case WM_COMMAND:
            /* LOWORD(wp) is the control's id (its hMenu), HIWORD the notification. */
            input_handle_command((int)LOWORD(wp), (int)HIWORD(wp));
            return 0;

        case WM_HSCROLL:
            /* A band scroll bar: LOWORD is the request, HIWORD the thumb
               position, lParam the control's handle. */
            input_handle_scroll((int)LOWORD(wp), (int)HIWORD(wp), (HWND)lp);
            return 0;

        case WM_MOUSEMOVE:
            /* A pointer on the window keeps the touchpad hook open. */
            request_leave_tracking(hwnd);
            touchpad_motion_open(&g_pad, hwnd);
            input_handle_mouse_move(coord_x(lp), coord_y(lp));
            return 0;

        case WM_SETCURSOR:
            /* LOWORD(lp) is the hit-test code: over the client area the pointer
               is the resize cursor of the split axis when it sits on the
               separator, the window's own arrow everywhere else. */
            if (LOWORD(lp) == HTCLIENT) {
                POINT p;
                if (GetCursorPos(&p)) {
                    ScreenToClient(hwnd, &p);
                    SetCursor(input_cursor_at(p.x, p.y));
                }
                return TRUE;
            }
            break;

        case WM_MOUSELEAVE:
            /* The pointer is gone: tracking is cancelled with the message, so
               it is re-armed the next time the pointer comes back. */
            g_leave_tracked = false;
            touchpad_motion_close(&g_pad);
            return 0;

        case WM_MOUSEWHEEL:
            /* Unlike mouse move/click messages, the wheel message carries the
               cursor position in *screen* coordinates: convert it before use. */
            {
                POINT p = { coord_x(lp), coord_y(lp) };
                ScreenToClient(hwnd, &p);
                input_handle_mouse_wheel(p.x, p.y, (int)(short)HIWORD(wp));
            }
            return 0;

        case WM_LBUTTONDOWN:
            /* Capture keeps the whole press-move-release cycle in this window:
               a pointer that wanders out of the client area still drags the
               media, and a release outside the window still ends the drag. */
            input_handle_mouse_down(coord_x(lp), coord_y(lp));
            SetCapture(hwnd);
            return 0;

        case WM_LBUTTONUP:
            input_handle_mouse_up(coord_x(lp), coord_y(lp));
            if (GetCapture() == hwnd) ReleaseCapture();
            return 0;

        case WM_LBUTTONDBLCLK:
            input_handle_double_click(coord_x(lp), coord_y(lp));
            return 0;

        case WM_RBUTTONDOWN:
        case WM_RBUTTONDBLCLK:
            input_handle_right_click(coord_x(lp), coord_y(lp));
            return 0;

        case WM_MBUTTONDOWN:
        case WM_MBUTTONDBLCLK:
            input_handle_middle_click(coord_x(lp), coord_y(lp));
            return 0;

        case WM_XBUTTONDOWN:
        case WM_XBUTTONDBLCLK:
            /* HIWORD(wp) names the button: XBUTTON1 is "back", XBUTTON2 "forward". */
            input_handle_x_button(coord_x(lp), coord_y(lp), (int)HIWORD(wp));
            return 0;

        case WM_CAPTURECHANGED:
            /* The system took the capture away (another window was clicked, a
               control appeared): the drag is over, so the media stops following
               the pointer. Re-capturing the mouse for this same window also
               reports a change, which is not a loss. */
            if (GetCapture() != hwnd) input_handle_capture_lost();
            return 0;

        case WM_QUERYENDSESSION: {
            /* Windows is ending the session (a reboot): the view-order is
               written to a seed file and the OS is asked to start the viewer
               again with that file plus the media on screen, so a restarted app
               shows what was showing before. Every step is best-effort: nothing
               here may hinder the shutdown, and a failure is ignored. */
            config_save();               /* nothing is written when it is clean */

            if (config()->reopen_after_restart) {
                const char* shown = vo_current_path(window_view_order());
                if (!shown) shown = media_current_path(render_media(window_render()));

                char* restore_cli = NULL;
                if (vo_count(window_view_order()) > 0) {
                    char* seed_filename = heap_vo_seed_filename();
                    if (seed_filename) {
                        if (vo_write_seed_file(window_view_order(), seed_filename)) {
                            restore_cli = shown
                                ? heap_format("\"--vo-seed-and-delete=%s\" \"%s\"",
                                            seed_filename, shown)
                                : heap_format("\"--vo-seed-and-delete=%s\"", seed_filename);
                        }
                        free(seed_filename);
                    }
                }
                /* An empty view-order carries nothing to restore: the restarted
                   app just opens the file that was on screen. */
                if (!restore_cli) restore_cli = shown ? heap_format("\"%s\"", shown)
                                                     : heap_strdup("");

                if (restore_cli) register_restart(restore_cli);
                free(restore_cli);
            }
            return TRUE;
        }

        case WM_CLOSE:
            /* Takes the window and every control it owns with it; WM_DESTROY
               posts the quit that ends the message loop in main.c. */
            window_close();
            return 0;

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool window_create(const char* title)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc   = on_message;
    wc.hInstance     = GetModuleHandleW(NULL);
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = NULL;          /* painted by us, never by the system */
    wc.lpszClassName = WINDOW_CLASS;

    /* The exe's own icon, taken from the icon group res.rc embeds under id 1.
       Loaded at the size the shell draws it at, so nothing is rescaled.
       Shared handles: they belong to the system, not to this process. */
    wc.hIcon   = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(IDI_APP));
    wc.hIconSm = app_icon_handle(GetSystemMetrics(SM_CXSMICON));

    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        util_set_error("RegisterClassExW failed (%lu)", (unsigned long)GetLastError());
        return false;
    }

    UINT dpi = 96;
    int logical_w = config()->logical_w;
    int logical_h = config()->logical_h;

    /* Rough outer size first, then the client area is corrected exactly. */
    RECT r = { 0, 0, (LONG)logical_w, (LONG)logical_h };
    AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);

    /* A remembered position is restored verbatim (it may legitimately be
       negative); with none stored, Windows chooses the placement. */
    int px = config_window_position_known() ? config()->window_x : CW_USEDEFAULT;
    int py = config_window_position_known() ? config()->window_y : CW_USEDEFAULT;

    /* WS_CLIPCHILDREN: the composite blits the whole client area; the control
       bar's child windows are clipped out of it. */
    wchar_t* wide_title = wide_from_utf8(title ? title : NO_MEDIA_MESSAGE);
    g_hwnd = CreateWindowExW(0, WINDOW_CLASS, wide_title ? wide_title : L"",
                             WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                             px, py,
                             r.right - r.left, r.bottom - r.top,
                             NULL, NULL, GetModuleHandleW(NULL), NULL);
    free(wide_title);

    if (!g_hwnd) {
        util_set_error("CreateWindowExW failed (%lu)", (unsigned long)GetLastError());
        return false;
    }

    dpi = GetDpiForWindow(g_hwnd);
    ui_bar_init(&g_bar);
    ui_menu_init(&g_menu, g_hwnd);
    /* The display pipeline belongs to this window: it composites into buffers of
       the client area, so it comes up before the size is set and every resize
       reaches it. A reopened window starts with an empty view order. */
    vieworder_fini(&g_view_order);
    vieworder_init(&g_view_order);
    if (!render_init(&g_render)) {
        vieworder_fini(&g_view_order);
        DestroyWindow(g_hwnd);
        g_hwnd = NULL;
        util_set_error("the display pipeline could not be created: %s",
                       util_last_error());
        return false;
    }

    window_set_size(dpi_scale(logical_w, dpi), dpi_scale(logical_h, dpi));

    if (!selftest_mode()) ShowWindow(g_hwnd, SW_SHOW);

    /* The pad session belongs to this window; its hook opens as soon as the
       pointer is on it. */
    touchpad_motion_init(&g_pad);
    if (window_pointer_is_over()) touchpad_motion_open(&g_pad, g_hwnd);

    ui_invalidate(window_render());
    return 1;
}

void window_close(void)
{
    if (!g_hwnd) return;
    touchpad_motion_release(&g_pad);   /* the pad goes with the window */
    render_fini(&g_render);            /* the media items, their decode threads and their
                                       panes go with the window */
    vieworder_fini(&g_view_order);     /* the walk stops with the window */
    g_leave_tracked = false;
    DestroyWindow(g_hwnd);      /* destroys the child controls with it */
    g_hwnd = NULL;
    g_fullscreen = false;
    /* The menu was drawn by this window: it goes with it. */
    ui_menu_fini(&g_menu);
    /* The bar's controls are gone with the window: forget their handles so
       nothing can touch a destroyed HWND before the next window is created. */
    ui_bar_fini(&g_bar);
}
