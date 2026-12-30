#include "definc.h"
#include "application_windows.h"

#include "window.h"
#include "render.h"
#include "media.h"
#include "ui_bar.h"
#include "ui_menu.h"
#include "dialog/ui_about.h"
#include "dialog/ui_settings.h"
#include "input.h"
#include "touchpad_motion.h"
#include "touchscreen.h"
#include "application.h"
#include "config.h"
#include "util.h"
#include "stubs.h"
#include "vieworder.h"
#include "session.h"
#include "textview.h"
#include "watch.h"
#include "icons.h"
#include "icon_ids.h"

#include <string.h>

/* --------------------------------------------------------------------------
 * A top-level GDI window and everything belonging to it. DPI awareness is set
 * before anything is measured; config geometry is logical (96 dpi) and scaled per
 * window. The instance is found from its HWND through GWLP_USERDATA, so several
 * windows of this class can share the message loop. doc/rendering.md.
 * -------------------------------------------------------------------------- */

/* A window instance. Its members are private to window.c. */
struct Window {
    HWND            _hwnd;                 /* [0..1] [owned] the top-level window: NULL once it is destroyed */
    UIMenu          _right_click_menu;     /* [owned] the shortcut menu this window displays */
    UIBar           _control_bar;          /* [owned] the band of controls along the bottom */
    LayerMenu       _layer_menu;           /* [owned] the layer list the bar's Layers button opens */
    Render          _pipeline;             /* [owned] the off-screen composite blitted to the client area */
    TouchpadMotion  _gesture_session;      /* [owned] the pad whose reports this window receives */
    TouchScreen     _touch_screen;         /* [owned] the fingers on this window's pointer messages */
    PanNav          _pan_navigation;       /* the pan that may navigate this window's view */
    ViewOrder       _media_order;          /* [owned] the order Prev/Next walks */
    Input           _input;                /* the key/pointer state of this window's messages */
    ChangeWatchManager _watch_manager;     /* [owned] one watch per directory holding a file on display */
    DropTarget        _drop_target;        /* [owned] the shell and OLE drop target of this window */
    Application*      _app;              /* [1..1] [const] the app this window belongs to */
    HWND              _rename_popup;     /* [0..1] this window's open rename popup */
    PosStore          _posstore;         /* remembered positions of this window's media */

    bool            _fullscreen;           /* the client area covers the whole monitor */
    HWND            _leave_tracked;        /* [0..1] the window an outstanding WM_MOUSELEAVE request is armed on: the window, or the media pane covering it */
    bool            _sizing;               /* a resize is still being corrected */

    int             _restore_x;            /* [valid_if(_fullscreen)] outer rect before fullscreen */
    int             _restore_y;            /* [valid_if(_fullscreen)] likewise */
    int             _restore_w;            /* [valid_if(_fullscreen)] likewise */
    int             _restore_h;            /* [valid_if(_fullscreen)] likewise */
    LONG            _restore_style;        /* [valid_if(_fullscreen)] the style fullscreen replaced */
};

/* Mouse coordinates arrive packed as two signed 16-bit values. */
static int coord_x(LPARAM lp) { return (int)(short)LOWORD(lp); }
static int coord_y(LPARAM lp) { return (int)(short)HIWORD(lp); }

/* The object a window message belongs to. */
static Window* window_of(HWND hwnd)
{
    return (Window*)app_GetWindowLongPtrW(mainthread_try_getapp(), hwnd, GWLP_USERDATA);
}

/* The window the pointer's mouse messages reach while it sits on this one: the
 * window itself, or the media pane covering the display area when the device
 * draws it. NULL when the pointer is on neither. A window whose client area a
 * child covers stops receiving the pointer's messages, so that child is the one
 * to track. Self-test mode has no pointer on screen, so there is no surface. */
static HWND pointer_surface(Window* w)
{
    if (stubs_active() || !w->_hwnd) return NULL;

    POINT pt;
    if (!GetCursorPos(&pt)) return NULL;

    HWND top = app_WindowFromPoint(w->_app, pt);            /* topmost window at the pointer */
    if (top == w->_hwnd) return w->_hwnd;

    GpuRenderer* gpu = render_gpu_visible(window_render(w));
    return gpu && top == gpu_window(gpu) ? top : NULL;
}

/* Leave tracking, armed on the window the pointer sits on. WM_MOUSELEAVE is
 * posted once per request, so the exit is reported even if the pointer stops
 * moving. Arming a window the pointer is not on posts its leave at once and
 * stops tracking, so the leave handler never re-arms: the next move does. The
 * harness has no pointer, so tests post the leave themselves. */
static void track_pointer(Window* w, HWND surface)
{
    if (!surface || w->_leave_tracked == surface) return;

    TRACKMOUSEEVENT tme;
    tme.cbSize      = sizeof(tme);
    tme.dwFlags     = TME_LEAVE;
    tme.hwndTrack   = surface;
    tme.dwHoverTime = HOVER_DEFAULT;
    if (TrackMouseEvent(&tme)) w->_leave_tracked = surface;
}

/* Device pixels back to logical (96 dpi) pixels, rounded to nearest, so a
 * recorded size round-trips through dpi_scale() without drifting. */
static int device_to_logical(int device_px, UINT dpi)
{
    if (dpi == 0) return device_px;
    return (int)(((long long)device_px * 96 + (long long)dpi / 2) / (long long)dpi);
}

/* IsWindowArranged has no declaration in the SDK headers: it is taken from
 * user32 by name on first use. The signature is spelled out with WINAPI so the
 * pointer matches the calling convention of every other user32 entry. Only the
 * UI thread calls it. */
typedef BOOL (WINAPI *IsWindowArrangedFn)(HWND);
static IsWindowArrangedFn g_is_window_arranged = NULL;   /* resolved on first use */

static bool window_is_arranged(HWND hwnd)
{
    if (!g_is_window_arranged) {
        HMODULE user32 = GetModuleHandleW(L"user32.dll");
        g_is_window_arranged = user32
                             ? (IsWindowArrangedFn)(void*)GetProcAddress(user32, "IsWindowArranged")
                             : NULL;
    }
    return g_is_window_arranged && g_is_window_arranged(hwnd) != FALSE;
}

/* The window placement is part of the config: a move or a resize is remembered so
 * the next start opens the window as it was left, maximized or not. The origin
 * recorded is always the restored one - a maximized, snapped or minimized window
 * sits in a rectangle that belongs to the monitor, not to the window. Fullscreen
 * sizes are not recorded at all. */
static void note_window_geometry(Window* w)
{
    if (w->_fullscreen || !w->_hwnd) return;

    WINDOWPLACEMENT place;
    place.length = sizeof(place);
    place.flags  = 0;
    if (!app_GetWindowPlacement(w->_app, w->_hwnd, &place)) return;

    /* Minimizing is remembered as the restored state: the window comes back
     * normal, not maximized. */
    const bool maximized  = (place.showCmd == SW_SHOWMAXIMIZED);
    const bool minimized  = app_IsIconic(w->_app, w->_hwnd) != FALSE;
    const bool snapped    = window_is_arranged(w->_hwnd);

    config_note_window_placement(app_config(w->_app), place.rcNormalPosition.left, place.rcNormalPosition.top,
                                 maximized);

    /* The remembered size is the restored window's client area: only a window in
     * that state has one. A maximized or snapped client area is the monitor's, and
     * a minimized window has no client area to measure. */
    if (!maximized && !minimized && !snapped) {
        RECT client;
        gle_warnif(!app_GetClientRect(w->_app, w->_hwnd, &client));
        UINT dpi = app_GetDpiForWindow(w->_app, w->_hwnd);
        config_note_window_size(app_config(w->_app), device_to_logical(client.right - client.left, dpi),
                                device_to_logical(client.bottom - client.top, dpi));
    }
}

/* What a session records about this window: the origin it restores to and its
 * show state. A snapped window has no normal position of its own, so its live
 * rectangle is recorded; its client size is taken from the window as it stands.
 * Sizes are logical (96 dpi) px, 0 when there is no client area to measure. */
void window_session_geometry(Window* w, int* x, int* y, bool* maximized,
                             int* logical_w, int* logical_h)
{
    app_assert(w != NULL);
    if (x)         *x         = 0;
    if (y)         *y         = 0;
    if (maximized) *maximized = false;
    if (logical_w) *logical_w = 0;
    if (logical_h) *logical_h = 0;
    if (!w->_hwnd) return;

    WINDOWPLACEMENT place;
    place.length = sizeof(place);
    place.flags  = 0;
    if (!app_GetWindowPlacement(w->_app, w->_hwnd, &place)) return;

    const bool maximized_state = (place.showCmd == SW_SHOWMAXIMIZED);
    const bool minimized       = app_IsIconic(w->_app, w->_hwnd) != FALSE;
    const bool snapped         = window_is_arranged(w->_hwnd);

    if (snapped) {
        RECT outer;
        gle_warnif(!app_GetWindowRect(w->_app, w->_hwnd, &outer));
        if (x) *x = outer.left;
        if (y) *y = outer.top;
    } else {
        if (x) *x = place.rcNormalPosition.left;
        if (y) *y = place.rcNormalPosition.top;
    }
    if (maximized) *maximized = maximized_state;

    /* Only a window in its restored state has a client area of its own: a
     * maximized or snapped one covers the monitor, a minimized one has none. */
    if (maximized_state || minimized) return;

    RECT client;
    gle_warnif(!app_GetClientRect(w->_app, w->_hwnd, &client));
    UINT dpi = app_GetDpiForWindow(w->_app, w->_hwnd);
    if (logical_w) *logical_w = device_to_logical(client.right - client.left, dpi);
    if (logical_h) *logical_h = device_to_logical(client.bottom - client.top, dpi);
}

HWND window_handle(const Window* w)
{
    app_assert(w != NULL);
    return w->_hwnd;
}

/* The settings of the app this window belongs to. */
Config* window_config(Window* w)
{
    app_assert(w != NULL);
    return app_config(w->_app);
}

/* The right-click menu this window owns. */
UIMenu* window_menu(Window* w) { app_assert(w != NULL); return &w->_right_click_menu; }

/* The control bar this window owns: built with it, emptied with it. */
UIBar* window_bar(Window* w) { app_assert(w != NULL); return &w->_control_bar; }

/* The layer list this window's Layers button opens: closed with the window. */
LayerMenu* window_layer_menu(Window* w) { app_assert(w != NULL); return &w->_layer_menu; }

/* The display pipeline this window owns: built with it, emptied with it. */
Render* window_render(Window* w) { app_assert(w != NULL); return &w->_pipeline; }

TouchpadMotion* window_touchpad(Window* w) { app_assert(w != NULL); return &w->_gesture_session; }
TouchScreen*    window_touchscreen(Window* w) { app_assert(w != NULL); return &w->_touch_screen; }
PanNav*         window_pannav(Window* w) { app_assert(w != NULL); return &w->_pan_navigation; }

/* The view order this window walks: created with it, finished with it. */
ViewOrder* window_view_order(Window* w) { app_assert(w != NULL); return &w->_media_order; }

/* The input state of this window: the keys and the pointer it has seen. */
Input* window_input(Window* w) { app_assert(w != NULL); return &w->_input; }

/* The watches of the directories this window has files in: built with it, ended
 * with it. */
ChangeWatchManager* window_change_manager(Window* w) { app_assert(w != NULL); return &w->_watch_manager; }

/* The drop target of this window: prepared with it, ended with it. */
DropTarget* window_drop_target(Window* w) { app_assert(w != NULL); return &w->_drop_target; }

PosStore* window_posstore(Window* w) { app_assert(w != NULL); return &w->_posstore; }

/* The app this window belongs to. */
Application* window_app(Window* w) { app_assert(w != NULL); return w->_app; }

/* The About window of the app this window belongs to: it exists only while it
 * is open. */
AboutWindow* window_about(Window* w) { app_assert(w != NULL); return about_window_current(w->_app); }

void window_close_about(Window* w)
{
    app_assert(w != NULL);
    app_about_close(w->_app);
}

void window_toggle_about(Window* w)
{
    app_assert(w != NULL);
    if (about_window_current(w->_app)) app_about_close(w->_app);
    else app_about_open(w->_app, w);
}

/* The rename popup of this window: its handle while one is open, NULL otherwise.
 * ui_rename.c owns the popup object; this only says which window it belongs to. */
HWND window_rename_popup(Window* w) { app_assert(w != NULL); return w->_rename_popup; }
void window_set_rename_popup(Window* w, HWND hwnd)
{
    app_assert(w != NULL);
    w->_rename_popup = hwnd;
}

/* The settings window belongs to the app, not to this window: opening it makes
 * it an owned window, so the system destroys it with its owner. */
void window_toggle_settings(Window* w)
{
    app_assert(w != NULL);
    SettingsWindow* settings = settings_window_current(w->_app);
    if (settings) app_settings_close(w->_app);
    else app_settings_open(w->_app, window_handle(w));
}

void window_menu_show(Window* w, int x, int y) { ui_menu_show(window_menu(w), x, y); }

/* Re-open the window's content around `path`: everything on screen is finalized
 * and built again with that file, the way it was built at startup. The window
 * itself - geometry, show state, controls - stays as it is. */
void window_open_file(Window* w, const char* path)
{
    app_assert(w != NULL);
    if (!w->_hwnd || !path) return;

    render_fini(window_render(w));                 /* the items, their decode threads and their panes */
    watch_manager_fini(window_change_manager(w));  /* no file is watched any more */
    vo_shutdown(window_view_order(w));             /* the walk ends: its thread is joined, the list is empty */

    if (!render_init(window_render(w), w)) {
        show_messagebox("The viewer could not rebuild its display.\n\n%s", util_last_error());
        window_request_close(w);
        return;
    }
    watch_manager_init(window_change_manager(w));

    /* The order starts over with the dropped file, then fills in from the
     * Explorer view the way a freshly opened file does. */
    const char* alone[1] = { path };
    vo_seed(window_view_order(w), alone, 1, path);
    render_show(window_render(w), path);
    vo_start(window_view_order(w), path, GetForegroundWindow(), NULL, 0);

    ui_invalidate(window_render(w));
}

/* The title-bar text: the media item on screen as `window-title` says, or the
 * message the display area shows when there is no item. */
void window_set_title(Window* w, const char* utf8)
{
    app_assert(w != NULL);
    if (!w->_hwnd) return;
    wchar_t* wide = wide_from_utf8(utf8 ? utf8 : "");
    if (!wide) return;
    gle_warnif(!app_SetWindowTextW(w->_app, w->_hwnd, wide));
    free(wide);
}

/* The "close app" command: the same path as the title bar's close button. */
void window_request_close(Window* w)
{
    app_assert(w != NULL);
    if (w->_hwnd) gle_warnif(!app_PostMessageW(w->_app, w->_hwnd, WM_CLOSE, 0, 0));
}

/* Is the mouse pointer on this window, with nothing stacked on top of it?
 * Self-test mode has no pointer on screen, so it reports true. */
bool window_pointer_is_over(Window* w)
{
    app_assert(w != NULL);
    if (!w->_hwnd) return false;
    if (stubs_active()) return true;

    POINT pt;
    if (!GetCursorPos(&pt)) return false;
    HWND top = app_WindowFromPoint(w->_app, pt);           /* topmost window at the pointer */
    return top == w->_hwnd || app_IsChild(w->_app, w->_hwnd, top);
}

UINT window_dpi(Window* w)
{
    app_assert(w != NULL);
    if (!w->_hwnd) return 96;
    return app_GetDpiForWindow(w->_app, w->_hwnd);
}

void window_get_client_size(Window* w, int* width, int* height)
{
    app_assert(w != NULL);
    if (!w->_hwnd) { if (width) *width = 0; if (height) *height = 0; return; }
    RECT rc;
    gle_warnif(!app_GetClientRect(w->_app, w->_hwnd, &rc));
    if (width)  *width  = rc.right - rc.left;
    if (height) *height = rc.bottom - rc.top;
}

void window_monitor_rect(Window* w, RECT* out)
{
    app_assert(w != NULL);
    app_assert(out != NULL);
    *out = (RECT){ 0, 0, 0, 0 };

    HMONITOR mon = w->_hwnd ? app_MonitorFromWindow(w->_app, w->_hwnd, MONITOR_DEFAULTTONEAREST)
                            : app_MonitorFromPoint(w->_app, (POINT){ 0, 0 }, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi;
    mi.cbSize = sizeof(mi);
    if (mon && GetMonitorInfoW(mon, &mi)) *out = mi.rcMonitor;
}

void window_monitor_size(Window* w, int* width, int* height)
{
    RECT rc;
    window_monitor_rect(w, &rc);
    if (width)  *width  = rc.right - rc.left;
    if (height) *height = rc.bottom - rc.top;
}

/* Make the *client* area exactly w x h device pixels: the non-client size is
 * measured, degenerate values clamped to 1. _sizing shields the render pass,
 * since every SetWindowPos delivers WM_SIZE. */
void window_set_size(Window* w, int width, int height)
{
    app_assert(w != NULL);
    if (!w->_hwnd) return;
    if (width < 1) width = 1;
    if (height < 1) height = 1;

    int before_w = 0, before_h = 0;
    window_get_client_size(w, &before_w, &before_h);

    w->_sizing = true;
    for (int attempt = 0; attempt < 3; ++attempt) {
        RECT outer, client;
        gle_warnif(!app_GetWindowRect(w->_app, w->_hwnd, &outer));
        gle_warnif(!app_GetClientRect(w->_app, w->_hwnd, &client));

        int nc_w = (outer.right - outer.left) - (client.right - client.left);
        int nc_h = (outer.bottom - outer.top) - (client.bottom - client.top);

        gle_warnif(!app_SetWindowPos(w->_app, w->_hwnd, NULL, outer.left, outer.top,
                                 width + nc_w, height + nc_h,
                                 SWP_NOZORDER | SWP_NOACTIVATE));

        int cw, ch;
        window_get_client_size(w, &cw, &ch);
        if (cw == width && ch == height) break;
    }
    w->_sizing = false;

    /* A resize that changed nothing is a no-op: no WM_SIZE arrived, so there is
     * no reason to repaint. */
    int after_w = 0, after_h = 0;
    window_get_client_size(w, &after_w, &after_h);
    if (after_w != before_w || after_h != before_h)
        ui_invalidate(window_render(w));
}

/* Screen coordinates of the client area's top-left corner. */
static void client_origin(Application* app, HWND hwnd, int* x, int* y)
{
    POINT p = { 0, 0 };
    gle_warnif(!app_ClientToScreen(app, hwnd, &p));
    *x = p.x;
    *y = p.y;
}

void window_set_fullscreen(Window* w, bool on)
{
    app_assert(w != NULL);
    if (!w->_hwnd || on == w->_fullscreen) return;

    int old_ox = 0, old_oy = 0;
    client_origin(w->_app, w->_hwnd, &old_ox, &old_oy);

    if (on) {
        RECT outer;
        gle_warnif(!app_GetWindowRect(w->_app, w->_hwnd, &outer));
        w->_restore_x = outer.left;
        w->_restore_y = outer.top;
        w->_restore_w = outer.right - outer.left;
        w->_restore_h = outer.bottom - outer.top;
        w->_restore_style = (LONG)app_GetWindowLongPtrW(w->_app, w->_hwnd, GWL_STYLE);

        int mw = 0, mh = 0;
        window_monitor_size(w, &mw, &mh);

        /* The flag is set before the geometry changes: the move/size messages
         * that follow must not be recorded as the window's own geometry. */
        w->_fullscreen = true;

        /* One render pass for the whole transition. */
        w->_sizing = true;

        /* True fullscreen means no caption, no borders: swap the style so the
         * client area really is the whole monitor. */
        LONG popup = (w->_restore_style & ~WS_OVERLAPPEDWINDOW) | WS_POPUP;
        (void)app_SetWindowLongPtrW(w->_app, w->_hwnd, GWL_STYLE, popup);
        gle_warnif(!app_SetWindowPos(w->_app, w->_hwnd, NULL, 0, 0, mw, mh,
                                     SWP_NOZORDER | SWP_FRAMECHANGED));

        w->_sizing = false;
    } else {
        /* _fullscreen stays true while the restore runs, so the intermediate
         * WM_SIZE does not overwrite the remembered geometry. */
        w->_sizing = true;
        (void)app_SetWindowLongPtrW(w->_app, w->_hwnd, GWL_STYLE, w->_restore_style);
        gle_warnif(!app_SetWindowPos(w->_app, w->_hwnd, NULL, w->_restore_x, w->_restore_y,
                                     w->_restore_w, w->_restore_h,
                                     SWP_NOZORDER | SWP_FRAMECHANGED));
        w->_sizing = false;
        w->_fullscreen = false;   /* the restored geometry is the window's again */
        DBG_memset(&w->_restore_x,     sizeof w->_restore_x);
        DBG_memset(&w->_restore_y,     sizeof w->_restore_y);
        DBG_memset(&w->_restore_w,     sizeof w->_restore_w);
        DBG_memset(&w->_restore_h,     sizeof w->_restore_h);
        DBG_memset(&w->_restore_style, sizeof w->_restore_style);
    }

    /* The window moved under a pointer that is still held down: the system
     * delivers WM_MOUSEMOVE for that, with client coordinates shifted by the
     * origin change. The press anchors follow the window so that move is not
     * read as a drag. */
    int new_ox = 0, new_oy = 0;
    client_origin(w->_app, w->_hwnd, &new_ox, &new_oy);
    input_reanchor_press(w, old_ox - new_ox, old_oy - new_oy);

    ui_invalidate(window_render(w));
}

bool window_is_fullscreen(const Window* w) { app_assert(w != NULL); return w->_fullscreen; }
void window_toggle_fullscreen(Window* w) { window_set_fullscreen(w, !window_is_fullscreen(w)); }

/* ------------------------------------------------------------- change watch */

/* What a notification to this window does. */
static void react_to_change(Window* w, WatchAction action, const char* path)
{
    Render*     render = window_render(w);
    MediaSplit* unit   = render_split(render);
    (void)unit;

    if (action == WATCH_CHANGED) {
        /* Only a file the unit on screen is reading is read again. */
        const char* a = split_side_a_path(unit);
        const char* b = split_side_b_path(unit);
        if ((a && strcmp(a, path) == 0) || (b && strcmp(b, path) == 0)) {
            input_execute_command(w, CMD_RELOAD);
            return;
        }

        /* A cached neighbour's file changed: its decode is thrown away and the
         * next sync starts it from the file on disk. */
        if (split_cache_drop(unit, path)) split_preload_sync(unit);
        return;
    }

    /* The file is gone: its entry stops being navigable and the cursor steps to
     * the next live unit. With none left, the display area empties. An order with no
     * entry for that name - a file the unit on screen just renamed - has nothing to
     * step over. */
    if (!vo_mark_deleted(window_view_order(w), path)) return;
    if (!render_step(render, +1) && !render_step(render, -1))
        render_clear_display(render);
    ui_invalidate(render);
}

static LRESULT on_message(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    Window* w = window_of(hwnd);
    if (!w) {
        if (msg == WM_CHANGE_WATCH) {
            free((void*)lp);
            return 0;
        }
        return app_DefWindowProcW(mainthread_try_getapp(), hwnd, msg, wp, lp);
    }

    switch (msg) {
        case WM_SIZE:
            render_resize(window_render(w), (int)LOWORD(lp), (int)HIWORD(lp));
            note_window_geometry(w);
            /* While a resize is still being corrected, the intermediate
             * geometry is not worth a render pass: window_set_size() composites
             * once the final size is reached. */
            if (!w->_sizing) ui_invalidate(window_render(w));
            return 0;

        case WM_SETTINGCHANGE:
        case WM_SYSCOLORCHANGE:
            /* Scintilla keeps its own picture of the system: the pane is
             * forwarded these messages, as its documentation asks. */
            {
                TextView* pane = render_textview(window_render(w));
                if (pane) textview_forward_message(pane, msg, wp, lp);
            }
            return 0;

        case WM_DPICHANGED:
            /* The OS proposes a window rect that keeps the same logical size on
             * the new monitor. Applying it delivers WM_SIZE, which resizes the
             * buffers and repaints - so the composite always matches the client
             * area at the new DPI. */
            {
                const RECT* r = (const RECT*)lp;
                UINT dpi = HIWORD(wp);

                /* The window icon is reloaded at the icon size the new monitor
                 * uses, so the shell never has to rescale it. */
                app_SendMessageW(w->_app, hwnd, WM_SETICON, ICON_BIG,
                             (LPARAM)app_icon_handle(GetSystemMetricsForDpi(SM_CXICON, dpi)));
                app_SendMessageW(w->_app, hwnd, WM_SETICON, ICON_SMALL,
                             (LPARAM)app_icon_handle(GetSystemMetricsForDpi(SM_CXSMICON, dpi)));

                gle_warnif(!app_SetWindowPos(w->_app, hwnd, NULL, r->left, r->top,
                                        r->right - r->left, r->bottom - r->top,
                                        SWP_NOZORDER | SWP_NOACTIVATE));

                /* The pane re-measures its fonts, caret and cursors at the new
                 * DPI. */
                TextView* pane = render_textview(window_render(w));
                if (pane) textview_forward_message(pane, msg, wp, lp);
            }
            return 0;

        case WM_MOVE:
            note_window_geometry(w);
            return 0;

        case WM_ERASEBKGND:
            return 1;   /* we paint the whole client area ourselves: no flicker */

        case WM_DRAWITEM:
            {
                const DRAWITEMSTRUCT* dis = (const DRAWITEMSTRUCT*)lp;
                if (dis->CtlType == ODT_MENU) {
                    ui_menu_draw_item(window_menu(w), dis);
                } else if (dis->CtlID >= MENU_COMMAND_BASE) {
                    /* The error view's controls: their id is the command they run. */
                    Media* shown = render_media(window_render(w));
                    if (shown) media_overlay_draw_button(media_overlay(shown), w, dis);
                } else {
                    ui_bar_draw_item(window_bar(w), dis);
                }
            }
            return 0;

        case WM_MEASUREITEM:
            {
                MEASUREITEMSTRUCT* mis = (MEASUREITEMSTRUCT*)lp;
                if (mis->CtlType == ODT_MENU) ui_menu_measure_item(window_menu(w), mis);
            }
            return 0;

        case WM_PAINT:
            {
                PAINTSTRUCT ps;
                gle_warnif(!app_BeginPaint(w->_app, hwnd, &ps));
                render_paint(window_render(w), ps.hdc);
                app_EndPaint(w->_app, hwnd, &ps);
                ui_bar_repaint(window_bar(w));
            }
            return 0;

        case WM_APP:
            /* The loader thread posts this when a stage is ready, when the
             * "Loading..." overlay appeared or went away, or when a frame landed
             * for an item nothing is pacing. Frames of running playback are left
             * for the frame timing in window_loop. A cached decode ending only
             * frees a worker: the window is not repainted for it. */
            {
                Render* r = window_render(w);
                if (wp == LOADER_NUDGE_PRELOAD) {
                    split_preload_sync(render_split(r));
                    return 0;
                }
                bool due = (wp == LOADER_NUDGE_FRAME) ? render_poll(r)
                                                     : render_apply_stages(r);
                if (due || wp != 0) ui_invalidate(r);
            }
            return 0;

        case WM_SETTINGS_CHANGED:
            /* The settings dialog committed a change to the config. */
            ui_invalidate(window_render(w));
            return 0;

        case WM_CHANGE_WATCH:
            /* The watch thread saw the file on screen change. */
            react_to_change(w, (WatchAction)wp, (const char*)lp);   /* lp is the path the watch named */
            free((void*)lp);
            return 0;

        case WM_DROPFILES:
            /* The shell dropped files onto the window: wp is the drop handle. */
            drop_shell_files(w, (HDROP)wp);
            return 0;

        case WM_INPUT:
            /* Raw input reports from the pad this window's session owns. */
            touchpad_motion_handle_input(window_touchpad(w), (HRAWINPUT)lp);
            return 0;

        case WM_POINTERDOWN:
        case WM_POINTERUPDATE:
        case WM_POINTERUP:
        case WM_POINTERLEAVE:
            /* A finger on this window: its contact is folded into the gesture.
             * Consuming the message keeps the system from turning it into mouse
             * input here; a contact on a child window goes to that child, where
             * the emulation still applies. */
            touchscreen_handle_pointer(window_touchscreen(w), msg, wp, lp);
            return 0;

        case WM_NOTIFY:
            /* The text pane reports the input it did not consume itself; keys
             * it handled (caret movement, scrolling) never arrive here. */
            {
                TextView* pane = render_textview(window_render(w));
                if (pane) textview_handle_notify(pane, lp);
            }
            return 0;

        case WM_KEYDOWN:
            /* A focused text pane takes the keystroke itself: the application
             * does not see it, so navigation never fights the caret. */
            {
                TextView* pane = render_textview(window_render(w));
                if (!pane || !textview_is_focused(pane)) input_handle_key(w, (int)wp);
            }
            return 0;

        case WM_KEYUP:
            {
                TextView* pane = render_textview(window_render(w));
                if (!pane || !textview_is_focused(pane)) input_handle_key_release(w, (int)wp);
            }
            return 0;

        case WM_COMMAND:
            /* LOWORD(wp) is the control's id (its hMenu), HIWORD the notification. */
            input_handle_command(w, (int)LOWORD(wp), (int)HIWORD(wp));
            return 0;

        case WM_HSCROLL:
        case WM_VSCROLL:
            /* A band scroll bar: LOWORD is the request, HIWORD the thumb
             * position, lParam the control's handle. */
            input_handle_scroll(w, (int)LOWORD(wp), (int)HIWORD(wp), (HWND)lp);
            return 0;

        case WM_MOUSEMOVE:
            /* A pointer on the window keeps the touchpad hook open. Its messages
             * reach the pane covering the display area, so leave tracking is armed
             * there while the pointer sits on it. */
            track_pointer(w, pointer_surface(w));
            touchpad_motion_open(window_touchpad(w));
            input_handle_mouse_move(w, coord_x(lp), coord_y(lp));
            return 0;

        case WM_SETCURSOR:
            /* LOWORD(lp) is the hit-test code: over the client area the pointer
             * is the resize cursor of the split axis when it sits on the
             * separator, the up/down zoom arrow while the middle button is held on the media, the four-way pan arrow while a media drag is held
             * down, the window's own arrow everywhere else. */
            if (LOWORD(lp) == HTCLIENT) {
                POINT p;
                if (GetCursorPos(&p)) {
                    app_ScreenToClient(w->_app, hwnd, &p);
                    SetCursor(input_cursor_at(w, p.x, p.y));
                }
                return TRUE;
            }
            break;

        case WM_MOUSELEAVE:
            /* The request is spent with the message; the next move arms it again.
             * A leave the window reports while the pointer sits on the pane is not
             * the pointer's exit from the window, so the hook stays open. */
            w->_leave_tracked = NULL;
            if (pointer_surface(w)) return 0;
            touchpad_motion_close(window_touchpad(w));
            return 0;

        case WM_MOUSEWHEEL:
            /* Unlike mouse move/click messages, the wheel message carries the
             * cursor position in *screen* coordinates: convert it before use. */
            {
                POINT p = { coord_x(lp), coord_y(lp) };
                app_ScreenToClient(w->_app, hwnd, &p);
                input_handle_mouse_wheel(w, p.x, p.y, (int)(short)HIWORD(wp));
            }
            return 0;

        /* A double-click is the system's stand-in for the second press of a
         * press-release-press pair: the press it replaces is handled like any
         * other press first, so the double-click gesture runs with it held. */
        case WM_LBUTTONDBLCLK:
        case WM_LBUTTONDOWN:
            /* Capture keeps the whole press-move-release cycle in this window:
             * a pointer that wanders out of the client area still drags the
             * media, and a release outside the window still ends the drag. */
            input_handle_mouse_down(w, coord_x(lp), coord_y(lp));
            app_SetCapture(w->_app, hwnd);
            /* WM_SETCURSOR is never sent while the mouse is captured, so the
             * pointer shape of the drag is installed here. */
            SetCursor(input_cursor_at(w, coord_x(lp), coord_y(lp)));
            if (msg == WM_LBUTTONDBLCLK)
                input_handle_double_click(w, coord_x(lp), coord_y(lp));
            return 0;

        case WM_LBUTTONUP:
            input_handle_mouse_up(w, coord_x(lp), coord_y(lp));
            /* A middle-button hold still needs the pointer's moves: the capture
             * goes only when nothing else is held. */
            if (app_GetCapture(w->_app) == hwnd && !input_middle_zoom_active(w))
                gle_warnif(!app_ReleaseCapture(w->_app));
            SetCursor(input_cursor_at(w, coord_x(lp), coord_y(lp)));
            return 0;

        case WM_RBUTTONDOWN:
        case WM_RBUTTONDBLCLK:
            input_handle_right_click(w, coord_x(lp), coord_y(lp));
            return 0;

        case WM_MBUTTONDOWN:
        case WM_MBUTTONDBLCLK:
            /* The gesture, and - on the media - the zoom mode the pointer's
             * vertical movement drives until the button comes up. */
            input_handle_middle_click(w, coord_x(lp), coord_y(lp));
            return 0;

        case WM_MBUTTONUP:
            input_handle_middle_release(w, coord_x(lp), coord_y(lp));
            return 0;

        case WM_XBUTTONDOWN:
        case WM_XBUTTONDBLCLK:
            /* HIWORD(wp) names the button: XBUTTON1 is "back", XBUTTON2 "forward". */
            input_handle_x_button(w, coord_x(lp), coord_y(lp), (int)HIWORD(wp));
            return 0;

        case WM_CAPTURECHANGED:
            /* The system took the capture away (another window was clicked, a
             * control appeared): the drag is over, so the media stops following
             * the pointer. Re-capturing the mouse for this same window also
             * reports a change, which is not a loss. */
            if (app_GetCapture(w->_app) != hwnd) input_handle_capture_lost(w);
            return 0;

        case WM_QUERYENDSESSION: {
            /* Session ending (a reboot): the state the restarted app comes back
             * with is written to the session file registered at app start.
             * Best-effort: nothing here may hinder the shutdown. */
            if (app_config(w->_app)->reopen_after_restart) {
                char* session = session_file_for(w->_app);
                if (session) {
                    session_write(w, session);
                    free(session);
                }
            }

            /* Window geometry belongs to the session file: a config write here
             * is skipped when only that geometry changed. */
            config_save_at_session_end(app_config(w->_app));
            return TRUE;
        }

        case WM_CLOSE:
            /* Takes the window and every control it owns with it; WM_DESTROY
             * posts the quit that ends the message loop in main.c. The object
             * itself is released by its owner with window_destroy(). */
            window_close_about(w);
            drop_target_fini(window_drop_target(w));   /* the HWND goes with the drop target */
            gle_warnif(!app_DestroyWindow(w->_app, hwnd));
            w->_hwnd = NULL;
            return 0;

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return app_DefWindowProcW(w->_app, hwnd, msg, wp, lp);
}

Window* window_create(Application* app, const char* title)
{
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc   = on_message;
    wc.hInstance     = GetModuleHandleW(NULL);
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    gle_warnif(!wc.hCursor);
    wc.hbrBackground = NULL;          /* painted by us, never by the system */
    wc.lpszClassName = WINDOW_CLASS_NAME;

    /* The exe's own icon, taken from the icon group res.rc embeds under id 1.
     * Loaded at the size the shell draws it at, so nothing is rescaled.
     * Shared handles: they belong to the system, not to this process. */
    wc.hIcon   = app_icon_handle(GetSystemMetrics(SM_CXICON));
    wc.hIconSm = app_icon_handle(GetSystemMetrics(SM_CXSMICON));

    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        char* why = win_error_text(GetLastError());
        util_set_error("RegisterClassExW failed (%s)", why);
        free(why);
        return NULL;
    }

    Window* w = (Window*)malloc(sizeof(Window));
    if (!w) { util_set_error("out of memory for a window"); return NULL; }
    memset(w, 0, sizeof(*w));
    w->_app    = app;

    /* A top-level window's frame is scaled by the DPI of the monitor it lands on.
     * A window the system places, or one placed at a remembered spot on the
     * monitor the system DPI was taken from, gets that DPI. */
    UINT dpi = GetDpiForSystem();
    int logical_w = app_config(w->_app)->logical_w;
    int logical_h = app_config(w->_app)->logical_h;

    RECT r = { 0, 0, (LONG)dpi_scale(logical_w, dpi), (LONG)dpi_scale(logical_h, dpi) };
    gle_warnif(!AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi));

    /* A remembered placement is restored verbatim (its origin may legitimately
     * be negative); with none stored, Windows chooses the placement. The show
     * state is read here, before the size is set: that first resize reports the
     * window as restored and would otherwise erase it. */
    const bool remembered           = config_window_placement_known(app_config(w->_app));
    const bool remembered_maximized = remembered && app_config(w->_app)->window_maximized;
    int px = remembered ? app_config(w->_app)->window_x : CW_USEDEFAULT;
    int py = remembered ? app_config(w->_app)->window_y : CW_USEDEFAULT;

    /* WS_CLIPCHILDREN: the composite blits the whole client area; the control
     * bar's child windows are clipped out of it. */
    wchar_t* wide_title = wide_from_utf8(title ? title : NO_MEDIA_MESSAGE);
    w->_hwnd = app_CreateWindowExW(app, 0, WINDOW_CLASS_NAME, wide_title ? wide_title : L"",
                               WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                               px, py,
                               r.right - r.left, r.bottom - r.top,
                               NULL, NULL, NULL, NULL);
    free(wide_title);

    if (!w->_hwnd) {
        char* why = win_error_text(GetLastError());
        util_set_error("CreateWindowExW failed (%s)", why);
        free(why);
        free(w);
        return NULL;
    }
    (void)app_SetWindowLongPtrW(app, w->_hwnd, GWLP_USERDATA, (LONG_PTR)w);

    /* The file the window remembers positions in: its database is opened the
     * first time one is written. */
    posstore_init(&w->_posstore, app_config(w->_app));

    /* The window exists before anything is built on it, so every component can
     * reference it from its constructor. */
    ui_bar_init(window_bar(w), w);
    ui_menu_init(window_menu(w), w);
    layer_menu_init(window_layer_menu(w), w);
    if (!vieworder_init(window_view_order(w), w)) {
        vieworder_fini(window_view_order(w));
        layer_menu_fini(window_layer_menu(w));
        ui_menu_fini(window_menu(w));
        ui_bar_fini(window_bar(w));
        gle_warnif(!app_DestroyWindow(app, w->_hwnd));
        w->_hwnd = NULL;
        free(w);
        util_set_error("the view order could not be created: %s", util_last_error());
        return NULL;
    }
    if (!render_init(window_render(w), w)) {
        render_fini(window_render(w));
        vieworder_fini(window_view_order(w));
        layer_menu_fini(window_layer_menu(w));
        ui_menu_fini(window_menu(w));
        ui_bar_fini(window_bar(w));
        gle_warnif(!app_DestroyWindow(app, w->_hwnd));
        w->_hwnd = NULL;
        free(w);
        util_set_error("the display pipeline could not be created: %s",
                       util_last_error());
        return NULL;
    }

    /* The watches of the directories this window has files in: the media items
     * register their own files on them. A manager that cannot be set up leaves
     * monitoring off; the window still works. */
    watch_manager_init(window_change_manager(w));

    /* The show state belongs to the remembered placement: a window left
     * maximized comes back maximized. Under the test stubs the window is never
     * displayed, and a maximized show state requires a displayed window. */
    if (remembered_maximized && !stubs_active()) app_ShowWindow(app, w->_hwnd, SW_SHOWMAXIMIZED);
    else if (!stubs_active()) app_ShowWindow(app, w->_hwnd, SW_SHOW);

    /* The pad session belongs to this window; its hook opens as soon as the
     * pointer is on it. */
    touchpad_motion_init(window_touchpad(w), w);
    if (window_pointer_is_over(w)) touchpad_motion_open(window_touchpad(w));

    /* The finger gestures of a touchscreen need no registration: the system
     * sends the pointer messages to the window the contact sits on. */
    touchscreen_init(window_touchscreen(w), w);

    /* A pan of a finger, a pad or the left button may navigate: the state of that
     * gesture belongs to this window. */
    pannav_init(window_pannav(w), w);
    input_init(window_input(w), w);

    /* Files dropped on the window open in it. The OLE registration can fail;
     * the shell's WM_DROPFILES path works either way. A stand-in window has no
     * system handle to register. */
    if (!app_fake_windows(app)) gle_warnif(!drop_target_init(window_drop_target(w), w));

    return w;
}

void window_destroy(Window* w)
{
    app_assert(w != NULL);
    /* Prevent further window messages from talking to our `Window*` while its in a half-destroyed state */
    if (w->_hwnd)
        (void)app_SetWindowLongPtrW(w->_app, w->_hwnd, GWLP_USERDATA, (LONG_PTR)NULL);

    touchpad_motion_fini(window_touchpad(w));      /* the pad goes with the window */
    touchscreen_fini(window_touchscreen(w));       /* the fingers on it go with it too */
    pannav_fini(window_pannav(w));                 /* a pan in progress goes with them */
    input_fini(window_input(w));                   /* the drag gesture goes with the window */
    if (w->_hwnd) drop_target_fini(window_drop_target(w));  /* the target goes with the HWND */
    render_fini(window_render(w));                 /* the media items, their decode threads and their
                                                    * panes go with the window; releasing the items
                                                    * releases their watch registrations */
    watch_manager_fini(window_change_manager(w));  /* no file is watched any more */
    window_close_about(w);                         /* the About window goes with its owner */
    vieworder_fini(window_view_order(w));          /* the walk stops with the window */
    posstore_fini(&w->_posstore);                  /* remembered positions go with it */
    /* Notifications posted but never dispatched: their path strings are freed
     * here, before the queue goes with the HWND. */
    MSG pending;
    while (app_PeekMessageW(w->_app, &pending, w->_hwnd, WM_CHANGE_WATCH, WM_CHANGE_WATCH, PM_REMOVE))
        free((void*)pending.lParam);
    if (w->_hwnd) {
        layer_menu_fini(window_layer_menu(w));      /* the popup is a child of this window */
        gle_warnif(!app_DestroyWindow(w->_app, w->_hwnd));      /* destroys the child controls with it */
        w->_hwnd = NULL;
    }
    /* The menu was drawn by this window: it goes with it. */
    ui_menu_fini(window_menu(w));
    /* The bar's controls are gone with the window: forget their handles so
     * nothing can touch a destroyed HWND. */
    ui_bar_fini(window_bar(w));

    free(w);
}

/* --------------------------------------------------------- the message loop
 * The UI thread's loop. A frame changes only because time passed: while a media
 * is playing the loop waits with MsgWaitForMultipleObjects until the frame on
 * screen has run out of its hold, and only then harvests the next one. The hold
 * ends at the display time the playback queued for the frame after it, so the
 * boundaries stay on the frames' own grid. The item
 * the timing belongs to is `render_paced_media`: an item still decoding behind a
 * backdrop is paced too, so a video plays before its first frame reaches the
 * pane. Nothing else advances playback - a decode finishing posts a stage nudge
 * and repaints without taking a frame, and a repaint for any other reason leaves
 * the frames where they are. doc/rendering.md. */

static LARGE_INTEGER qpc_now(void)
{
    LARGE_INTEGER t;
    gle_warnif(!QueryPerformanceCounter(&t));
    return t;
}

static long long qpc_ticks_of_ms(long long ms, long long freq)
{
    return ms > 0 ? ms * freq / 1000 : 0;
}

static long long qpc_ms_of_ticks(long long ticks, long long freq)
{
    return ticks > 0 ? ticks * 1000 / freq : 0;
}

/* The QPC reading of the moment the item's next frame is due on screen: the frame
 * the playback has queued sits that many milliseconds ahead of the position, and
 * the position moves with the wall clock. With nothing queued the frame interval
 * stands in for it; a position already past it means no wait at all. */
static LARGE_INTEGER frame_boundary(Media* item, LARGE_INTEGER now, long long freq)
{
    app_assert(item != NULL);

    int delay = media_frame_delay_ms(item);
    if (delay < 1) delay = 1;

    long long due   = media_next_frame_ms(item);
    long long ahead = due >= 0 ? due - media_position_ms(item) : delay;
    if (ahead < 0) ahead = 0;

    LARGE_INTEGER result;
    result.QuadPart = now.QuadPart + qpc_ticks_of_ms(ahead, freq);
    return result;
}

/* Frame boundaries are milliseconds apart, and a wait wakes on the system clock's
 * tick - at its default 15.6 ms a 16 ms wait can wake a whole tick late. The
 * resolution is raised to 1 ms for the lifetime of the loop.
 * `timer_end` gets the matching call, NULL when winmm.dll is unavailable. */
typedef UINT (*timer_period_fn)(UINT);

static void timer_resolution_raise(HMODULE* winmm, timer_period_fn* timer_end)
{
    *winmm = NULL;
    *timer_end = NULL;

    HMODULE module = LoadLibraryW(L"winmm.dll");
    gle_warnif(module == NULL);
    if (!module) return;

    timer_period_fn begin = (timer_period_fn)GetProcAddress(module, "timeBeginPeriod");
    *timer_end = (timer_period_fn)GetProcAddress(module, "timeEndPeriod");
    gle_warnif(begin == NULL || *timer_end == NULL);

    if (begin) gle_warnif(begin(1) != 0);
    *winmm = module;
}
static bool dispatch_pending(Render* pipeline)
{
    MSG msg;
    while (app_PeekMessageW(window_app(pipeline->_owner_window), &msg, NULL, 0, (UINT)-1, PM_REMOVE)) {
        if (msg.message == WM_QUIT) return false;
        TranslateMessage(&msg);
        app_DispatchMessageW(window_app(pipeline->_owner_window), &msg);
        render_refine(pipeline);
    }
    return true;
}

void window_loop(Window* w)
{
    app_assert(w != NULL);
    Render* pipeline = window_render(w);

    LARGE_INTEGER freq;
    gle_warnif(!QueryPerformanceFrequency(&freq));

    HMODULE winmm;
    timer_period_fn timer_end;
    timer_resolution_raise(&winmm, &timer_end);

    Media*        paced      = NULL;   /* the item the frame timing belongs to */
    LARGE_INTEGER next_frame = {0};    /* QPC reading of the next frame boundary */
    LARGE_INTEGER last_frame = {0};    /* QPC reading of the previous one */
    bool          quitting   = false;

    for (;;) {
        Media* item = render_paced_media(pipeline);

        if (!item || !media_playing(item)) {
            /* Nothing moves with time: an ordinary message pump. */
            paced = NULL;
            MSG msg;
            for (;;) {
                if (!app_GetMessageW(w->_app, &msg, NULL, 0, 0)) { quitting = true; break; }   /* WM_QUIT */
                TranslateMessage(&msg);
                app_DispatchMessageW(w->_app, &msg);
                render_refine(pipeline);

                Media* now = render_paced_media(pipeline);
                if (now && media_playing(now)) break;         /* playback started */
            }
            if (quitting) break;
            continue;
        }

        /* Arm the timing for this item: the frame on screen starts being held now,
         * and the decode of the one after it is started right away so it is ready
         * by the boundary. */
        if (paced != item) {
            paced      = item;
            last_frame = qpc_now();

            int delay = media_frame_delay_ms(item);
            if (delay < 1) delay = 1;
            next_frame.QuadPart = last_frame.QuadPart + qpc_ticks_of_ms(delay, freq.QuadPart);
        }

        /* Time-driven: wait for the next message or for the current frame's hold to
         * run out, whichever comes first. */
        for (;;) {
            LARGE_INTEGER now = qpc_now();
            long long remain  = next_frame.QuadPart - now.QuadPart;
            long long wait_ms = remain > 0 ? qpc_ms_of_ticks(remain, freq.QuadPart) : 0;
            if (wait_ms == 0 && remain > 0) wait_ms = 1;   /* never spin on a sub-ms remainder */
            MsgWaitForMultipleObjects(0, NULL, FALSE, (DWORD)wait_ms, QS_ALLINPUT);

            if (!dispatch_pending(pipeline)) { quitting = true; break; }

            now = qpc_now();
            if (now.QuadPart < next_frame.QuadPart) continue;

            /* A dispatched message can retire the item this boundary belongs to: the
             * item is taken from the pipeline again, and a boundary for the one that
             * replaced it is armed by the pass that follows. */
            item = render_paced_media(pipeline);
            if (!item || item != paced) break;

            /* The frame on screen has run out of its hold: this is the moment a new
             * one is taken. The position moves by the time that really passed first,
             * so the boundary takes the frame that time asks for. */
            long long elapsed = (now.QuadPart - last_frame.QuadPart) * 1000 / freq.QuadPart;
            if (elapsed > 0) media_tick(item, (int)(elapsed > 0x7FFFFFFF ? 0x7FFFFFFF : elapsed));
            last_frame = now;

            bool landed = render_poll(pipeline);

            Media* current  = render_paced_media(pipeline);
            bool   running  = current != NULL && media_playing(current);
            if (landed || !running) ui_invalidate(pipeline);

            if (!running || current != paced) break;

            /* The next boundary is the display time the decode has queued, so a
             * wait that woke late is made up by a shorter one: the boundary never
             * drifts away from the frames. */
            next_frame = frame_boundary(current, now, freq.QuadPart);
        }

        if (quitting) break;
    }

    if (timer_end) gle_warnif(timer_end(1) != 0);
    if (winmm) gle_warnif(!FreeLibrary(winmm));
}

#ifndef WITHOUT_TESTS
void test_window_set_size_logical(Window* w, int logical_w, int logical_h)
{
    UINT dpi = window_dpi(w);
    window_set_size(w, dpi_scale(logical_w, dpi), dpi_scale(logical_h, dpi));
}
#endif // !WITHOUT_TESTS
