#include "definc.h"
#include "application_windows.h"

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
#include "ui_menu.h"
#include "ui_layer_menu.h"
#include "anim.h"
#include "reference.h"
#include "trash.h"
#include "dialog/ui_rename.h"

/* ---------------------------------------------------------------- bindings */

/* Bindings live in the config, so rebinding is just another config key. A press
 * or gesture runs every command bound to it. */

static bool key_binding_matches(const Binding* b, int vk, int mods)
{
    return b->kind == TRIG_KEY && b->code == vk && b->mods == mods;
}

static bool gesture_binding_matches(const Binding* b, int gesture, int area)
{
    if (b->kind != TRIG_MOUSE || b->code != gesture) return false;
    return b->area == area;
}

/* Any part of the display area: the whole of it, a quarter, or the middle half. */
static bool area_is_display(int area)
{
    return area == AREA_DISPLAY ||
           area == AREA_DISPLAY_LEFT_QUARTER ||
           area == AREA_DISPLAY_RIGHT_QUARTER ||
           area == AREA_DISPLAY_CENTER_HALF;
}

/* The area above one in the ladder, -1 at the top of it. */
static int area_above(int area)
{
    switch (area) {
        case AREA_DISPLAY_LEFT_QUARTER:  return AREA_DISPLAY;
        case AREA_DISPLAY_RIGHT_QUARTER: return AREA_DISPLAY;
        case AREA_DISPLAY_CENTER_HALF:   return AREA_DISPLAY;
        case AREA_DISPLAY:               return AREA_ANY;
        case AREA_SEPARATOR:             return AREA_ANY;
        default:                         return -1;
    }
}

/* Where a pointer's gesture lands: the split separator, the control-bar band
 * (which is UI, not media), the first or last quarter of the display area, or the
 * middle half left over between the two quarters. */
static int gesture_region(Window* win, int x, int y)
{
    if (split_separator_grab(render_split(window_render(win)), x, y)) return AREA_SEPARATOR;

    int w = 0, h = 0;
    window_get_client_size(win, &w, &h);

    RECT band, display;
    ui_bar_band_rect(window_bar(win), w, h, &band, &display);
    if (band.right > band.left && band.bottom > band.top &&
        x >= band.left && x < band.right && y >= band.top && y < band.bottom) return AREA_ANY;

    int quarter = (display.right - display.left) / 4;
    if (quarter > 0) {
        if (x < display.left + quarter) return AREA_DISPLAY_LEFT_QUARTER;
        if (x >= display.right - quarter) return AREA_DISPLAY_RIGHT_QUARTER;
        return AREA_DISPLAY_CENTER_HALF;
    }
    return AREA_DISPLAY;
}

/* Whether the state on screen can carry a command right now: the one source of
 * single source of that answer, for menu greying and gesture coalescing alike. */
bool input_command_is_possible(Window* win, Command cmd)
{
    Render* r = window_render(win);
    Media* item = render_media(r);
    bool viewable = item && media_can_display(item);

    switch (cmd) {
        case CMD_NONE:              return false;
        case CMD_PREV:              return vo_has_prev(window_view_order(win));
        case CMD_NEXT:              return vo_has_next(window_view_order(win));
        case CMD_ENTER_FULLSCREEN:  return !window_is_fullscreen(win);
        case CMD_EXIT_FULLSCREEN:   return window_is_fullscreen(win);
        case CMD_ZOOM_CYCLE:
        case CMD_ZOOM_AUTO:
        case CMD_ZOOM_FIT:
        case CMD_ZOOM_FILL:
        case CMD_ZOOM_HUNDRED:
        case CMD_ZOOM_IN:
        case CMD_ZOOM_OUT:          return viewable && media_kind(item) != KIND_TEXT;
        case CMD_PAN_LEFT:
        case CMD_PAN_RIGHT:
        case CMD_PAN_UP:
        case CMD_PAN_DOWN:          return viewable;
        case CMD_AUTO_SEPARATOR:    return split_active(render_split(r));
        case CMD_PLAY_PAUSE:        return ui_bar_playable(window_bar(win));
        case CMD_PLAY:              return ui_bar_playable(window_bar(win)) &&
                                          !ui_bar_playing(window_bar(win));
        case CMD_PAUSE:             return ui_bar_playing(window_bar(win));
        case CMD_PREV_FRAME:
        case CMD_NEXT_FRAME:
        case CMD_SEEK_BACK:
        case CMD_SEEK_FORWARD:      return item && media_is_animated(item);
        case CMD_VOLUME_UP:
        case CMD_VOLUME_DOWN:
        case CMD_VOLUME_MUTE:       return ui_bar_has_audio(window_bar(win));
        case CMD_LAYERS:
        case CMD_RESET_LAYERS:      return item && media_layer_count(item) > 0;
        case CMD_CLOSE_LAYER_MENU:  return layer_menu_is_open(window_layer_menu(win));
        case CMD_RENAME_CONFIRM:    return rename_dialog_can_confirm(rename_dialog_of(win));
        case CMD_RENAME_CANCEL:     return rename_dialog_of(win) != NULL;
        case CMD_SETTINGS_CLOSE:    return app_settings_window(window_app(win)) != NULL;
        case CMD_OPEN_EXTERNALLY:
        case CMD_RELOAD:
        case CMD_SHOW_IN_EXPLORER:
        case CMD_RENAME:
        case CMD_COPY_FILENAME:
        case CMD_COPY_REFERENCE:
        case CMD_MOVE_TO_TRASH:     return item && media_current_path(item) != NULL;
        default:                    return true;
    }
}

static int run_key_bindings(Window* win, int vk, int mods)
{
    const Config* c = window_config(win);
    int ran = 0;

    for (int cmd = 1; cmd < CMD_COUNT; ++cmd)
        for (int i = 0; i < c->binding_count[cmd]; ++i)
            if (key_binding_matches(&c->bindings[cmd][i], vk, mods)) {
                input_execute_command(win, (Command)cmd);
                ++ran;
            }

    return ran;
}

/* A gesture runs every command bound to the most specific area it lands in whose
 * command can run; when none of them can, the area above it is tried, and so on. */
static int run_gesture_bindings(Window* win, int gesture, int x, int y)
{
    const Config* c = window_config(win);

    for (int area = gesture_region(win, x, y); area >= 0; area = area_above(area)) {
        int ran = 0;

        for (int cmd = 1; cmd < CMD_COUNT; ++cmd)
            for (int i = 0; i < c->binding_count[cmd]; ++i)
                if (gesture_binding_matches(&c->bindings[cmd][i], gesture, area) &&
                    input_command_is_possible(win, (Command)cmd)) {
                    input_execute_command(win, (Command)cmd);
                    ++ran;
                }

        if (ran) return ran;
    }

    return 0;
}

/* -------------------------------------------------------------- modifiers */

#ifndef WITHOUT_TESTS
static unsigned modifier_of(int vk)
{
    if (vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL) return KEY_MOD_CTRL;
    if (vk == VK_SHIFT   || vk == VK_LSHIFT   || vk == VK_RSHIFT)   return KEY_MOD_SHIFT;
    if (vk == VK_MENU    || vk == VK_LMENU    || vk == VK_RMENU)    return KEY_MOD_ALT;
    return 0;
}
#endif // !WITHOUT_TESTS

/* The modifier mask in effect for a key press. In self-test mode nothing is
 * really pressed, so the state tracked per key message is the only source. */
static int held_modifiers(const Input* in)
{
#ifndef WITHOUT_TESTS
    if (stubs_active()) return (int)in->_mod_state;
#endif
    (void)in;

    int m = 0;
    if (GetAsyncKeyState(VK_CONTROL) & 0x8000) m |= KEY_MOD_CTRL;
    if (GetAsyncKeyState(VK_SHIFT)   & 0x8000) m |= KEY_MOD_SHIFT;
    if (GetAsyncKeyState(VK_MENU)    & 0x8000) m |= KEY_MOD_ALT;
    return m;
}

void input_init(Input* in, Window* owner_window)
{
    app_assert(in != NULL);
    app_assert(owner_window != NULL);
    gesture_init(&in->_drag, owner_window, PAN_DEVICE_MOUSE);
}

void input_fini(Input* in)
{
    app_assert(in != NULL);
    gesture_fini(&in->_drag);
}

void input_handle_key(Window* win, int vk)
{
    Input* in = window_input(win);
#ifndef WITHOUT_TESTS
    in->_mod_state |= modifier_of(vk);
#endif
    run_key_bindings(win, vk, held_modifiers(in));
}

void input_handle_key_release(Window* win, int vk)
{
#ifndef WITHOUT_TESTS
    window_input(win)->_mod_state &= ~modifier_of(vk);
#endif
}

/* ------------------------------------------------------------- dispatch */

/* A jump along the run of the media on screen: `direction` steps of
 * seek-step-seconds. Playback is not touched. */
static void seek_along_run(Window* win, Media* item, int direction)
{
    double seconds = window_config(win)->seek_step_seconds;
    int step_ms = (int)(seconds * 1000.0 + 0.5);
    if (step_ms <= 0) return;

    int at = item ? media_position_ms(item) : -1;
    if (at < 0) return;

    media_seek_ms(item, at + direction * step_ms);
}

/* Where the context menu comes up when no pointer gesture opened it: the pointer
 * when it sits inside the client area, the middle of the client area otherwise. */
static void menu_anchor(Window* win, int* x, int* y)
{
    int cw = 0, ch = 0;
    window_get_client_size(win, &cw, &ch);

    POINT pt;
    HWND hwnd = window_handle(win);
    if (hwnd && GetCursorPos(&pt) && app_ScreenToClient(window_app(win), hwnd, &pt) &&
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

#ifndef WITHOUT_TESTS
    window_input(win)->_command_counts[(int)cmd]++;
#endif // !WITHOUT_TESTS

    /* Zoom and pan steer the media on screen; with no media there is nothing to
     * move. */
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
        case CMD_SHOW_IN_EXPLORER: {
            const char* path = split_side_a_path(render_split(window_render(win)));
            if (path) show_in_explorer(window_app(win), path, vo_origin_window(window_view_order(win)));
            break;
        }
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
            if (view) transform_zoom_in(view, false);
            ui_invalidate(window_render(win));
            break;
        case CMD_ZOOM_OUT:
            if (view) transform_zoom_out(view, false);
            ui_invalidate(window_render(win));
            break;
        case CMD_PAN_LEFT:
        case CMD_PAN_RIGHT:
        case CMD_PAN_UP:
        case CMD_PAN_DOWN: {
            /* Each key moves one axis. A looks further left, sliding the media right;
             * pan-invert reverses that. */
            int step_x, step_y;
            if (view) {
                transform_pan_delta(view, &step_x, &step_y);
                if (window_config(win)->pan_invert) { step_x = -step_x; step_y = -step_y; }
                switch (cmd) {
                    case CMD_PAN_LEFT:  transform_pan(view,  step_x, 0, false); break;
                    case CMD_PAN_RIGHT: transform_pan(view, -step_x, 0, false); break;
                    case CMD_PAN_UP:    transform_pan(view, 0,  step_y, false); break;
                    default:            transform_pan(view, 0, -step_y, false); break;  /* CMD_PAN_DOWN */
                }
            }
            ui_invalidate(window_render(win));
            break;
        }
        case CMD_AUTO_SEPARATOR:
            /* The press that triggered the command holds the separator: the
             * drag ends here, so a later move does not drag the separator back
             * to the pointer. */
            window_input(win)->_separator_down = false;
            split_separator_auto(render_split(window_render(win)));
            ui_invalidate(window_render(win));
            break;
        case CMD_OPEN_EXTERNALLY: {
            const char* path = item ? media_current_path(item) : NULL;
            if (path && path[0]) open_externally(window_app(win), path);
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
                if (abs) { copy_to_clipboard(window_app(win), abs); free(abs); }
            }
            break;
        }
        case CMD_COPY_REFERENCE: {
            char* ref = screen_reference(window_render(win));
            if (ref) { copy_to_clipboard(window_app(win), ref); free(ref); }
            break;
        }
        case CMD_MOVE_TO_TRASH:
            window_trash_current_unit(win);
            break;
        case CMD_RENAME:
            if (item) rename_dialog_open(win);
            break;
        case CMD_RENAME_CONFIRM:
            rename_dialog_confirm(rename_dialog_of(win));
            break;
        case CMD_RENAME_CANCEL:
            rename_dialog_close(rename_dialog_of(win));
            break;
        case CMD_CLOSE_APP:
            window_request_close(win);
            break;
        case CMD_ABOUT:
            window_toggle_about(win);
            break;
        case CMD_SETTINGS:
            window_toggle_settings(win);
            break;
        case CMD_SETTINGS_CLOSE:
            app_settings_close(window_app(win));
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
        case CMD_PLAY:
            ui_bar_set_playing(window_bar(win), true);
            break;
        case CMD_PAUSE:
            ui_bar_set_playing(window_bar(win), false);
            break;
        case CMD_LAYERS: {
            /* The keyboard or a click on the button: the list stands at the
             * button and takes the pointer as its own press. */
            int bx = 0, by = 0, bw = 0, bh = 0;
            if (ui_bar_control_box(window_bar(win), SLOT_LAYERS, &bx, &by, &bw, &bh))
                layer_menu_toggle(window_layer_menu(win), bx + bw / 2, by + bh / 2);
            break;
        }
        case CMD_CLOSE_LAYER_MENU:
            layer_menu_close(window_layer_menu(win));
            break;
        case CMD_RESET_LAYERS: {
            Media* item = render_media(window_render(win));
            if (item && media_layers_put_back(item)) {
                layer_menu_close(window_layer_menu(win));
                render_recompose(window_render(win));
            }
            break;
        }
        case CMD_PREV_FRAME:
            if (anim)   anim_step(anim, -1);
            else if (video) video_step_frame(video, -1);
            break;
        case CMD_NEXT_FRAME:
            if (anim)   anim_step(anim, 1);
            else if (video) video_step_frame(video, 1);
            break;
        case CMD_SEEK_BACK:    seek_along_run(win, item, -1); break;
        case CMD_SEEK_FORWARD: seek_along_run(win, item, 1);  break;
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
            break;
    }
}

void input_handle_mouse_move(Window* win, int x, int y)
{
    Input* in = window_input(win);
#ifndef WITHOUT_TESTS
    in->_cursor_x = x;
    in->_cursor_y = y;
#endif // !WITHOUT_TESTS

    if (in->_separator_down) {
        split_separator_drag(render_split(window_render(win)), x, y);
        ui_invalidate(window_render(win));
        return;
    }

    if (in->_middle_zoom) {
        /* The pointer's height is the zoom dial: only the vertical distance it
         * travelled since the last move counts. The zoom is held about the point
         * the hold started at, not about the pointer. */
        int dy = y - in->_middle_last_y;
        in->_middle_last_y = y;
        if (!dy) return;

        /* Zoom needs media the composite can draw: decoded pixels or vector
         * geometry. */
        Media* item = render_media(window_render(win));
        if (!item || (!media_has_pixels(item) && !media_is_vector(item))) return;

        int local_x, local_y;
        split_media_pointer(render_split(window_render(win)),
                            in->_middle_anchor_x, in->_middle_anchor_y, &local_x, &local_y);
        transform_zoom_about_pointer_dy(media_view(item), local_x, local_y, dy, false);
        ui_invalidate(window_render(win));
        return;
    }

    if (!in->_button_down) return;

    if (x != in->_drag_x0 || y != in->_drag_y0) in->_drag_active = true;
    if (in->_drag_active) {
        /* The drag is a pan held by one contact: it may navigate when the button
         * comes up. */
        GestureContact contact = { 0u, (long long)x * MP_PER_PIXEL, (long long)y * MP_PER_PIXEL };
        gesture_apply(&in->_drag, &contact, 1, false, 0, 0);

        in->_drag_x1 = x;
        in->_drag_y1 = y;
    }
}

void input_handle_mouse_wheel(Window* win, int x, int y, int delta)
{
    /* While two fingers are on the pad, the pad owns the zoom: the wheel does
     * nothing, not even accumulate. */
    if (touchpad_motion_gesture_active(window_touchpad(win))) return;

    Input* in = window_input(win);
#ifndef WITHOUT_TESTS
    in->_cursor_x = x;
    in->_cursor_y = y;
    in->_wheel_accum += delta;
#endif // !WITHOUT_TESTS

    /* Zoom needs media the composite can draw: decoded pixels or vector
     * geometry. */
    Media* item = render_media(window_render(win));
    if (!delta || !item || (!media_has_pixels(item) && !media_is_vector(item))) return;

    /* A notch is WHEEL_DELTA units. Windows can deliver several notches in one
     * message, so each of them is applied as its own step: ten notches zoom by
     * ten steps, exactly like ten separate clicks. */
    int notches = (delta > 0 ? delta : -delta) / WHEEL_DELTA;
    if (notches < 1) notches = 1;

    int dir = delta > 0 ? 1 : -1;

    /* The zoom is anchored where the pointer is, in the coordinates of the pane
     * that holds the media. */
    int local_x, local_y;
    split_media_pointer(render_split(window_render(win)), x, y, &local_x, &local_y);

    for (int i = 0; i < notches; ++i)
        transform_zoom_about(media_view(item), local_x, local_y, dir, false);

    ui_invalidate(window_render(win));
}

/* The window's client origin shifted by (dx,dy) screen pixels while a press is
 * held: the anchors are client coordinates, so they move with the window. A
 * pointer that never moved reads as exactly that shift - the system's own
 * WM_MOUSEMOVE for the window having moved under it - and does not make the
 * press a drag. */
void input_reanchor_press(Window* win, int dx, int dy)
{
    Input* in = window_input(win);
    if (!in->_button_down) return;

    bool moved = (in->_drag_x1 != in->_drag_x0 || in->_drag_y1 != in->_drag_y0)
              && (in->_drag_x1 != in->_drag_x0 + dx || in->_drag_y1 != in->_drag_y0 + dy);

    in->_drag_x0 += dx;
    in->_drag_y0 += dy;
    in->_drag_x1 = moved ? in->_drag_x1 + dx : in->_drag_x0;
    in->_drag_y1 = moved ? in->_drag_y1 + dy : in->_drag_y0;
    in->_drag_active = moved;

    /* The gesture's contact follows the window too: a pan held across the move is
     * measured from the reanchored point. */
    GestureContact anchor = { 0u, (long long)in->_drag_x1 * MP_PER_PIXEL,
                              (long long)in->_drag_y1 * MP_PER_PIXEL };
    gesture_note_contacts(&in->_drag, &anchor, 1);

    if (in->_middle_zoom) {
        in->_middle_anchor_x += dx;
        in->_middle_anchor_y += dy;
        in->_middle_last_y   += dy;
    }
}

/* The pointer shape of a client-area point: the resize cursor of the split axis
 * over the separator, the up/down zoom arrow while the middle button is held on
 * the media, the four-way pan arrow while a media drag is held down, the
 * window's arrow everywhere else. */
HCURSOR input_cursor_at(Window* win, int x, int y)
{
    const Input* in = window_input(win);
    MediaSplit* split = render_split(window_render(win));

    if (in->_separator_down)                   return split_separator_cursor(split);
    if (in->_middle_zoom) {
        HCURSOR c = LoadCursor(NULL, IDC_SIZENS);
        gle_warnif(!c);
        return c;
    }
    if (in->_button_down) {
        HCURSOR c = LoadCursor(NULL, IDC_SIZEALL);
        gle_warnif(!c);
        return c;
    }
    if (split_separator_grab(split, x, y))     return split_separator_cursor(split);
    HCURSOR arrow = LoadCursor(NULL, IDC_ARROW);
    gle_warnif(!arrow);
    return arrow;
}

void input_handle_mouse_down(Window* win, int x, int y)
{
    /* The press is on the window's own area, not on the text pane: the keys are
     * the application's again. */
    TextView* pane = render_textview(window_render(win));
    if (pane) textview_clear_focus(pane);

    Input* in = window_input(win);
    if (split_separator_grab(render_split(window_render(win)), x, y)) {
        in->_separator_down = true;
        return;
    }

    /* A press takes the pan in hand: media coasting from the gesture before it stops. */
    pannav_stop_coast(window_pannav(win));

    in->_button_down  = true;
    in->_drag_active  = false;
    in->_drag_x0 = in->_drag_x1 = x;
    in->_drag_y0 = in->_drag_y1 = y;

    /* The contact the drag folds from is the point the button came down on. */
    GestureContact down = { 0u, (long long)x * MP_PER_PIXEL, (long long)y * MP_PER_PIXEL };
    gesture_note_contacts(&in->_drag, &down, 1);
}

void input_handle_mouse_up(Window* win, int x, int y)
{
    Input* in = window_input(win);

    if (in->_separator_down) {
        in->_separator_down = false;
        return;
    }

    /* A release that no press started is the end of nothing: counting it as a
     * click would play/pause the media for a message this window never began. */
    if (!in->_button_down) return;

    if (in->_drag_active) {
#ifndef WITHOUT_TESTS
        in->_drag_count++;
#endif // !WITHOUT_TESTS
        /* The button is up: the pan ends with the motion its last frame made. */
        gesture_apply(&in->_drag, NULL, 0, false, 0, 0);

        in->_drag_x1 = x;
        in->_drag_y1 = y;
    } else {
#ifndef WITHOUT_TESTS
        in->_click_count++;
        in->_last_click_x = x;
        in->_last_click_y = y;
#endif // !WITHOUT_TESTS
        /* A click of the left button is a gesture: whatever is bound to it runs. */
        run_gesture_bindings(win, GEST_LEFT_CLICK, x, y);
    }

    in->_button_down  = false;
    in->_drag_active  = false;
}

/* The window lost mouse capture before the button came up: whatever drag was in
 * progress is over, so the media stops following the pointer. */
void input_handle_capture_lost(Window* win)
{
    Input* in = window_input(win);
    in->_separator_down = false;
    in->_middle_zoom    = false;

    if (!in->_button_down) return;

#ifndef WITHOUT_TESTS
    if (in->_drag_active) in->_drag_count++;
#endif // !WITHOUT_TESTS
    gesture_apply(&in->_drag, NULL, 0, false, 0, 0);
    in->_button_down = false;
    in->_drag_active = false;
}

/* The double-click message stands for the second press of a press-release-press
 * pair: its gesture runs, and the press handling runs too, so the release that
 * follows is a click of its own. A double-click on the media therefore runs the
 * single-click gesture twice. */
void input_handle_double_click(Window* win, int x, int y)
{
    run_gesture_bindings(win, GEST_DOUBLE_CLICK, x, y);
}

/* A finger that came down and up on the window without moving: the tap gesture
 * runs at that client point. A tap that pairs with the one before it runs the
 * double-tap gesture on top of it, the way a mouse double-click runs the click
 * gesture of its second press too. */
void input_handle_touch_tap(Window* win, int x, int y, bool paired)
{
    TextView* pane = render_textview(window_render(win));
    if (pane) textview_clear_focus(pane);

    run_gesture_bindings(win, GEST_TAP, x, y);
    if (paired) run_gesture_bindings(win, GEST_DOUBLE_TAP, x, y);
}

/* Right-click: bound to a command it runs that command, otherwise it opens the
 * context menu at the pointer. */
void input_handle_right_click(Window* win, int x, int y)
{
    if (run_gesture_bindings(win, GEST_RIGHT_CLICK, x, y) == 0)
        window_menu_show(win, x, y);
}

/* The middle button: its gesture runs, and a press on the media opens the zoom
 * mode - while it is held, the pointer's vertical movement zooms, held about the
 * point the press landed on. The press takes the mouse capture so the pointer
 * keeps reporting moves wherever it goes; `WM_SETCURSOR` is not sent while
 * captured, so the pointer shape is installed here. */
void input_handle_middle_click(Window* win, int x, int y)
{
    run_gesture_bindings(win, GEST_MIDDLE_CLICK, x, y);

    if (!area_is_display(gesture_region(win, x, y))) return;

    Input* in = window_input(win);
    in->_middle_zoom     = true;
    in->_middle_anchor_x = x;
    in->_middle_anchor_y = y;
    in->_middle_last_y   = y;

    HWND hwnd = window_handle(win);
    if (hwnd) app_SetCapture(window_app(win), hwnd);
    SetCursor(input_cursor_at(win, x, y));
}

/* The middle button came up: the zoom mode ends with it. A left drag still in
 * progress keeps the capture for itself. */
void input_handle_middle_release(Window* win, int x, int y)
{
    Input* in = window_input(win);
    if (!in->_middle_zoom) return;

    in->_middle_zoom = false;

    HWND hwnd = window_handle(win);
    if (!in->_button_down && app_GetCapture(window_app(win)) == hwnd)
        gle_warnif(!app_ReleaseCapture(window_app(win)));
    SetCursor(input_cursor_at(win, x, y));
}

bool input_middle_zoom_active(Window* win) { return window_input(win)->_middle_zoom; }

/* The mouse back and forward buttons (XBUTTON1 and XBUTTON2). */
void input_handle_x_button(Window* win, int x, int y, int button)
{
    int gesture = (button == XBUTTON2) ? GEST_FORWARD_BUTTON : GEST_BACK_BUTTON;
    run_gesture_bindings(win, gesture, x, y);
}

/* Hands keyboard focus back to the window after a control is clicked. A layer
 * flip does not: the layer list keeps the focus so its keys keep working. */
static void input_return_focus_to_window(Window* window)
{
    HWND hwnd = window_handle(window);
    if (hwnd && app_GetFocus(window_app(window)) != hwnd) gle_warnif(!app_SetFocus(window_app(window), hwnd));
}

bool input_handle_command(Window* win, int control_id, int notification)
{
    /* A menu item's id is MENU_COMMAND_BASE + the command: it has no HWND, the
     * id alone decides what runs. A bar button reports its own id. Scroll bars
     * arrive through WM_HSCROLL, not WM_COMMAND. */
    /* A layer entry's id is MENU_LAYER_ID_BASE + the layer index: it flips that
     * layer and composes the picture again from the context still open. */
    if (control_id >= MENU_LAYER_ID_BASE) {
        Media* item = render_media(window_render(win));
        if (!item) return false;
        if (!media_toggle_layer(item, control_id - MENU_LAYER_ID_BASE)) return false;
        render_recompose(window_render(win));
        return true;
    }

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
     * back for the shortcuts to keep working. */
    input_return_focus_to_window(win);
    input_execute_command(win, cmd);
    return true;
}

/* A band slider: the thumb position is the high word of wParam, the request
 * code the low word. The seek bar picks a frame; the volume bar a level. */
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
int test_input_modifier_state(Window* win) { return held_modifiers(window_input(win)); }

int test_input_command_exec_count(Window* win, Command cmd)
{
    if (cmd < 0 || cmd >= CMD_COUNT) return 0;
    return window_input(win)->_command_counts[(int)cmd];
}

int test_input_cursor_x(Window* win)       { return window_input(win)->_cursor_x; }
int test_input_cursor_y(Window* win)       { return window_input(win)->_cursor_y; }
int test_input_wheel_accum(Window* win)    { return window_input(win)->_wheel_accum; }
int test_input_click_count(Window* win)    { return window_input(win)->_click_count; }
int test_input_drag_count(Window* win)     { return window_input(win)->_drag_count; }
int test_input_last_click_x(Window* win)   { return window_input(win)->_last_click_x; }
int test_input_last_click_y(Window* win)   { return window_input(win)->_last_click_y; }
bool test_input_drag_active(Window* win)    { return window_input(win)->_drag_active; }
bool test_input_separator_drag(Window* win) { return window_input(win)->_separator_down; }
bool test_input_middle_zoom(Window* win)    { return window_input(win)->_middle_zoom; }
int test_input_drag_start_x(Window* win)   { return window_input(win)->_drag_x0; }
int test_input_drag_start_y(Window* win)   { return window_input(win)->_drag_y0; }
int test_input_drag_end_x(Window* win)     { return window_input(win)->_drag_x1; }
int test_input_drag_end_y(Window* win)     { return window_input(win)->_drag_y1; }

/* ------------------------------------------------------- input injection */

void test_input_pump(Window* win)
{
    MSG msg;
    while (app_PeekMessageW(window_app(win), &msg, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        app_DispatchMessageW(window_app(win), &msg);
        render_refine(window_render(win));   /* the UI loop always gets a chance to finish a picture */
    }
}

/* A pointer message aimed at `hwnd` (client point of that window). While another
 * window holds the mouse capture, the pointer belongs to it: the message goes
 * there instead, its point carried into that window's client frame. The mock
 * window table does the same inside `mock_PostMessageW`. */
void test_ui_post_pointer(Window* win, HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    app_assert(win != NULL);
    app_assert(hwnd != NULL);

    Application* app = window_app(win);
    HWND capt = app_GetCapture(app);
    if (capt && capt != hwnd) {
        POINT p = { (int)(short)LOWORD(lp), (int)(short)HIWORD(lp) };
        if (app_ClientToScreen(app, hwnd, &p) && app_ScreenToClient(app, capt, &p))
            lp = MAKELONG((short)p.x, (short)p.y);
        hwnd = capt;
    }
    gle_warnif(!app_PostMessageW(app, hwnd, msg, wp, lp));
}

/* A touch contact message: pointer messages come from the system, so they are
 * sent to the window procedure directly and the queue pumped afterwards. */
void test_ui_send_pointer(Window* win, HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    app_assert(win != NULL);
    app_assert(hwnd != NULL);
    app_assert(app_IsWindow(window_app(win), hwnd) != FALSE);

    app_SendMessageW(window_app(win), hwnd, msg, wp, lp);
    test_input_pump(win);
}

void test_ui_send_key(Window* win, int vk)
{
    HWND hwnd = window_handle(win);
    if (!hwnd) return;
    gle_warnif(!app_PostMessageW(window_app(win), hwnd, WM_KEYDOWN, (WPARAM)vk, 0));
    gle_warnif(!app_PostMessageW(window_app(win), hwnd, WM_KEYUP,   (WPARAM)vk, 0));
    test_input_pump(win);
}

/* A key press with modifiers held: the modifier key messages are posted first,
 * the key itself in the middle, the releases last. */
void test_ui_send_key_combo(Window* win, int vk, int mods)
{
    HWND hwnd = window_handle(win);
    if (!hwnd) return;

    static const int held[3] = { VK_CONTROL, VK_SHIFT, VK_MENU };
    static const int bit[3]  = { KEY_MOD_CTRL, KEY_MOD_SHIFT, KEY_MOD_ALT };

    for (int i = 0; i < 3; ++i)
        if (mods & bit[i]) gle_warnif(!app_PostMessageW(window_app(win), hwnd, WM_KEYDOWN, (WPARAM)held[i], 0));

    gle_warnif(!app_PostMessageW(window_app(win), hwnd, WM_KEYDOWN, (WPARAM)vk, 0));
    gle_warnif(!app_PostMessageW(window_app(win), hwnd, WM_KEYUP,   (WPARAM)vk, 0));

    for (int i = 2; i >= 0; --i)
        if (mods & bit[i]) gle_warnif(!app_PostMessageW(window_app(win), hwnd, WM_KEYUP, (WPARAM)held[i], 0));

    test_input_pump(win);
}

/* A control is "shown" when its WS_VISIBLE style bit is set. IsWindowVisible()
 * cannot be used: the harness never shows the top-level window, so every child
 * reports invisible no matter what the app did. */
bool test_ui_control_is_shown(HWND hwnd)
{
    if (!hwnd || !app_IsWindow(mainthread_try_getapp(), hwnd)) return false;
    return (app_GetWindowLongPtrW(mainthread_try_getapp(), hwnd, GWL_STYLE) & WS_VISIBLE) != 0;
}

bool test_ui_click_button(Window* win, HWND hwnd)
{
    if (!test_ui_control_is_shown(hwnd)) return false;
    if (!app_IsWindowEnabled(window_app(win), hwnd)) return false;
    app_SendMessageW(window_app(win), hwnd, BM_CLICK, 0, 0);
    test_input_pump(win);
    return true;
}

void test_ui_mouse_move(Window* win, int x, int y)
{
    HWND hwnd = window_handle(win);
    if (!hwnd) return;
    test_ui_post_pointer(win, hwnd, WM_MOUSEMOVE, 0, MAKELONG(x, y));
    test_input_pump(win);
}

/* x, y are client coordinates, as every caller thinks of the pointer. The
 * wheel message the OS delivers carries them in screen coordinates, so the
 * injection converts exactly like Windows does. */
void test_ui_mouse_wheel(Window* win, int x, int y, int delta)
{
    HWND hwnd = window_handle(win);
    if (!hwnd) return;
    POINT p = { x, y };
    gle_warnif(!app_ClientToScreen(window_app(win), hwnd, &p));
    gle_warnif(!app_PostMessageW(window_app(win), hwnd, WM_MOUSEWHEEL, (WPARAM)(delta << 16), MAKELONG(p.x, p.y)));
    test_input_pump(win);
}

/* Press, move, release: counted as a drag, not a click. */
void test_ui_mouse_drag(Window* win, int x0, int y0, int x1, int y1)
{
    HWND hwnd = window_handle(win);
    if (!hwnd) return;
    test_ui_mouse_down(win, x0, y0);
    test_ui_post_pointer(win, hwnd, WM_MOUSEMOVE, 0, MAKELONG((x0 + x1) / 2, (y0 + y1) / 2));
    test_ui_post_pointer(win, hwnd, WM_MOUSEMOVE, 0, MAKELONG(x1, y1));
    test_ui_mouse_up(win, x1, y1);
}

/* A press the caller releases later: the pointer moves between the two calls. */
void test_ui_mouse_down(Window* win, int x, int y)
{
    HWND hwnd = window_handle(win);
    if (!hwnd) return;
    test_ui_post_pointer(win, hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(x, y));
    test_input_pump(win);
}

void test_ui_mouse_up(Window* win, int x, int y)
{
    HWND hwnd = window_handle(win);
    if (!hwnd) return;
    test_ui_post_pointer(win, hwnd, WM_LBUTTONUP, 0, MAKELONG(x, y));
    test_input_pump(win);
}

/* Press and release without moving: counted as a click. */
void test_ui_mouse_click(Window* win, int x, int y)
{
    HWND hwnd = window_handle(win);
    if (!hwnd) return;
    test_ui_post_pointer(win, hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(x, y));
    test_ui_post_pointer(win, hwnd, WM_LBUTTONUP,   0, MAKELONG(x, y));
    test_input_pump(win);
}

void test_ui_mouse_double_click(Window* win, int x, int y)
{
    HWND hwnd = window_handle(win);
    if (!hwnd) return;
    /* The messages the system really sends for one double-click: the second press
     * of the pair arrives as WM_LBUTTONDBLCLK. */
    test_ui_post_pointer(win, hwnd, WM_LBUTTONDOWN,   MK_LBUTTON, MAKELONG(x, y));
    test_ui_post_pointer(win, hwnd, WM_LBUTTONUP,     0,          MAKELONG(x, y));
    test_ui_post_pointer(win, hwnd, WM_LBUTTONDBLCLK, MK_LBUTTON, MAKELONG(x, y));
    test_ui_post_pointer(win, hwnd, WM_LBUTTONUP,     0,          MAKELONG(x, y));
    test_input_pump(win);
}

void test_ui_mouse_right_click(Window* win, int x, int y)
{
    HWND hwnd = window_handle(win);
    if (!hwnd) return;
    test_ui_post_pointer(win, hwnd, WM_RBUTTONDOWN, MK_RBUTTON, MAKELONG(x, y));
    test_input_pump(win);
}

void test_ui_mouse_middle_down(Window* win, int x, int y)
{
    HWND hwnd = window_handle(win);
    if (!hwnd) return;
    test_ui_post_pointer(win, hwnd, WM_MBUTTONDOWN, MK_MBUTTON, MAKELONG(x, y));
    test_input_pump(win);
}

void test_ui_mouse_middle_up(Window* win, int x, int y)
{
    HWND hwnd = window_handle(win);
    if (!hwnd) return;
    test_ui_post_pointer(win, hwnd, WM_MBUTTONUP, 0, MAKELONG(x, y));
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
     * low word (WM_XBUTTONUP: HIWORD is 1 for back, 2 for forward). */
    WPARAM wp = (WPARAM)(((unsigned)button << 16) | (unsigned)vk);
    test_ui_post_pointer(win, hwnd, WM_XBUTTONDOWN, wp, MAKELONG(x, y));
    test_ui_post_pointer(win, hwnd, WM_XBUTTONUP,   wp, MAKELONG(x, y));
    test_input_pump(win);
}

void test_ui_mouse_back_click(Window* win, int x, int y)    { test_ui_mouse_x_button(win, x, y, XBUTTON1); }
void test_ui_mouse_forward_click(Window* win, int x, int y) { test_ui_mouse_x_button(win, x, y, XBUTTON2); }
#endif // !WITHOUT_TESTS
