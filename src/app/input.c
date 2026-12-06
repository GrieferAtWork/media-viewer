#include "definc.h"
//

#include "input.h"
#include "config.h"
#include "touchpad_motion.h"
#include "util.h"

#include <string.h>
#include <stdlib.h>
#include "window.h"
#include "media.h"
#include "transform.h"
#include "render.h"
#include "stubs.h"
#include "ui_bar.h"
#include "ui_menu.h"
#include "anim.h"

/* ---------------------------------------------------------------- bindings */

/* The bindings live in the config (config.c holds the documented defaults),
   so rebinding is just another config key and takes effect immediately. */
Command input_binding_for_key(int vk)
{
    const Config* c = config();
    if (!vk) return CMD_NONE;
    for (int i = 0; i < CMD_COUNT; ++i)
        if (c->bindings[i] == vk) return (Command)i;
    return CMD_NONE;
}

/* ------------------------------------------------------------- observables */

static int g_command_counts[CMD_COUNT];

static int g_cursor_x = 0, g_cursor_y = 0;
static int g_wheel_accum = 0;
static int g_click_count = 0, g_drag_count = 0;
static int g_last_click_x = 0, g_last_click_y = 0;

/* A press is a click unless the pointer moves while it is held down. */
static bool g_button_down = false;
static bool g_drag_active = false;
static int g_drag_x0 = 0, g_drag_y0 = 0, g_drag_x1 = 0, g_drag_y1 = 0;

int input_command_exec_count(Command cmd)
{
    if (cmd < 0 || cmd >= CMD_COUNT) return 0;
    return g_command_counts[cmd];
}

int input_cursor_x(void)       { return g_cursor_x; }
int input_cursor_y(void)       { return g_cursor_y; }
int input_wheel_accum(void)    { return g_wheel_accum; }
int input_click_count(void)    { return g_click_count; }
int input_drag_count(void)     { return g_drag_count; }
int input_last_click_x(void)   { return g_last_click_x; }
int input_last_click_y(void)   { return g_last_click_y; }
bool input_drag_active(void)    { return g_drag_active; }
int input_drag_start_x(void)   { return g_drag_x0; }
int input_drag_start_y(void)   { return g_drag_y0; }
int input_drag_end_x(void)     { return g_drag_x1; }
int input_drag_end_y(void)     { return g_drag_y1; }

/* ------------------------------------------------------------- dispatch */

void input_execute_command(Command cmd)
{
    if (cmd == CMD_NONE) return;

    g_command_counts[(int)cmd]++;

    switch (cmd) {
        case CMD_TOGGLE_FULLSCREEN: window_toggle_fullscreen(); break;
        case CMD_EXIT_FULLSCREEN:   window_set_fullscreen(false); break;
        case CMD_PREV:              media_go_prev(); break;
        case CMD_NEXT:              media_go_next(); break;
        case CMD_SHOW_IN_EXPLORER:  show_in_explorer(NULL);   break;
        case CMD_ZOOM_CYCLE:
            transform_cycle_mode();
            ui_invalidate();
            break;
        case CMD_ZOOM_IN:
            transform_zoom_in();
            ui_invalidate();
            break;
        case CMD_ZOOM_OUT:
            transform_zoom_out();
            ui_invalidate();
            break;
        case CMD_PAN_LEFT:
        case CMD_PAN_RIGHT:
        case CMD_PAN_UP:
        case CMD_PAN_DOWN: {
            /* The keys steer the view: pressing A looks further left, which
               slides the media to the right. Each key moves one axis only. */
            int step_x, step_y;
            transform_pan_delta(&step_x, &step_y);
            switch (cmd) {
                case CMD_PAN_LEFT:  transform_pan( step_x, 0); break;
                case CMD_PAN_RIGHT: transform_pan(-step_x, 0); break;
                case CMD_PAN_UP:    transform_pan(0,  step_y); break;
                default:            transform_pan(0, -step_y); break;   /* CMD_PAN_DOWN */
            }
            ui_invalidate();
            break;
        }
        case CMD_OPEN_EXTERNALLY: {
            const char* path = media_current_path();
            if (path && path[0]) open_externally(path);
            break;
        }
        case CMD_COPY_FILENAME: {
            const char* path = media_current_path();
            if (path && path[0]) {
                char* abs = heap_absolute_path(path);
                if (abs) { copy_to_clipboard(abs); free(abs); }
            }
            break;
        }
        case CMD_PLAY_PAUSE:
            ui_bar_toggle_play_pause();
            break;
        case CMD_PREV_FRAME:
            anim_step(-1);
            break;
        case CMD_NEXT_FRAME:
            anim_step(1);
            break;
        case CMD_VOLUME_UP:
            ui_bar_volume_step(UI_BAR_VOLUME_STEP);
            break;
        case CMD_VOLUME_DOWN:
            ui_bar_volume_step(-UI_BAR_VOLUME_STEP);
            break;
        case CMD_VOLUME_MUTE:
            ui_bar_toggle_mute();
            break;
        default:
            /* The settings dialog and the rename popup belong to later phases:
               their commands are counted, but nothing runs yet. */
            break;
    }
}

void input_handle_key(int vk)
{
    input_execute_command(input_binding_for_key(vk));
}

void input_handle_mouse_move(int x, int y)
{
    g_cursor_x = x;
    g_cursor_y = y;

    if (!g_button_down) return;

    if (x != g_drag_x0 || y != g_drag_y0) g_drag_active = true;
    if (g_drag_active) {
        /* The media follows the pointer: every move shifts it by the distance
           the pointer travelled. */
        int dx = x - g_drag_x1;
        int dy = y - g_drag_y1;
        if (dx || dy) {
            transform_pan(dx, dy);
            ui_invalidate();
        }
        g_drag_x1 = x;
        g_drag_y1 = y;
    }
}

void input_handle_mouse_wheel(int x, int y, int delta)
{
    /* While two fingers are on the pad, the pad owns the zoom: the wheel does
       nothing, not even accumulate. */
    if (touchpad_motion_gesture_active()) return;

    g_cursor_x = x;
    g_cursor_y = y;
    g_wheel_accum += delta;

    if (!delta || !media_has_pixels()) return;

    /* A notch is WHEEL_DELTA units. Windows can deliver several notches in one
       message, so each of them is applied as its own step: ten notches zoom by
       ten steps, exactly like ten separate clicks. */
    int notches = (delta > 0 ? delta : -delta) / WHEEL_DELTA;
    if (notches < 1) notches = 1;

    int dir = delta > 0 ? 1 : -1;
    for (int i = 0; i < notches; ++i)
        transform_zoom_about(x, y, dir);

    ui_invalidate();
}

/* The control-bar band is UI, not media: a pointer inside it is on the bar, and
   the Play/Pause gesture belongs to the picture above it. */
static bool click_is_on_media(int y)
{
    int w = 0, h = 0;
    window_get_client_size(&w, &h);
    (void)w;
    int band_top = ui_bar_band_top(h);
    return band_top < 0 || y < band_top;
}

void input_handle_mouse_down(int x, int y)
{
    g_button_down  = true;
    g_drag_active  = false;
    g_drag_x0 = g_drag_x1 = x;
    g_drag_y0 = g_drag_y1 = y;
}

void input_handle_mouse_up(int x, int y)
{
    /* A release that no press started is the end of nothing: counting it as a
       click would play/pause the media for a message this window never began. */
    if (!g_button_down) return;

    if (g_drag_active) {
        g_drag_count++;
        g_drag_x1 = x;
        g_drag_y1 = y;
    } else {
        g_click_count++;
        g_last_click_x = x;
        g_last_click_y = y;
        /* A single click on the media plays or pauses it. For a still image or
           text the Play/Pause control is not on the bar at all, so the command
           has nothing to do. */
        if (click_is_on_media(y))
            input_execute_command(CMD_PLAY_PAUSE);
    }

    g_button_down  = false;
    g_drag_active  = false;
}

/* The window lost mouse capture before the button came up: whatever drag was in
   progress is over, so the media stops following the pointer. */
void input_handle_capture_lost(void)
{
    if (!g_button_down) return;

    if (g_drag_active) g_drag_count++;
    g_button_down = false;
    g_drag_active = false;
}

/* Double-click toggles fullscreen, exactly like F11 and the bar button.
   Windows reports a double-click as press, double-click, release, and the
   release is a click by itself: running play/pause here makes the two of them
   cancel, so a double-click only ever changes fullscreen. */
void input_handle_double_click(int x, int y)
{
    (void)x;
    input_execute_command(CMD_TOGGLE_FULLSCREEN);
    if (click_is_on_media(y))
        input_execute_command(CMD_PLAY_PAUSE);
}

/* Right-click opens the context menu at the pointer. */
void input_handle_right_click(int x, int y)
{
    ui_menu_show(x, y);
}

/* Hands keyboard focus back to the window after a control is clicked. */
static void input_return_focus_to_window(void)
{
    HWND win = window_handle();
    if (win && GetFocus() != win) SetFocus(win);
}

bool input_handle_command(int control_id, int notification)
{
    /* A menu item's id is MENU_COMMAND_BASE + the command: it has no HWND, the
       id alone decides what runs. A bar button reports its own id. Scroll bars
       arrive through WM_HSCROLL, not WM_COMMAND. */
    if (control_id >= MENU_COMMAND_BASE) {
        Command cmd = (Command)(control_id - MENU_COMMAND_BASE);
        if (cmd <= 0 || cmd >= CMD_COUNT) return false;
        input_return_focus_to_window();
        input_execute_command(cmd);
        return true;
    }

    if (notification != BN_CLICKED) return false;
    Command cmd = ui_bar_command_for_id(control_id);
    if (cmd == CMD_NONE) return false;

    /* Whatever was clicked holds the keyboard focus, and the window needs it
       back for the shortcuts to keep working. */
    input_return_focus_to_window();
    input_execute_command(cmd);
    return true;
}

/* A band slider: the thumb position is the high word of wParam, the request
   code the low word. The seek bar picks a frame; the volume bar a level. */
bool input_handle_scroll(int request, int position, HWND control)
{
    if (control == ui_bar_control(SLOT_SEEK)) {
        return ui_bar_seek_scroll(request, position);
    }

    if (control == ui_bar_control(SLOT_VOLUME)) {
        return ui_bar_volume_scroll(request, position);
    }

    return false;
}

/* ------------------------------------------------------- input injection */

void input_pump(void)
{
    MSG msg;
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
        render_refine();   /* the UI loop always gets a chance to finish a picture */
    }
}

void ui_send_key(int vk)
{
    HWND hwnd = window_handle();
    if (!hwnd) return;
    PostMessageW(hwnd, WM_KEYDOWN, (WPARAM)vk, 0);
    PostMessageW(hwnd, WM_KEYUP,   (WPARAM)vk, 0);
    input_pump();
}

/* A control is "shown" when its WS_VISIBLE style bit is set. IsWindowVisible()
   cannot be used: the harness never shows the top-level window, so every child
   reports invisible no matter what the app did. */
bool ui_control_is_shown(HWND hwnd)
{
    if (!hwnd || !IsWindow(hwnd)) return false;
    return (GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_VISIBLE) != 0;
}

bool ui_click_button(HWND hwnd)
{
    if (!ui_control_is_shown(hwnd)) return false;
    if (!IsWindowEnabled(hwnd)) return false;
    SendMessageW(hwnd, BM_CLICK, 0, 0);
    input_pump();
    return true;
}

void ui_mouse_move(int x, int y)
{
    HWND hwnd = window_handle();
    if (!hwnd) return;
    PostMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELONG(x, y));
    input_pump();
}

/* x, y are client coordinates, as every caller thinks of the pointer. The
   wheel message the OS delivers carries them in screen coordinates, so the
   injection converts exactly like Windows does. */
void ui_mouse_wheel(int x, int y, int delta)
{
    HWND hwnd = window_handle();
    if (!hwnd) return;
    POINT p = { x, y };
    ClientToScreen(hwnd, &p);
    PostMessageW(hwnd, WM_MOUSEWHEEL, (WPARAM)(delta << 16), MAKELONG(p.x, p.y));
    input_pump();
}

/* Press, move, release: counted as a drag, not a click. */
void ui_mouse_drag(int x0, int y0, int x1, int y1)
{
    HWND hwnd = window_handle();
    if (!hwnd) return;
    ui_mouse_down(x0, y0);
    PostMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELONG((x0 + x1) / 2, (y0 + y1) / 2));
    PostMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELONG(x1, y1));
    ui_mouse_up(x1, y1);
}

/* A press the caller releases later: the pointer moves between the two calls. */
void ui_mouse_down(int x, int y)
{
    HWND hwnd = window_handle();
    if (!hwnd) return;
    PostMessageW(hwnd, WM_LBUTTONDOWN, 0, MAKELONG(x, y));
    input_pump();
}

void ui_mouse_up(int x, int y)
{
    HWND hwnd = window_handle();
    if (!hwnd) return;
    PostMessageW(hwnd, WM_LBUTTONUP, 0, MAKELONG(x, y));
    input_pump();
}

/* Press and release without moving: counted as a click. */
void ui_mouse_click(int x, int y)
{
    HWND hwnd = window_handle();
    if (!hwnd) return;
    PostMessageW(hwnd, WM_LBUTTONDOWN, 0, MAKELONG(x, y));
    PostMessageW(hwnd, WM_LBUTTONUP,   0, MAKELONG(x, y));
    input_pump();
}

void ui_mouse_double_click(int x, int y)
{
    HWND hwnd = window_handle();
    if (!hwnd) return;
    /* The messages the system really sends for one double-click. */
    PostMessageW(hwnd, WM_LBUTTONDOWN,   0, MAKELONG(x, y));
    PostMessageW(hwnd, WM_LBUTTONDBLCLK, 0, MAKELONG(x, y));
    PostMessageW(hwnd, WM_LBUTTONUP,     0, MAKELONG(x, y));
    input_pump();
}

void ui_mouse_right_click(int x, int y)
{
    HWND hwnd = window_handle();
    if (!hwnd) return;
    PostMessageW(hwnd, WM_RBUTTONDOWN, 0, MAKELONG(x, y));
    input_pump();
}
