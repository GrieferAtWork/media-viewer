#include "../definc.h"
//

#include "test_phase1.h"
#include "test_core.h"
#include "fixtures.h"

#include <string.h>
#include <stdlib.h>

#include "../window.h"
#include "../render.h"
#include "../ui_bar.h"
#include "../config.h"
#include "../input.h"
#include "../util.h"

/* --------------------------------------------------------------------------
   Window geometry in the config: the position and size a window opens with,
   and what a re-read of the file does to them.
   -------------------------------------------------------------------------- */
/* Each test works on its own file; the core has already reset the config. */
static void start_config(const char* name)
{
    char* path = fixture_path(name);
    config_set_path(path);
    free(path);
}
/* --------------------------------------------------------------- T1.10 */

static void t1_10_window_position(void)
{
    /* A window writes the geometry it is built with, so the checks for a
       config with nothing remembered run before one exists. */
    start_config("t1-10.ini");
    config_reset();

    expect(!config_window_placement_known(),
           "a fresh config claims a remembered position");
    char* ini = config_serialize();
    expect(strstr(ini, "window-x") == NULL,
           "the default file carries window-x/window-y although no placement is known");
    expect(strstr(ini, "window-maximized") == NULL,
           "the default file carries window-maximized although no placement is known");
    free(ini);

    Window* win = window_create(NULL);
    expect(win != NULL, "the window could not be created: %s", util_last_error());
    if (!win) return;

    HWND hwnd = window_handle(win);
    expect(hwnd != NULL, "there is no window to move");
    if (!hwnd) { window_destroy(win); return; }

    RECT outer;
    GetWindowRect(hwnd, &outer);
    int w = outer.right - outer.left;
    int h = outer.bottom - outer.top;

    const int nx = 137, ny = 211;
    SetWindowPos(hwnd, NULL, nx, ny, w, h, 0);
    test_input_pump(win);                        /* WM_MOVE is delivered, not waited on */

    expect(config()->remember_position, "remember-position is not true by default");
    expect(config_window_placement_known(), "moving the window did not record a position");
    expect(config()->window_x == nx && config()->window_y == ny,
           "moving the window to %d,%d stored %d,%d",
           nx, ny, config()->window_x, config()->window_y);
    expect(test_config_dirty(), "a moved window did not mark the config dirty");
    expect(config_save(), "the remembered position was not written");

    /* Reload: the stored position is back. */
    config_reset();
    expect(config()->window_x == -1 && config()->window_y == -1,
           "config_reset() did not clear the remembered position");
    expect(config_load_file(config_path()), "the position file did not reload");
    expect(config()->window_x == nx && config()->window_y == ny,
           "the remembered position came back as %d,%d",
           config()->window_x, config()->window_y);

    /* A window created from that config opens where it was left. */
    window_destroy(win);
    expect(win = window_create(NULL), "the window could not be recreated: %s",
           util_last_error());
    GetWindowRect(window_handle(win), &outer);
    expect(outer.left == nx && outer.top == ny,
           "a recreated window opened at %d,%d instead of the remembered %d,%d",
           outer.left, outer.top, nx, ny);

    /* Turning remembering off drops the stored position at once. */
    test_config_set_bool("remember-position", false);
    expect(config()->window_x == -1 && config()->window_y == -1,
           "remember-position=false kept the position at %d,%d",
           config()->window_x, config()->window_y);
    expect(!config_window_placement_known(),
           "remember-position=false still claims a remembered position");
    ini = config_serialize();
    expect(strstr(ini, "window-x") == NULL,
           "the serialised config still carries a position after forgetting it");
    free(ini);
    config_save();

    /* Moving the window now leaves the config untouched. */
    SetWindowPos(window_handle(win), NULL, 400, 400, w, h, 0);
    test_input_pump(win);
    expect(!test_config_dirty(), "moving the window changed the config while "
                                "remembering is off");
    expect(config()->window_x == -1 && config()->window_y == -1,
           "a moved window stored %d,%d while remembering is off",
           config()->window_x, config()->window_y);

    /* Leave the config at its defaults for the tests that follow. */
    config_reset();
    window_destroy(win);
}

/* --------------------------------------------------------------- T1.12 */

/* The window geometry - position and size - is part of the config. */
static void t1_12_window_size(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    start_config("t1-12.ini");

    HWND hwnd = window_handle(win);
    expect(hwnd != NULL, "there is no window to resize");
    if (!hwnd) { window_destroy(win); return; }

    UINT dpi = window_dpi(win);
    const int lw = 1024, lh = 720;

    window_set_size(win, dpi_scale(lw, dpi), dpi_scale(lh, dpi));
    test_input_pump(win);

    expect(config()->logical_w == lw && config()->logical_h == lh,
           "resizing the window to %dx%d logical recorded %dx%d",
           lw, lh, config()->logical_w, config()->logical_h);
    expect(test_config_dirty(), "resizing the window did not mark the config dirty");
    expect(config_save(), "the new window size was not written");

    /* Fullscreen is the monitor's geometry, not the window's: entering it must
       not overwrite the remembered size or position. */
    int saved_w = config()->logical_w, saved_h = config()->logical_h;
    int saved_x = config()->window_x, saved_y = config()->window_y;

    window_set_fullscreen(win, true);
    test_input_pump(win);
    expect(window_is_fullscreen(win), "the fullscreen test could not enter fullscreen");
    expect(config()->logical_w == saved_w && config()->logical_h == saved_h,
           "fullscreen recorded the monitor size as %dx%d",
           config()->logical_w, config()->logical_h);
    expect(config()->window_x == saved_x && config()->window_y == saved_y,
           "fullscreen stored the window origin as %d,%d",
           config()->window_x, config()->window_y);

    window_set_fullscreen(win, false);
    test_input_pump(win);

    /* Reload and rebuild: the window opens at the remembered size. */
    config_reset();
    expect(config_load_file(config_path()), "the size file did not reload");
    expect(config()->logical_w == saved_w && config()->logical_h == saved_h,
           "the remembered size came back as %dx%d",
           config()->logical_w, config()->logical_h);

    window_destroy(win);
    expect(win = window_create(NULL), "the window could not be recreated: %s",
           util_last_error());
    int cw, ch;
    window_get_client_size(win, &cw, &ch);
    expect(cw == dpi_scale(saved_w, window_dpi(win)) && ch == dpi_scale(saved_h, window_dpi(win)),
          "a recreated window has a %dx%d client area, expected %dx%d",
          cw, ch, dpi_scale(saved_w, window_dpi(win)), dpi_scale(saved_h, window_dpi(win)));

    /* Leaving remembering off stops recording, but keeps the last size. */
    test_config_set_bool("remember-position", false);
    config_save();                                  /* the switch itself is a change */
    window_set_size(win, dpi_scale(500, window_dpi(win)), dpi_scale(400, window_dpi(win)));
    test_input_pump(win);
    expect(config()->logical_w == saved_w && config()->logical_h == saved_h,
           "a resize was recorded while remember-position was off (%dx%d)",
           config()->logical_w, config()->logical_h);
    expect(!test_config_dirty(), "resizing while remembering is off marked the config dirty");

    config_reset();
    window_destroy(win);
}

/* --------------------------------------------------------------- T1.13 */

/* A remembered position may legitimately be negative: the placeholder default
   (-1) must not be confused with a real coordinate. */
static void t1_13_negative_position(void)
{
    start_config("t1-13.ini");

    expect(!config_window_placement_known(), "a fresh config should not know a position");

    config_note_window_placement(-300, -150, false);
    expect(config_window_placement_known(), "note_window_placement did not record the origin");
    expect(config()->window_x == -300 && config()->window_y == -150,
           "the origin was stored as %d,%d", config()->window_x, config()->window_y);
    expect(test_config_dirty(), "a new position did not mark the config dirty");

    char* text = config_serialize();
    expect(strstr(text, "window-x=-300") != NULL, "the position serialised as '%s'", text);
    free(text);

    config_save();
    config_reset();
    expect(config_load_file(config_path()), "the position file did not reload");
    expect(config_window_placement_known(), "the reloaded position is not flagged as known");
    expect(config()->window_x == -300 && config()->window_y == -150,
           "the negative position came back as %d,%d",
           config()->window_x, config()->window_y);

    /* Re-noting the same origin is not a change. */
    config_note_window_placement(-300, -150, false);
    expect(!test_config_dirty(), "re-noting the same position marked the config dirty");
}

/* --------------------------------------------------------------- T1.16 */

/* Recreating the window must not accumulate GDI objects. */
static void t1_16_window_recreation_leak(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    size_t before = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);

    window_destroy(win);
    config_reset();
    win = window_create(NULL);
    window_destroy(win);
    config_reset();
    win = window_create(NULL);

    size_t after = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    expect(after <= before, "two window recreations leaked %zu GDI objects",
           after - before);

    /* The last creation is the window this test hands back. */
    expect(window_handle(win) != NULL, "the recreated window is not there");
    window_destroy(win);
}

/* --------------------------------------------------------------- T1.20 */

/* The show state is part of the remembered placement: maximizing records it, and
   what is recorded is always the restored rectangle - never the one a maximized
   or minimized window borrows from the monitor. */
static void t1_20_show_state_recorded(void)
{
    start_config("t1-20.ini");
    config_reset();

    Window* win = window_create(NULL);
    expect(win != NULL, "the window could not be created: %s", util_last_error());
    if (!win) return;
    HWND hwnd = window_handle(win);
    if (!hwnd) { window_destroy(win); return; }

    /* A known origin and size in the restored state. */
    RECT outer;
    GetWindowRect(hwnd, &outer);
    const int nx = 240, ny = 180;
    SetWindowPos(hwnd, NULL, nx, ny, outer.right - outer.left, outer.bottom - outer.top,
                 SWP_NOZORDER);
    test_input_pump(win);

    const int normal_x = config()->window_x, normal_y = config()->window_y;
    const int normal_w = config()->logical_w, normal_h = config()->logical_h;
    expect(normal_x == nx && normal_y == ny, "the moved origin is %d,%d", normal_x, normal_y);
    expect(!config()->window_maximized, "a restored window is remembered as maximized");

    ShowWindow(hwnd, SW_SHOWMAXIMIZED);
    test_input_pump(win);
    GetWindowRect(hwnd, &outer);

    expect(config()->window_maximized, "maximizing did not record the show state");
    expect(config()->window_x == normal_x && config()->window_y == normal_y,
           "maximizing recorded the origin %d,%d instead of the restored %d,%d",
           config()->window_x, config()->window_y, normal_x, normal_y);
    expect(config()->logical_w == normal_w && config()->logical_h == normal_h,
           "maximizing recorded the size %dx%d instead of the restored %dx%d",
           config()->logical_w, config()->logical_h, normal_w, normal_h);
    expect(outer.left != config()->window_x || outer.top != config()->window_y,
           "the maximized rectangle at %d,%d was stored as the window origin",
           outer.left, outer.top);

    /* Minimizing is remembered as the restored state. */
    ShowWindow(hwnd, SW_SHOWMINIMIZED);
    test_input_pump(win);
    expect(!config()->window_maximized, "a minimized window is remembered as maximized");
    expect(config()->window_x == normal_x && config()->window_y == normal_y,
           "minimizing moved the recorded origin to %d,%d",
           config()->window_x, config()->window_y);

    /* Back to maximized, then through the file and back. */
    ShowWindow(hwnd, SW_SHOWMAXIMIZED);
    test_input_pump(win);
    expect(config_save(), "the show state was not written");
    expect(config()->window_maximized, "the stored show state is false");

    config_reset();
    expect(config_load_file(config_path()), "the placement file did not reload");
    expect(config()->window_maximized, "the maximized state did not survive the reload");
    expect(config()->window_x == normal_x && config()->window_y == normal_y,
           "the restored placement came back at %d,%d", config()->window_x, config()->window_y);

    config_reset();
    window_destroy(win);
}

/* --------------------------------------------------------------- T1.21 */

/* A window left maximized opens maximized; forgetting the placement forgets the
   show state with it. */
static void t1_21_maximized_restore(void)
{
    start_config("t1-21.ini");
    config_reset();

    config_note_window_placement(320, 200, true);
    expect(config_save(), "the placement was not written");

    Window* win = window_create(NULL);
    expect(win != NULL, "the window could not be created: %s", util_last_error());
    if (!win) return;
    HWND hwnd = window_handle(win);
    if (!hwnd) { window_destroy(win); return; }

    WINDOWPLACEMENT place;
    place.length = sizeof(place);
    place.flags  = 0;
    expect(GetWindowPlacement(hwnd, &place) && place.showCmd == SW_SHOWMAXIMIZED,
           "a remembered maximized window opened with show state %d", (int)place.showCmd);
    expect(IsZoomed(hwnd) != FALSE, "the recreated window is not maximized");
    expect(place.rcNormalPosition.left == 320 && place.rcNormalPosition.top == 200,
           "the recreated window's restored origin is %d,%d, expected 320,200",
           place.rcNormalPosition.left, place.rcNormalPosition.top);

    /* The maximized WM_SIZE re-notes the placement: the stored origin survives
       the monitor-sized rectangle and the show state stays maximized. */
    test_input_pump(win);
    expect(config()->window_maximized, "the maximized window lost its show state");
    expect(config()->window_x == 320 && config()->window_y == 200,
           "the maximized window re-recorded the origin as %d,%d",
           config()->window_x, config()->window_y);

    /* Turning remembering off drops the show state along with the origin. */
    test_config_set_bool("remember-position", false);
    expect(!config()->window_maximized, "remember-position=false kept the show state");
    char* ini = config_serialize();
    expect(strstr(ini, "window-maximized") == NULL,
           "the serialised config still carries a show state after forgetting it");
    free(ini);

    config_reset();
    window_destroy(win);
}

const Test phase1_window_tests[] = {
    UNIT_TEST("T1.10", "window position is remembered", t1_10_window_position),
    UNIT_TEST("T1.12", "window size is remembered", t1_12_window_size),
    UNIT_TEST("T1.13", "a negative position round-trips", t1_13_negative_position),
    UNIT_TEST("T1.16", "recreating the window leaks no GDI objects", t1_16_window_recreation_leak),
    UNIT_TEST("T1.20", "the maximized state is recorded as the restored placement", t1_20_show_state_recorded),
    UNIT_TEST("T1.21", "a remembered maximized window opens maximized", t1_21_maximized_restore),
    TEST_TABLE_END,
};
