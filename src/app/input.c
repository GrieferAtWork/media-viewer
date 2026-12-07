#include "definc.h"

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
#include "vieworder.h"
#include "split.h"
#include "ui_bar.h"
#include "anim.h"
#include "reference.h"
#include "trash.h"

/* ---------------------------------------------------------------- bindings */

/* Bindings live in the config, so rebinding is just another config key. A press
   or gesture runs every command bound to it. */

static bool key_binding_matches(const Binding* b, int vk, int mods)
{
    return b->kind == TRIG_KEY && b->code == vk && b->mods == mods;
}

static bool gesture_binding_matches(const Binding* b, int gesture, int area)
{
    if (b->kind != TRIG_MOUSE || b->code != gesture) return false;
    return b->area == AREA_ANY || b->area == area;
}

/* Where a pointer's gesture lands: the split separator, the media area above the
   control-bar band, or neither. The band is UI and the separator belongs to the
   split, so neither counts as the media. */
static int gesture_area(Window* win, int x, int y)
{
    if (split_separator_grab(render_split(window_render(win)), x, y)) return AREA_SEPARATOR;

    int w = 0, h = 0;
    window_get_client_size(win, &w, &h);
    (void)w;
    int band_top = ui_bar_band_top(window_bar(win), h);
    return (band_top < 0 || y < band_top) ? AREA_MEDIA : AREA_ANY;
}

static int run_key_bindings(Window* win, int vk, int mods)
{
    const Config* c = config();
    int ran = 0;

    for (int cmd = 1; cmd < CMD_COUNT; ++cmd)
        for (int i = 0; i < c->binding_count[cmd]; ++i)
            if (key_binding_matches(&c->bindings[cmd][i], vk, mods)) {
                input_execute_command(win, (Command)cmd);
                ++ran;
            }

    return ran;
}

static int run_gesture_bindings(Window* win, int gesture, int x, int y)
{
    int area = gesture_area(win, x, y);
    const Config* c = config();
    int ran = 0;

    for (int cmd = 1; cmd < CMD_COUNT; ++cmd)
        for (int i = 0; i < c->binding_count[cmd]; ++i)
            if (gesture_binding_matches(&c->bindings[cmd][i], gesture, area)) {
                input_execute_command(win, (Command)cmd);
                ++ran;
            }

    return ran;
}

/* -------------------------------------------------------------- modifiers */

static unsigned g_mod_state = 0;

static unsigned modifier_of(int vk)
{
    if (vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL) return KEY_MOD_CTRL;
    if (vk == VK_SHIFT   || vk == VK_LSHIFT   || vk == VK_RSHIFT)   return KEY_MOD_SHIFT;
    if (vk == VK_MENU    || vk == VK_LMENU    || vk == VK_RMENU)    return KEY_MOD_ALT;
    return 0;
}

/* In self-test mode the tracked modifier state is the only source; in the GUI the
   OS knows best. */
static int held_modifiers(void)
{
    if (stubs_active()) return (int)g_mod_state;

    int m = 0;
    if (GetAsyncKeyState(VK_CONTROL) & 0x8000) m |= KEY_MOD_CTRL;
    if (GetAsyncKeyState(VK_SHIFT)   & 0x8000) m |= KEY_MOD_SHIFT;
    if (GetAsyncKeyState(VK_MENU)    & 0x8000) m |= KEY_MOD_ALT;
    return m;
}

void input_handle_key(Window* win, int vk)
{
    g_mod_state |= modifier_of(vk);
    run_key_bindings(win, vk, held_modifiers());
}

void input_handle_key_release(Window* win, int vk)
{
    (void)win;
    g_mod_state &= ~modifier_of(vk);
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

/* A press on the split-screen separator moves the separator instead of panning. */
static bool g_separator_down = false;

/* The middle button held over the media: every vertical pointer move zooms. */
static bool g_middle_zoom = false;          /* the mode is in effect                */
static int  g_middle_anchor_x = 0;          /* the point the hold started at        */
static int  g_middle_anchor_y = 0;          /* the zoom is held about it            */
static int  g_middle_last_y = 0;            /* the pointer height the last move used */

bool input_middle_zoom_active(void) { return g_middle_zoom; }

/* ------------------------------------------------------------- dispatch */

/* A jump along the run of the media on screen: `direction` steps of
   seek-step-seconds. A video is seeked in milliseconds; an animation's frame
   that covers that time is picked. Playback is not touched. */
static void seek_along_run(Anim* anim, Video* video, int direction)
{
    double seconds = config()->seek_step_seconds;
    int step_ms = (int)(seconds * 1000.0 + 0.5);
    if (step_ms <= 0) return;

    int delta = direction * step_ms;

    if (video) video_seek(video, video_position_ms(video) + delta);
    else if (anim) anim_seek_ms(anim, anim_frame_offset_ms(anim) + delta);
}

/* Where the context menu comes up when no pointer gesture opened it: the pointer
   when it sits inside the client area, the middle of the client area otherwise. */
static void menu_anchor(Window* win, int* x, int* y)
{
    int cw = 0, ch = 0;
    window_get_client_size(win, &cw, &ch);

    POINT pt;
    HWND hwnd = window_handle(win);
    if (hwnd && GetCursorPos(&pt) && ScreenToClient(hwnd, &pt) &&
        pt.x >= 0 && pt.y >= 0 && pt.x < cw && pt.y < ch) {
        *x = pt.x;
        *y = pt.y;
        return;
    }

    *x = cw / 2;
    *y = ch / 2;
}

void input_execute_command(Window* win, Command cmd)
{
    if (cmd == CMD_NONE) return;

    g_command_counts[(int)cmd]++;

    /* Zoom and pan steer the media on screen; with no media there is nothing to
        move. */
    Media* item = render_media(window_render(win));
    Transform* view = item ? media_view(item) : NULL;
    Anim* anim = item ? media_anim(item) : NULL;
    Video* video = item ? media_video(item) : NULL;

    switch (cmd) {
        case CMD_TOGGLE_FULLSCREEN: window_toggle_fullscreen(win); break;
        case CMD_ENTER_FULLSCREEN:  window_set_fullscreen(win, true);  break;
        case CMD_EXIT_FULLSCREEN:   window_set_fullscreen(win, false); break;
        case CMD_PREV:              render_go_prev(window_render(win)); break;
        case CMD_NEXT:              render_go_next(window_render(win)); break;
        case CMD_SHOW_IN_EXPLORER:
            if (item) show_in_explorer(media_current_path(item), vo_origin_window(window_view_order(win)));
            break;
        case CMD_ZOOM_CYCLE:
            if (view) transform_cycle_mode(view);
            ui_invalidate(window_render(win));
            break;
        case CMD_ZOOM_AUTO:
        case CMD_ZOOM_FIT:
        case CMD_ZOOM_FILL:
        case CMD_ZOOM_HUNDRED: {
            /* One of the four zoom rules, chosen by the command. */
            static const ZoomMode modes[] = { ZOOM_AUTO_FIT, ZOOM_FIT, ZOOM_FILL, ZOOM_HUNDRED };
            app_assert(cmd >= CMD_ZOOM_AUTO && cmd <= CMD_ZOOM_HUNDRED);
            if (view) transform_set_mode(view, modes[cmd - CMD_ZOOM_AUTO]);
            ui_invalidate(window_render(win));
            break;
        }
        case CMD_ZOOM_IN:
            if (view) transform_zoom_in(view);
            ui_invalidate(window_render(win));
            break;
        case CMD_ZOOM_OUT:
            if (view) transform_zoom_out(view);
            ui_invalidate(window_render(win));
            break;
        case CMD_PAN_LEFT:
        case CMD_PAN_RIGHT:
        case CMD_PAN_UP:
        case CMD_PAN_DOWN: {
            /* Each key moves one axis. A looks further left, sliding the media right;
               pan-invert reverses that. */
            int step_x, step_y;
            if (view) {
                transform_pan_delta(view, &step_x, &step_y);
                if (config()->pan_invert) { step_x = -step_x; step_y = -step_y; }
                switch (cmd) {
                    case CMD_PAN_LEFT:  transform_pan(view,  step_x, 0); break;
                    case CMD_PAN_RIGHT: transform_pan(view, -step_x, 0); break;
                    case CMD_PAN_UP:    transform_pan(view, 0,  step_y); break;
                    default:            transform_pan(view, 0, -step_y); break;   /* CMD_PAN_DOWN */
                }
            }
            ui_invalidate(window_render(win));
            break;
        }
        case CMD_AUTO_SEPARATOR:
            split_separator_auto(render_split(window_render(win)));
            ui_invalidate(window_render(win));
            break;
        case CMD_OPEN_EXTERNALLY: {
            const char* path = item ? media_current_path(item) : NULL;
            if (path && path[0]) open_externally(path);
            break;
        }
        case CMD_RELOAD: {
            /* The unit on screen read from the start again. */
            if (item) {
                render_reload(window_render(win));
                ui_invalidate(window_render(win));
            }
            break;
        }
        case CMD_COPY_FILENAME: {
            const char* path = item ? media_current_path(item) : NULL;
            if (path && path[0]) {
                char* abs = heap_absolute_path(path);
                if (abs) { copy_to_clipboard(abs); free(abs); }
            }
            break;
        }
        case CMD_COPY_REFERENCE: {
            char* ref = screen_reference(window_render(win));
            if (ref) { copy_to_clipboard(ref); free(ref); }
            break;
        }
        case CMD_MOVE_TO_TRASH:
            window_trash_current_unit(win);
            break;
        case CMD_CLOSE_APP:
            window_request_close(win);
            break;
        case CMD_ABOUT:
            window_toggle_about(win);
            break;
        case CMD_OPEN_MENU: {
            int mx, my;
            menu_anchor(win, &mx, &my);
            window_menu_show(win, mx, my);
            break;
        }
        case CMD_PLAY_PAUSE:
            ui_bar_toggle_play_pause(window_bar(win));
            break;
        case CMD_PREV_FRAME:
            if (anim)   anim_step(anim, -1);
            else if (video) video_step_frame(video, -1);
            break;
        case CMD_NEXT_FRAME:
            if (anim)   anim_step(anim, 1);
            else if (video) video_step_frame(video, 1);
            break;
        case CMD_SEEK_BACK:    seek_along_run(anim, video, -1); break;
        case CMD_SEEK_FORWARD: seek_along_run(anim, video, 1);  break;
        case CMD_TIME_LABEL_MODE:
            ui_bar_toggle_time_mode(window_bar(win));
            break;
        case CMD_VOLUME_UP:
            ui_bar_volume_step(window_bar(win), UI_BAR_VOLUME_STEP);
            break;
        case CMD_VOLUME_DOWN:
            ui_bar_volume_step(window_bar(win), -UI_BAR_VOLUME_STEP);
            break;
        case CMD_VOLUME_MUTE:
            ui_bar_toggle_mute(window_bar(win));
            break;
        default:
            /* The settings dialog and the rename popup belong to later phases:
               their commands are counted, but nothing runs yet. */
            break;
    }
}

void input_handle_mouse_move(Window* win, int x, int y)
{
    g_cursor_x = x;
    g_cursor_y = y;

    if (g_separator_down) {
        split_separator_drag(render_split(window_render(win)), x, y);
        ui_invalidate(window_render(win));
        return;
    }

    if (g_middle_zoom) {
        /* The pointer's height is the zoom dial: only the vertical distance it
           travelled since the last move counts. The zoom is held about the point
           the hold started at, not about the pointer. */
        int dy = y - g_middle_last_y;
        g_middle_last_y = y;
        if (!dy) return;

        /* Zoom needs media the composite can draw: decoded pixels or vector
           geometry. */
        Media* item = render_media(window_render(win));
        if (!item || (!media_has_pixels(item) && !media_is_vector(item))) return;

        int local_x, local_y;
        split_media_pointer(render_split(window_render(win)),
                            g_middle_anchor_x, g_middle_anchor_y, &local_x, &local_y);
        transform_zoom_about_pointer_dy(media_view(item), local_x, local_y, dy);
        ui_invalidate(window_render(win));
        return;
    }

    if (!g_button_down) return;

    if (x != g_drag_x0 || y != g_drag_y0) g_drag_active = true;
    if (g_drag_active) {
        /* The media follows the pointer: every move shifts it by the distance
           the pointer travelled. */
        int dx = x - g_drag_x1;
        int dy = y - g_drag_y1;
        if (dx || dy) {
            Media* item = render_media(window_render(win));
            if (item) {
                transform_pan(media_view(item), dx, dy);
                ui_invalidate(window_render(win));
            }
        }
        g_drag_x1 = x;
        g_drag_y1 = y;
    }
}

void input_handle_mouse_wheel(Window* win, int x, int y, int delta)
{
    /* While two fingers are on the pad, the pad owns the zoom: the wheel does
       nothing, not even accumulate. */
    if (touchpad_motion_gesture_active(window_touchpad(win))) return;

    g_cursor_x = x;
    g_cursor_y = y;
    g_wheel_accum += delta;

    /* Zoom needs media the composite can draw: decoded pixels or vector
       geometry. */
    Media* item = render_media(window_render(win));
    if (!delta || !item || (!media_has_pixels(item) && !media_is_vector(item))) return;

    /* A notch is WHEEL_DELTA units. Windows can deliver several notches in one
       message, so each of them is applied as its own step: ten notches zoom by
       ten steps, exactly like ten separate clicks. */
    int notches = (delta > 0 ? delta : -delta) / WHEEL_DELTA;
    if (notches < 1) notches = 1;

    int dir = delta > 0 ? 1 : -1;

    /* The zoom is anchored where the pointer is, in the coordinates of the pane
       that holds the media. */
    int local_x, local_y;
    split_media_pointer(render_split(window_render(win)), x, y, &local_x, &local_y);

    for (int i = 0; i < notches; ++i)
        transform_zoom_about(media_view(item), local_x, local_y, dir);

    ui_invalidate(window_render(win));
}

/* The pointer shape of a client-area point: the resize cursor of the split axis
   over the separator, the up/down zoom arrow while the middle button is held on
   the media, the four-way pan arrow while a media drag is held down, the
   window's arrow everywhere else. */
HCURSOR input_cursor_at(Window* win, int x, int y)
{
    MediaSplit* split = render_split(window_render(win));

    if (g_separator_down)                     return split_separator_cursor(split);
    if (g_middle_zoom)                        return LoadCursor(NULL, IDC_SIZENS);
    if (g_button_down)                        return LoadCursor(NULL, IDC_SIZEALL);
    if (split_separator_grab(split, x, y))    return split_separator_cursor(split);
    return LoadCursor(NULL, IDC_ARROW);
}

void input_handle_mouse_down(Window* win, int x, int y)
{
    /* The press is on the window's own area, not on the text pane: the keys are
       the application's again. */
    TextView* pane = render_textview(window_render(win));
    if (pane) textview_clear_focus(pane);

    if (split_separator_grab(render_split(window_render(win)), x, y)) {
        g_separator_down = true;
        return;
    }

    g_button_down  = true;
    g_drag_active  = false;
    g_drag_x0 = g_drag_x1 = x;
    g_drag_y0 = g_drag_y1 = y;
}

void input_handle_mouse_up(Window* win, int x, int y)
{
    if (g_separator_down) {
        g_separator_down = false;
        return;
    }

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
        /* A click of the left button is a gesture: whatever is bound to it runs. */
        run_gesture_bindings(win, GEST_LEFT_CLICK, x, y);
    }

    g_button_down  = false;
    g_drag_active  = false;
}

/* The window lost mouse capture before the button came up: whatever drag was in
   progress is over, so the media stops following the pointer. */
void input_handle_capture_lost(Window* win)
{
    g_separator_down = false;
    g_middle_zoom    = false;

    if (!g_button_down) return;

    if (g_drag_active) g_drag_count++;
    g_button_down = false;
    g_drag_active = false;
}

/* Windows reports a double-click as press, double-click, release; the release is
   a left click of its own, so a double-click on the media both toggles fullscreen
   (the gesture binding) and runs whatever a single click runs. */
void input_handle_double_click(Window* win, int x, int y)
{
    run_gesture_bindings(win, GEST_DOUBLE_CLICK, x, y);
}

/* Right-click: bound to a command it runs that command, otherwise it opens the
   context menu at the pointer. */
void input_handle_right_click(Window* win, int x, int y)
{
    if (run_gesture_bindings(win, GEST_RIGHT_CLICK, x, y) == 0)
        window_menu_show(win, x, y);
}

/* The middle button: its gesture runs, and a press on the media opens the zoom
   mode - while it is held, the pointer's vertical movement zooms, held about the
   point the press landed on. The press takes the mouse capture so the pointer
   keeps reporting moves wherever it goes; `WM_SETCURSOR` is not sent while
   captured, so the pointer shape is installed here. */
void input_handle_middle_click(Window* win, int x, int y)
{
    run_gesture_bindings(win, GEST_MIDDLE_CLICK, x, y);

    if (gesture_area(win, x, y) != AREA_MEDIA) return;

    g_middle_zoom     = true;
    g_middle_anchor_x = x;
    g_middle_anchor_y = y;
    g_middle_last_y   = y;

    HWND hwnd = window_handle(win);
    if (hwnd) SetCapture(hwnd);
    SetCursor(input_cursor_at(win, x, y));
}

/* The middle button came up: the zoom mode ends with it. A left drag still in
   progress keeps the capture for itself. */
void input_handle_middle_release(Window* win, int x, int y)
{
    if (!g_middle_zoom) return;

    g_middle_zoom = false;

    HWND hwnd = window_handle(win);
    if (!g_button_down && GetCapture() == hwnd) ReleaseCapture();
    SetCursor(input_cursor_at(win, x, y));
}

/* The mouse back and forward buttons (XBUTTON1 and XBUTTON2). */
void input_handle_x_button(Window* win, int x, int y, int button)
{
    int gesture = (button == XBUTTON2) ? GEST_FORWARD_BUTTON : GEST_BACK_BUTTON;
    run_gesture_bindings(win, gesture, x, y);
}

/* Hands keyboard focus back to the window after a control is clicked. */
static void input_return_focus_to_window(Window* window)
{
    HWND hwnd = window_handle(window);
    if (hwnd && GetFocus() != hwnd) SetFocus(hwnd);
}

bool input_handle_command(Window* win, int control_id, int notification)
{
    /* A menu item's id is MENU_COMMAND_BASE + the command: it has no HWND, the
       id alone decides what runs. A bar button reports its own id. Scroll bars
       arrive through WM_HSCROLL, not WM_COMMAND. */
    if (control_id >= MENU_COMMAND_BASE) {
        Command cmd = (Command)(control_id - MENU_COMMAND_BASE);
        if (cmd <= 0 || cmd >= CMD_COUNT) return false;
        input_return_focus_to_window(win);
        input_execute_command(win, cmd);
        return true;
    }

    if (notification != BN_CLICKED) return false;
    Command cmd = ui_bar_command_for_id(window_bar(win), control_id);
    if (cmd == CMD_NONE) return false;

    /* Whatever was clicked holds the keyboard focus, and the window needs it
       back for the shortcuts to keep working. */
    input_return_focus_to_window(win);
    input_execute_command(win, cmd);
    return true;
}

/* A band slider: the thumb position is the high word of wParam, the request
   code the low word. The seek bar picks a frame; the volume bar a level. */
bool input_handle_scroll(Window* win, int request, int position, HWND control)
{
    if (control == ui_bar_control(window_bar(win), SLOT_SEEK)) {
        return ui_bar_seek_scroll(window_bar(win), request);
    }

    if (control == ui_bar_control(window_bar(win), SLOT_VOLUME)) {
        return ui_bar_volume_scroll(window_bar(win), request, position);
    }

    return false;
}

#ifndef WITHOUT_TESTS
int test_input_modifier_state(void) { return held_modifiers(); }

int test_input_command_exec_count(Command cmd)
{
    if (cmd < 0 || cmd >= CMD_COUNT) return 0;
    return g_command_counts[cmd];
}

int test_input_cursor_x(void)       { return g_cursor_x; }
int test_input_cursor_y(void)       { return g_cursor_y; }
int test_input_wheel_accum(void)    { return g_wheel_accum; }
int test_input_click_count(void)    { return g_click_count; }
int test_input_drag_count(void)     { return g_drag_count; }
int test_input_last_click_x(void)   { return g_last_click_x; }
int test_input_last_click_y(void)   { return g_last_click_y; }
bool test_input_drag_active(void)    { return g_drag_active; }
bool test_input_separator_drag(void) { return g_separator_down; }
bool test_input_middle_zoom(void)    { return g_middle_zoom; }
int test_input_drag_start_x(void)   { return g_drag_x0; }
int test_input_drag_start_y(void)   { return g_drag_y0; }
int test_input_drag_end_x(void)     { return g_drag_x1; }
int test_input_drag_end_y(void)     { return g_drag_y1; }

/* ------------------------------------------------------- input injection */

void test_input_pump(Window* win)
{
    MSG msg;
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
        render_refine(window_render(win));   /* the UI loop always gets a chance to finish a picture */
    }
}

void test_ui_send_key(Window* win, int vk)
{
    HWND hwnd = window_handle(win);
    if (!hwnd) return;
    PostMessageW(hwnd, WM_KEYDOWN, (WPARAM)vk, 0);
    PostMessageW(hwnd, WM_KEYUP,   (WPARAM)vk, 0);
    test_input_pump(win);
}

/* A key press with modifiers held: the modifier key messages are posted first,
   the key itself in the middle, the releases last. */
void test_ui_send_key_combo(Window* win, int vk, int mods)
{
    HWND hwnd = window_handle(win);
    if (!hwnd) return;

    static const int held[3] = { VK_CONTROL, VK_SHIFT, VK_MENU };
    static const int bit[3]  = { KEY_MOD_CTRL, KEY_MOD_SHIFT, KEY_MOD_ALT };

    for (int i = 0; i < 3; ++i)
        if (mods & bit[i]) PostMessageW(hwnd, WM_KEYDOWN, (WPARAM)held[i], 0);

    PostMessageW(hwnd, WM_KEYDOWN, (WPARAM)vk, 0);
    PostMessageW(hwnd, WM_KEYUP,   (WPARAM)vk, 0);

    for (int i = 2; i >= 0; --i)
        if (mods & bit[i]) PostMessageW(hwnd, WM_KEYUP, (WPARAM)held[i], 0);

    test_input_pump(win);
}

/* A control is "shown" when its WS_VISIBLE style bit is set. IsWindowVisible()
   cannot be used: the harness never shows the top-level window, so every child
   reports invisible no matter what the app did. */
bool test_ui_control_is_shown(HWND hwnd)
{
    if (!hwnd || !IsWindow(hwnd)) return false;
    return (GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_VISIBLE) != 0;
}

bool test_ui_click_button(Window* win, HWND hwnd)
{
    if (!test_ui_control_is_shown(hwnd)) return false;
    if (!IsWindowEnabled(hwnd)) return false;
    SendMessageW(hwnd, BM_CLICK, 0, 0);
    test_input_pump(win);
    return true;
}

void test_ui_mouse_move(Window* win, int x, int y)
{
    HWND hwnd = window_handle(win);
    if (!hwnd) return;
    PostMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELONG(x, y));
    test_input_pump(win);
}

/* x, y are client coordinates, as every caller thinks of the pointer. The
   wheel message the OS delivers carries them in screen coordinates, so the
   injection converts exactly like Windows does. */
void test_ui_mouse_wheel(Window* win, int x, int y, int delta)
{
    HWND hwnd = window_handle(win);
    if (!hwnd) return;
    POINT p = { x, y };
    ClientToScreen(hwnd, &p);
    PostMessageW(hwnd, WM_MOUSEWHEEL, (WPARAM)(delta << 16), MAKELONG(p.x, p.y));
    test_input_pump(win);
}

/* Press, move, release: counted as a drag, not a click. */
void test_ui_mouse_drag(Window* win, int x0, int y0, int x1, int y1)
{
    HWND hwnd = window_handle(win);
    if (!hwnd) return;
    test_ui_mouse_down(win, x0, y0);
    PostMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELONG((x0 + x1) / 2, (y0 + y1) / 2));
    PostMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELONG(x1, y1));
    test_ui_mouse_up(win, x1, y1);
}

/* A press the caller releases later: the pointer moves between the two calls. */
void test_ui_mouse_down(Window* win, int x, int y)
{
    HWND hwnd = window_handle(win);
    if (!hwnd) return;
    PostMessageW(hwnd, WM_LBUTTONDOWN, 0, MAKELONG(x, y));
    test_input_pump(win);
}

void test_ui_mouse_up(Window* win, int x, int y)
{
    HWND hwnd = window_handle(win);
    if (!hwnd) return;
    PostMessageW(hwnd, WM_LBUTTONUP, 0, MAKELONG(x, y));
    test_input_pump(win);
}

/* Press and release without moving: counted as a click. */
void test_ui_mouse_click(Window* win, int x, int y)
{
    HWND hwnd = window_handle(win);
    if (!hwnd) return;
    PostMessageW(hwnd, WM_LBUTTONDOWN, 0, MAKELONG(x, y));
    PostMessageW(hwnd, WM_LBUTTONUP,   0, MAKELONG(x, y));
    test_input_pump(win);
}

void test_ui_mouse_double_click(Window* win, int x, int y)
{
    HWND hwnd = window_handle(win);
    if (!hwnd) return;
    /* The messages the system really sends for one double-click. */
    PostMessageW(hwnd, WM_LBUTTONDOWN,   0, MAKELONG(x, y));
    PostMessageW(hwnd, WM_LBUTTONDBLCLK, 0, MAKELONG(x, y));
    PostMessageW(hwnd, WM_LBUTTONUP,     0, MAKELONG(x, y));
    test_input_pump(win);
}

void test_ui_mouse_right_click(Window* win, int x, int y)
{
    HWND hwnd = window_handle(win);
    if (!hwnd) return;
    PostMessageW(hwnd, WM_RBUTTONDOWN, 0, MAKELONG(x, y));
    test_input_pump(win);
}

void test_ui_mouse_middle_down(Window* win, int x, int y)
{
    HWND hwnd = window_handle(win);
    if (!hwnd) return;
    PostMessageW(hwnd, WM_MBUTTONDOWN, 0, MAKELONG(x, y));
    test_input_pump(win);
}

void test_ui_mouse_middle_up(Window* win, int x, int y)
{
    HWND hwnd = window_handle(win);
    if (!hwnd) return;
    PostMessageW(hwnd, WM_MBUTTONUP, 0, MAKELONG(x, y));
    test_input_pump(win);
}

void test_ui_mouse_middle_click(Window* win, int x, int y)
{
    test_ui_mouse_middle_down(win, x, y);
    test_ui_mouse_middle_up(win, x, y);
}

/* One press-release of the mouse back (XBUTTON1) or forward (XBUTTON2) button. */
static void test_ui_mouse_x_button(Window* win, int x, int y, int button)
{
    HWND hwnd = window_handle(win);
    if (!hwnd) return;

    int vk = (button == XBUTTON2) ? VK_XBUTTON2 : VK_XBUTTON1;
    /* Windows sends the button number in the high word and the vk code in the
       low word (WM_XBUTTONUP: HIWORD is 1 for back, 2 for forward). */
    WPARAM wp = (WPARAM)(((unsigned)button << 16) | (unsigned)vk);
    PostMessageW(hwnd, WM_XBUTTONDOWN, wp, MAKELONG(x, y));
    PostMessageW(hwnd, WM_XBUTTONUP,   wp, MAKELONG(x, y));
    test_input_pump(win);
}

void test_ui_mouse_back_click(Window* win, int x, int y)    { test_ui_mouse_x_button(win, x, y, XBUTTON1); }
void test_ui_mouse_forward_click(Window* win, int x, int y) { test_ui_mouse_x_button(win, x, y, XBUTTON2); }
#endif // !WITHOUT_TESTS
