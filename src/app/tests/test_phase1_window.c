#include "../application_windows.h"
#include "../definc.h"
//

#include "test_phase1_config.h"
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
 * Window geometry in the config: the position and size a window opens with,
 * and what a re-read of the file does to them.
 * -------------------------------------------------------------------------- */
/* --------------------------------------------------------------- T1.10 */

static void t1_10_window_position(void)
{
    Config* cfg = app_config(test_app());
    /* A window writes the geometry it is built with, so the checks for a
     * config with nothing remembered run before one exists. */
    test_config_here("t1-10.ini");

    expect(!config_window_placement_known(cfg),
           "a fresh config claims a remembered position");
    char* ini = test_config_serialize(cfg);
    expect(strstr(ini, "window-x") == NULL,
           "the default file carries window-x/window-y although no placement is known");
    expect(strstr(ini, "window-maximized") == NULL,
           "the default file carries window-maximized although no placement is known");
    free(ini);

    Window* win = window_create(test_app(), NULL);
    expect(win != NULL, "the window could not be created: %s", util_last_error());
    if (!win) return;

    HWND hwnd = window_handle(win);
    expect(hwnd != NULL, "there is no window to move");
    if (!hwnd) { window_destroy(win); return; }

    RECT outer;
    gle_warnif(!app_GetWindowRect(test_app(), hwnd, &outer));
    int w = outer.right - outer.left;
    int h = outer.bottom - outer.top;

    const int nx = 137, ny = 211;
    gle_warnif(!app_SetWindowPos(test_app(), hwnd, NULL, nx, ny, w, h, 0));
    test_input_pump(win);                        /* WM_MOVE is delivered, not waited on */

    expect(cfg->remember_position, "remember-position is not true by default");
    expect(config_window_placement_known(cfg), "moving the window did not record a position");
    expect(cfg->window_x == nx && cfg->window_y == ny,
           "moving the window to %d,%d stored %d,%d",
           nx, ny, cfg->window_x, cfg->window_y);
    expect(test_config_dirty(cfg), "a moved window did not mark the config dirty");
    expect(config_save(cfg), "the remembered position was not written");

    /* Reload: the stored position is back. */
    test_config_reset(cfg);
    test_config_gpu_off(cfg); /* the video pane is d3d11 by default */
    expect(cfg->window_x == -1 && cfg->window_y == -1,
           "test_config_reset() did not clear the remembered position");
    expect(config_load_file(cfg, config_path(cfg)), "the position file did not reload");
    expect(cfg->window_x == nx && cfg->window_y == ny,
           "the remembered position came back as %d,%d",
           cfg->window_x, cfg->window_y);

    /* A window created from that config opens where it was left. */
    window_destroy(win);
    expect(win = window_create(test_app(), NULL), "the window could not be recreated: %s",
           util_last_error());
    gle_warnif(!app_GetWindowRect(test_app(), window_handle(win), &outer));
    expect(outer.left == nx && outer.top == ny,
           "a recreated window opened at %d,%d instead of the remembered %d,%d",
           outer.left, outer.top, nx, ny);

    /* Turning remembering off drops the stored position at once. */
    test_config_set_bool(cfg, "remember-position", false);
    expect(cfg->window_x == -1 && cfg->window_y == -1,
           "remember-position=false kept the position at %d,%d",
           cfg->window_x, cfg->window_y);
    expect(!config_window_placement_known(cfg),
           "remember-position=false still claims a remembered position");
    ini = test_config_serialize(cfg);
    expect(strstr(ini, "window-x") == NULL,
           "the serialised config still carries a position after forgetting it");
    free(ini);
    config_save(cfg);

    /* Moving the window now leaves the config untouched. */
    gle_warnif(!app_SetWindowPos(test_app(), window_handle(win), NULL, 400, 400, w, h, 0));
    test_input_pump(win);
    expect(!test_config_dirty(cfg), "moving the window changed the config while "
                                "remembering is off");
    expect(cfg->window_x == -1 && cfg->window_y == -1,
           "a moved window stored %d,%d while remembering is off",
           cfg->window_x, cfg->window_y);

    window_destroy(win);
}

/* --------------------------------------------------------------- T1.12 */

/* The window geometry - position and size - is part of the config. */
static void t1_12_window_size(void)
{
    Config* cfg = app_config(test_app());
    Window* win = window_create(test_app(), NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    test_config_here("t1-12.ini");

    HWND hwnd = window_handle(win);
    expect(hwnd != NULL, "there is no window to resize");
    if (!hwnd) { window_destroy(win); return; }

    UINT dpi = window_dpi(win);
    const int lw = 1024, lh = 720;

    window_set_size(win, dpi_scale(lw, dpi), dpi_scale(lh, dpi));
    test_input_pump(win);

    expect(cfg->logical_w == lw && cfg->logical_h == lh,
           "resizing the window to %dx%d logical recorded %dx%d",
           lw, lh, cfg->logical_w, cfg->logical_h);
    expect(test_config_dirty(cfg), "resizing the window did not mark the config dirty");
    expect(config_save(cfg), "the new window size was not written");

    /* Fullscreen is the monitor's geometry, not the window's: entering it must
     * not overwrite the remembered size or position. */
    int saved_w = cfg->logical_w, saved_h = cfg->logical_h;
    int saved_x = cfg->window_x, saved_y = cfg->window_y;

    window_set_fullscreen(win, true);
    test_input_pump(win);
    expect(window_is_fullscreen(win), "the fullscreen test could not enter fullscreen");
    expect(cfg->logical_w == saved_w && cfg->logical_h == saved_h,
           "fullscreen recorded the monitor size as %dx%d",
           cfg->logical_w, cfg->logical_h);
    expect(cfg->window_x == saved_x && cfg->window_y == saved_y,
           "fullscreen stored the window origin as %d,%d",
           cfg->window_x, cfg->window_y);

    window_set_fullscreen(win, false);
    test_input_pump(win);

    /* Reload and rebuild: the window opens at the remembered size. */
    expect(config_load_file(cfg, config_path(cfg)), "the size file did not reload");
    expect(cfg->logical_w == saved_w && cfg->logical_h == saved_h,
           "the remembered size came back as %dx%d",
           cfg->logical_w, cfg->logical_h);

    window_destroy(win);
    expect(win = window_create(test_app(), NULL), "the window could not be recreated: %s",
           util_last_error());
    int cw, ch;
    window_get_client_size(win, &cw, &ch);
    expect(cw == dpi_scale(saved_w, window_dpi(win)) && ch == dpi_scale(saved_h, window_dpi(win)),
          "a recreated window has a %dx%d client area, expected %dx%d",
          cw, ch, dpi_scale(saved_w, window_dpi(win)), dpi_scale(saved_h, window_dpi(win)));

    /* Leaving remembering off stops recording, but keeps the last size. */
    test_config_set_bool(cfg, "remember-position", false);
    config_save(cfg);                                  /* the switch itself is a change */
    window_set_size(win, dpi_scale(500, window_dpi(win)), dpi_scale(400, window_dpi(win)));
    test_input_pump(win);
    expect(cfg->logical_w == saved_w && cfg->logical_h == saved_h,
           "a resize was recorded while remember-position was off (%dx%d)",
           cfg->logical_w, cfg->logical_h);
    expect(!test_config_dirty(cfg), "resizing while remembering is off marked the config dirty");

    window_destroy(win);
}

/* --------------------------------------------------------------- T1.13 */

/* A remembered position may legitimately be negative: the placeholder default
 * (-1) must not be confused with a real coordinate. */
static void t1_13_negative_position(void)
{
    Config* cfg = app_config(test_app());
    test_config_here("t1-13.ini");

    expect(!config_window_placement_known(cfg), "a fresh config should not know a position");

    config_note_window_placement(cfg, -300, -150, false);
    expect(config_window_placement_known(cfg), "note_window_placement did not record the origin");
    expect(cfg->window_x == -300 && cfg->window_y == -150,
           "the origin was stored as %d,%d", cfg->window_x, cfg->window_y);
    expect(test_config_dirty(cfg), "a new position did not mark the config dirty");

    char* text = test_config_serialize(cfg);
    expect(strstr(text, "window-x=-300") != NULL, "the position serialised as '%s'", text);
    free(text);

    config_save(cfg);
    expect(config_load_file(cfg, config_path(cfg)), "the position file did not reload");
    expect(config_window_placement_known(cfg), "the reloaded position is not flagged as known");
    expect(cfg->window_x == -300 && cfg->window_y == -150,
           "the negative position came back as %d,%d",
           cfg->window_x, cfg->window_y);

    /* Re-noting the same origin is not a change. */
    config_note_window_placement(cfg, -300, -150, false);
    expect(!test_config_dirty(cfg), "re-noting the same position marked the config dirty");
}

/* --------------------------------------------------------------- T1.16 */

/* Recreating the window must not accumulate GDI objects. */
static size_t gdi_now(void)
{
    return (size_t)GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
}

static void t1_16_window_recreation_leak(void)
{
    /* The first window built in a process takes objects that stay for the whole
     * run: the icon handles LoadImage hands out with LR_SHARED are cached by the
     * system, and the first window that has to be redrawn gets the paint surface
     * the system builds for it. Those are released with the process, so the count
     * is compared only after a window is gone, and only once they are in place. */
    Window* warm = window_create(test_app(), NULL);
    if (!warm) {
        expect(false, "the test window could not be created: %s", util_last_error());
        return;
    }
    window_destroy(warm);

    size_t baseline = gdi_now();

    for (int round = 0; round < 3; ++round) {
        Window* win = window_create(test_app(), NULL);
        expect(win != NULL, "round %d: the window could not be created: %s",
               round, util_last_error());
        if (!win) return;

        size_t live = gdi_now();
        expect(live > baseline, "round %d: the window owns no GDI objects of its own");

        window_destroy(win);
        size_t after = gdi_now();
        expect(after <= baseline,
               "round %d: a window recreation left %zu GDI objects behind",
               round, after - baseline);
        baseline = after;
    }
}

/* --------------------------------------------------------------- T1.20 */

/* The show state belongs to the remembered placement, and what is remembered is
 * always the restored rectangle: the monitor-sized rectangle a maximized window
 * borrows is never recorded. */
static void t1_20_show_state_recorded(void)
{
    Config* cfg = app_config(test_app());
    test_config_here("t1-20.ini");

    Window* win = window_create(test_app(), NULL);
    expect(win != NULL, "the window could not be created: %s", util_last_error());
    if (!win) return;
    HWND hwnd = window_handle(win);
    if (!hwnd) { window_destroy(win); return; }

    /* A known origin and size in the restored state. */
    RECT outer;
    gle_warnif(!app_GetWindowRect(test_app(), hwnd, &outer));
    const int nx = 240, ny = 180;
    gle_warnif(!app_SetWindowPos(test_app(), hwnd, NULL, nx, ny, outer.right - outer.left, outer.bottom - outer.top,
                             SWP_NOZORDER));
    test_input_pump(win);

    const int normal_x = cfg->window_x, normal_y = cfg->window_y;
    const int normal_w = cfg->logical_w, normal_h = cfg->logical_h;
    expect(normal_x == nx && normal_y == ny, "the moved origin is %d,%d", normal_x, normal_y);
    expect(!cfg->window_maximized, "a restored window is remembered as maximized");

    /* The placement the window itself reports is the restored rectangle; a show
     * state is recorded with it, not with the rectangle the monitor lends. */
    WINDOWPLACEMENT place;
    place.length = sizeof(place);
    place.flags  = 0;
    expect(app_GetWindowPlacement(test_app(), hwnd, &place), "the window reports no placement");
    expect(place.rcNormalPosition.left == normal_x && place.rcNormalPosition.top == normal_y,
           "the restored rectangle starts at %d,%d, not at the recorded %d,%d",
           place.rcNormalPosition.left, place.rcNormalPosition.top, normal_x, normal_y);

    config_note_window_placement(cfg, normal_x, normal_y, true);
    expect(cfg->window_maximized, "the show state was not recorded");
    expect(cfg->window_x == normal_x && cfg->window_y == normal_y,
           "the maximized state moved the origin to %d,%d",
           cfg->window_x, cfg->window_y);
    expect(cfg->logical_w == normal_w && cfg->logical_h == normal_h,
           "the maximized state changed the size to %dx%d",
           cfg->logical_w, cfg->logical_h);

    expect(config_save(cfg), "the show state was not written");

    expect(config_load_file(cfg, config_path(cfg)), "the placement file did not reload");
    expect(cfg->window_maximized, "the maximized state did not survive the reload");
    expect(cfg->window_x == normal_x && cfg->window_y == normal_y,
           "the restored placement came back at %d,%d", cfg->window_x, cfg->window_y);

    window_destroy(win);
}

/* --------------------------------------------------------------- T1.21 */

/* The remembered placement is applied to the recreated window; forgetting the
 * placement forgets the show state with it. */
static void t1_21_maximized_restore(void)
{
    Config* cfg = app_config(test_app());
    test_config_here("t1-21.ini");

    config_note_window_placement(cfg, 320, 200, true);
    expect(config_save(cfg), "the placement was not written");

    expect(config_load_file(cfg, config_path(cfg)), "the remembered placement did not reload");
    expect(cfg->window_maximized, "the remembered show state was dropped on reload");

    Window* win = window_create(test_app(), NULL);
    expect(win != NULL, "the window could not be created: %s", util_last_error());
    if (!win) return;
    HWND hwnd = window_handle(win);
    if (!hwnd) { window_destroy(win); return; }

    WINDOWPLACEMENT place;
    place.length = sizeof(place);
    place.flags  = 0;
    expect(app_GetWindowPlacement(test_app(), hwnd, &place), "the recreated window reports no placement");
    expect(place.rcNormalPosition.left == 320 && place.rcNormalPosition.top == 200,
           "the recreated window's restored origin is %d,%d, expected 320,200",
           place.rcNormalPosition.left, place.rcNormalPosition.top);

    /* Turning remembering off drops the show state along with the origin. */
    test_config_set_bool(cfg, "remember-position", false);
    expect(!cfg->window_maximized, "remember-position=false kept the show state");
    char* ini = test_config_serialize(cfg);
    expect(strstr(ini, "window-maximized") == NULL,
           "the serialised config still carries a show state after forgetting it");
    free(ini);

    window_destroy(win);
}

const Test phase1_window_tests[] = {
    UNIT_TEST("T1.10", "window position is remembered", t1_10_window_position),
    UNIT_TEST("T1.12", "window size is remembered", t1_12_window_size),
    UNIT_TEST("T1.13", "a negative position round-trips", t1_13_negative_position),
    SOLO_UNIT_TEST("T1.16", "recreating the window leaks no GDI objects", t1_16_window_recreation_leak),
    UNIT_TEST("T1.20", "the maximized state is recorded as the restored placement", t1_20_show_state_recorded),
    UNIT_TEST("T1.21", "the remembered placement is applied to a recreated window", t1_21_maximized_restore),
    TEST_TABLE_END,
};
