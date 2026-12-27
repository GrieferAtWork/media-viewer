#include "../application_windows.h"
#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "test_phase42_helpers.h"
#include "test_phase42_input.h"

#include <windows.h>

#include "../input.h"
#include "../media.h"
#include "../render.h"
#include "../touchpad_motion.h"
#include "../transform.h"
#include "../window.h"

/* --------------------------------------------------------------------------
 * Phase 42, the input half: every pointer gesture that starts on the media
 * pane has to reach the window that owns it. doc/gpu.md, doc/touchpad.md.
 * -------------------------------------------------------------------------- */

/* The pane's own client coordinates, for posting messages to it. */
static void pane_centre(Window* win, int* x, int* y)
{
    HWND pane = gpu_window(pane_of(win));
    RECT r;
    memset(&r, 0, sizeof r);
    gle_warnif(!app_GetClientRect(test_app(), pane, &r));
    *x = r.right / 2;
    *y = r.bottom / 2;
}

/* ------------------------------------- T42.27 the back and forward buttons */

static void t42_27_x_buttons_on_the_pane_navigate(Window* win)
{
    gpu_on(win);
    require_fixture_seed8_png();
    require_fixture_seed16_png();

    Frame* f = test_scene(win, "seed8.png", 400, 300);
    test_frame_free(f);

    char* first  = fixture_path("seed8.png");
    char* second = fixture_path("seed16.png");
    const char* order[2] = { first, second };
    vo_seed(window_view_order(win), order, 2, first);

    HWND pane = gpu_window(pane_of(win));
    expect(pane != NULL, "the media pane has no window to receive clicks");
    if (!pane) return;

    int cx = 0, cy = 0;
    pane_centre(win, &cx, &cy);

    int forward_before = test_input_command_exec_count(win, CMD_NEXT);
    gle_warnif(!app_PostMessageW(test_app(), pane, WM_XBUTTONDOWN, (WPARAM)(XBUTTON2 << 16), MAKELONG(cx, cy)));
    gle_warnif(!app_PostMessageW(test_app(), pane, WM_XBUTTONUP,   (WPARAM)(XBUTTON2 << 16), MAKELONG(cx, cy)));
    test_input_pump(win);
    expect(test_vo_wait_resolved(window_view_order(win), 1, 2000),
           "the navigation the pane started never resolved its entry");

    expect(test_input_command_exec_count(win, CMD_NEXT) == forward_before + 1,
           "the forward button on the pane ran %d next commands",
           test_input_command_exec_count(win, CMD_NEXT) - forward_before);
    expect(strcmp(vo_current_path(window_view_order(win)), first) != 0,
           "the forward button on the pane left the cursor at %s",
           vo_current_path(window_view_order(win)));

    int back_before = test_input_command_exec_count(win, CMD_PREV);
    gle_warnif(!app_PostMessageW(test_app(), pane, WM_XBUTTONDOWN, (WPARAM)(XBUTTON1 << 16), MAKELONG(cx, cy)));
    gle_warnif(!app_PostMessageW(test_app(), pane, WM_XBUTTONUP,   (WPARAM)(XBUTTON1 << 16), MAKELONG(cx, cy)));
    test_input_pump(win);
    expect(test_vo_wait_resolved(window_view_order(win), 0, 2000),
           "the navigation back from the pane never resolved its entry");
    expect(vo_index(window_view_order(win)) == 0,
           "the back button on the pane left the cursor at entry %d",
           vo_index(window_view_order(win)));
    expect(test_input_command_exec_count(win, CMD_PREV) == back_before + 1,
           "the back button on the pane ran %d previous commands",
           test_input_command_exec_count(win, CMD_PREV) - back_before);

    free(first);
    free(second);
}

/* ------------------------------------- T42.28 the middle button gesture */

/* Holding the middle button on the media arms the zoom gesture; the release
 * ends it. Without the release message the gesture stays armed for good. */
static void t42_28_middle_button_on_the_pane_zooms(Window* win)
{
    gpu_on(win);
    require_fixture_media1200x600_ppm();

    Frame* f = test_scene(win, "media1200x600.ppm", 400, 300);
    test_frame_free(f);

    HWND pane = gpu_window(pane_of(win));
    expect(pane != NULL, "the media pane has no window to receive clicks");
    if (!pane) return;

    int cx = 0, cy = 0;
    pane_centre(win, &cx, &cy);

    gle_warnif(!app_PostMessageW(test_app(), pane, WM_MBUTTONDOWN, MK_MBUTTON, MAKELONG(cx, cy)));
    test_input_pump(win);
    expect(test_input_middle_zoom(win), "the middle button on the pane did not arm the zoom gesture");

    gle_warnif(!app_PostMessageW(test_app(), pane, WM_MOUSEMOVE, MK_MBUTTON, MAKELONG(cx, cy + 20)));
    test_input_pump(win);

    gle_warnif(!app_PostMessageW(test_app(), pane, WM_MBUTTONUP, 0, MAKELONG(cx, cy + 20)));
    test_input_pump(win);
    expect(!test_input_middle_zoom(win), "the middle button release on the pane left the gesture armed");

    MediaRect view = test_display_rect(win);
    expect(view.dh < 300 || view.dh > 300 || view.dw != 400,
           "the middle-button move on the pane changed nothing (view %dx%d)", view.dw, view.dh);
}

/* ------------------------------------- T42.29 a double click on the pane */

/* The pane's own window class is what makes the system report a double click:
 * a class without CS_DBLCLKS is handed two plain presses and never a
 * WM_LBUTTONDBLCLK. */
static void expect_pane_class_sends_double_clicks(HWND pane)
{
    wchar_t name[64];
    expect(app_GetClassNameW(test_app(), pane, name, (int)(sizeof name / sizeof name[0])) != 0,
           "the media pane window has no class name");

    WNDCLASSEXW cls;
    memset(&cls, 0, sizeof cls);
    cls.cbSize = sizeof cls;
    expect(GetClassInfoExW(GetModuleHandleW(NULL), name, &cls) != 0,
           "the media pane's window class is not registered");

    expect((cls.style & CS_DBLCLKS) != 0,
           "the media pane's window class has style %lx: the system sends it two presses "
           "instead of a double click", (unsigned long)cls.style);
}

static void t42_29_double_click_on_the_pane_toggles_fullscreen(Window* win)
{
    gpu_on(win);
    require_fixture_seed8_png();

    Frame* f = test_scene(win, "seed8.png", 400, 300);
    test_frame_free(f);

    HWND pane = gpu_window(pane_of(win));
    expect(pane != NULL, "the media pane has no window to receive clicks");
    if (!pane) return;

    expect_pane_class_sends_double_clicks(pane);

    int cx = 0, cy = 0;
    pane_centre(win, &cx, &cy);

    bool off = window_is_fullscreen(win);
    int fullscreen_runs = test_input_command_exec_count(win, CMD_TOGGLE_FULLSCREEN);

    /* The messages one real double click produces on a CS_DBLCLKS class. */
    gle_warnif(!app_PostMessageW(test_app(), pane, WM_LBUTTONDOWN,   MK_LBUTTON, MAKELONG(cx, cy)));
    gle_warnif(!app_PostMessageW(test_app(), pane, WM_LBUTTONUP,     0,          MAKELONG(cx, cy)));
    gle_warnif(!app_PostMessageW(test_app(), pane, WM_LBUTTONDBLCLK, MK_LBUTTON, MAKELONG(cx, cy)));
    gle_warnif(!app_PostMessageW(test_app(), pane, WM_LBUTTONUP,     0,          MAKELONG(cx, cy)));
    test_input_pump(win);

    expect(window_is_fullscreen(win) != off, "a double click on the pane left fullscreen at %d",
           window_is_fullscreen(win) ? 1 : 0);
    expect(test_input_command_exec_count(win, CMD_TOGGLE_FULLSCREEN) == fullscreen_runs + 1,
           "the double click on the pane ran %d fullscreen commands",
           test_input_command_exec_count(win, CMD_TOGGLE_FULLSCREEN) - fullscreen_runs);

    gle_warnif(!app_PostMessageW(test_app(), pane, WM_LBUTTONDOWN,   MK_LBUTTON, MAKELONG(cx, cy)));
    gle_warnif(!app_PostMessageW(test_app(), pane, WM_LBUTTONUP,     0,          MAKELONG(cx, cy)));
    gle_warnif(!app_PostMessageW(test_app(), pane, WM_LBUTTONDBLCLK, MK_LBUTTON, MAKELONG(cx, cy)));
    gle_warnif(!app_PostMessageW(test_app(), pane, WM_LBUTTONUP,     0,          MAKELONG(cx, cy)));
    test_input_pump(win);
    expect(window_is_fullscreen(win) == off, "the second double click did not return to the window");
}

/* ------------------------------------- T42.30 the pointer over the pane */

/* The pad reports are armed by a pointer move on the window: a pointer sitting
 * on the pane is a pointer on the window. */
static void t42_30_pointer_on_the_pane_arms_the_touchpad(Window* win)
{
    gpu_on(win);
    require_fixture_seed8_png();

    Frame* f = test_scene(win, "seed8.png", 400, 300);
    test_frame_free(f);

    HWND pane = gpu_window(pane_of(win));
    expect(pane != NULL, "the media pane has no window to receive moves");
    if (!pane) return;

    TouchpadMotion* pad = window_touchpad(win);
    test_touchpad_motion_reset(pad);

    int cx = 0, cy = 0;
    pane_centre(win, &cx, &cy);

    gle_warnif(!app_PostMessageW(test_app(), pane, WM_MOUSEMOVE, 0, MAKELONG(cx, cy)));
    test_input_pump(win);
    expect(test_touchpad_hook_is_open(pad), "a pointer move on the pane did not arm the pad hook");

    expect(test_input_cursor_x(win) != 0 || test_input_cursor_y(win) != 0,
           "the pane's pointer position never reached the window's input state");

    /* The pane reports leaving as the window's own leave: the hook closes. */
    gle_warnif(!app_PostMessageW(test_app(), pane, WM_MOUSELEAVE, 0, 0));
    test_input_pump(win);
    expect(!test_touchpad_hook_is_open(pad), "the pane's leave message did not close the pad hook");
}

/* ------------------------------------- T42.31 raw input through the pane */

/* A raw-input report handed to the pane is passed to the window's pad session
 * intact: the handle is forwarded, not swallowed by the pane's own proc. */
static void t42_31_raw_input_reaches_the_window(Window* win)
{
    gpu_on(win);
    require_fixture_seed8_png();

    Frame* f = test_scene(win, "seed8.png", 400, 300);
    test_frame_free(f);

    HWND pane = gpu_window(pane_of(win));
    expect(pane != NULL, "the media pane has no window to receive raw input");
    if (!pane) return;

    TouchpadMotion* pad = window_touchpad(win);
    long long seen_before = test_touchpad_input_count(pad);

    gle_warnif(!app_PostMessageW(test_app(), pane, WM_INPUT, 0, 0));
    test_input_pump(win);

    expect(test_touchpad_input_count(pad) == seen_before + 1,
           "the window handled %d raw-input reports sent to the pane",
           test_touchpad_input_count(pad) - seen_before);
}

/* ------------------------------------- T42.32 a drag on the pane pans */

static void t42_32_a_drag_on_the_pane_pan_the_media(Window* win)
{
    gpu_on(win);
    require_fixture_media1200x600_ppm();

    Frame* f = test_scene(win, "media1200x600.ppm", 400, 300);
    test_frame_free(f);

    HWND pane = gpu_window(pane_of(win));
    expect(pane != NULL, "the media pane has no window to receive a drag");
    if (!pane) return;

    int cx = 0, cy = 0;
    pane_centre(win, &cx, &cy);

    Transform* view = media_view(render_media(window_render(win)));
    long long pan_x = view->_pan_x;

    gle_warnif(!app_PostMessageW(test_app(), pane, WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(cx, cy)));
    gle_warnif(!app_PostMessageW(test_app(), pane, WM_MOUSEMOVE, MK_LBUTTON, MAKELONG(cx - 30, cy)));
    gle_warnif(!app_PostMessageW(test_app(), pane, WM_LBUTTONUP, 0, MAKELONG(cx - 30, cy)));
    test_input_pump(win);

    expect(test_input_drag_count(win) == 1, "the pane drag counted %d drags",
           test_input_drag_count(win));
    expect(view->_pan_x != pan_x, "the drag on the pane left the pan at %lld", pan_x);

    pane_redraw(win);
    expect_device_like_cpu(win, 1, "the media after a drag begun on the pane");
}

const Test phase42_input_tests[] = {
    REAL_INTEGRATION_TEST("T42.27", "the mouse back and forward buttons on the pane navigate",      t42_27_x_buttons_on_the_pane_navigate),
    REAL_INTEGRATION_TEST("T42.28", "the middle button on the pane arms and ends the zoom gesture", t42_28_middle_button_on_the_pane_zooms),
    REAL_INTEGRATION_TEST("T42.29", "a double click on the pane toggles fullscreen",                t42_29_double_click_on_the_pane_toggles_fullscreen),
    REAL_INTEGRATION_TEST("T42.30", "a pointer on the pane arms the touchpad hook",                 t42_30_pointer_on_the_pane_arms_the_touchpad),
    REAL_INTEGRATION_TEST("T42.31", "raw input posted to the pane reaches the window",              t42_31_raw_input_reaches_the_window),
    REAL_INTEGRATION_TEST("T42.32", "a drag begun on the pane pans the media",                      t42_32_a_drag_on_the_pane_pan_the_media),
    TEST_TABLE_END,
};
