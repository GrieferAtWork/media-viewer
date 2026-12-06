#include "../definc.h"

#include "test_phase2.h"
#include "test_core.h"
#include "test_phase2_bar.h"

#include <stdio.h>
#include <string.h>

#include "../window.h"
#include "../render.h"
#include "../ui_bar.h"
#include "../config.h"
#include "../input.h"
#include "../util.h"

/* --------------------------------------------------------------------------
   Phase 2, control-bar half: how the bar and its controls behave (fullscreen
   toggle, visibility rules, hidden controls) and how the status text is clipped
   to the media area.
   -------------------------------------------------------------------------- */

/* --------------------------------------------------------------- T2.12 */

/* Fullscreen is a toggle: F11 and the bar button both enter and leave it, ESC
   always leaves. The geometry restored on exit is the one in place before
   entry, not the config's logical size. */
static void t2_12_fullscreen_toggles_body(Window* win)
{
    window_set_size(win, 640, 480);
    ui_invalidate(window_render(win));
    test_input_pump(win);

    int toggles = test_input_command_exec_count(CMD_TOGGLE_FULLSCREEN);
    int passes_before = test_render_composite_count(window_render(win));

    test_ui_send_key(win, VK_F11);
    expect(window_is_fullscreen(win), "F11 did not enter fullscreen");
    expect(test_render_composite_count(window_render(win)) == passes_before + 1,
           "entering fullscreen composited %d scenes, expected one",
           test_render_composite_count(window_render(win)) - passes_before);
    passes_before = test_render_composite_count(window_render(win));
    test_ui_send_key(win, VK_F11);
    expect(!window_is_fullscreen(win), "F11 a second time did not leave fullscreen");
    expect(test_render_composite_count(window_render(win)) == passes_before + 1,
           "leaving fullscreen composited %d scenes, expected one",
           test_render_composite_count(window_render(win)) - passes_before);
    expect(test_input_command_exec_count(CMD_TOGGLE_FULLSCREEN) == toggles + 2,
           "two F11 presses dispatched %d toggles",
           test_input_command_exec_count(CMD_TOGGLE_FULLSCREEN) - toggles);

    int cw = 0, ch = 0;
    window_get_client_size(win, &cw, &ch);
    expect(cw == 640 && ch == 480,
           "leaving fullscreen restored a %dx%d client area, not the 640x480 it had before",
           cw, ch);

    /* The button keeps working inside fullscreen when the bar may stay. */
    config_set("fullscreen-hides-bar", "false");
    ui_invalidate(window_render(win));
    test_input_pump(win);
    expect(test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_FULLSCREEN)), "the fullscreen button could not be clicked");
    expect(window_is_fullscreen(win), "the button did not enter fullscreen");
    expect(ui_bar_is_visible(window_bar(win)), "fullscreen-hides-bar=false still hid the bar");
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_FULLSCREEN), "the button disappeared inside fullscreen");
    expect(test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_FULLSCREEN)), "the button could not be clicked in fullscreen");
    expect(!window_is_fullscreen(win), "the button did not leave fullscreen");

    test_ui_send_key(win, VK_ESCAPE);
    expect(!window_is_fullscreen(win), "ESC did not leave fullscreen");

    test_close_scene(win, NULL);
}

static void t2_12_fullscreen_toggles(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t2_12_fullscreen_toggles_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T2.13 */

/* A control the user cannot see cannot be clicked: hidden by the visibility
   rule, or hidden when the band is too short for it. The composite blits the
   whole client area; WS_CLIPCHILDREN keeps the controls out of it. */
static void t2_13_hidden_controls_are_not_clickable_body(Window* win)
{
    window_set_size(win, 600, 400);
    ui_invalidate(window_render(win));
    test_input_pump(win);

    expect((GetWindowLongPtrW(window_handle(win), GWL_STYLE) & WS_CLIPCHILDREN) != 0,
           "the window does not clip its child controls");

    int before = test_input_command_exec_count(CMD_TOGGLE_FULLSCREEN);

    config_set("control-bar-visibility", "never");
    ui_invalidate(window_render(win));
    test_input_pump(win);
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_FULLSCREEN), "'never' leaves the control shown");
    expect(!test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_FULLSCREEN)), "clicking a hidden control reported success");
    expect(test_input_command_exec_count(CMD_TOGGLE_FULLSCREEN) == before,
           "clicking a hidden control still ran its command");
    expect(!window_is_fullscreen(win), "a hidden control entered fullscreen");

    /* The same when the band cannot hold the button. */
    config_reset();
    window_set_size(win, 600, 20);
    ui_invalidate(window_render(win));
    test_input_pump(win);
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_FULLSCREEN),
           "a %d-row band still shows a control", ui_bar_band_height(window_bar(win), 20));
    expect(!test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_FULLSCREEN)),
           "the control that does not fit is still clickable");

    window_set_size(win, 600, 400);
    ui_invalidate(window_render(win));
    test_input_pump(win);
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_FULLSCREEN),
           "the control did not reappear when the band grew back");
    expect(test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_FULLSCREEN)), "a visible control could not be clicked");
    expect(window_is_fullscreen(win), "clicking the visible control did not enter fullscreen");
    window_set_fullscreen(win, false);
    test_input_pump(win);

    test_close_scene(win, NULL);
}

static void t2_13_hidden_controls_are_not_clickable(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t2_13_hidden_controls_are_not_clickable_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T2.14 */

/* The media area is a hard boundary. When the window is only a little taller
   than the band, one line of status text is taller than the media area: it is
   clipped at the band instead of painting over it. */
static void t2_14_status_text_clipped_at_the_band_body(Window* win)
{
    test_config_set_colour("display-background", 0x10, 0x20, 0x30);
    test_config_set_colour("bar-background", 0xF0, 0xAB, 0x11);
    test_config_set_colour("text-color", 0xFF, 0xFF, 0xFF);
    config_set_int("font-size", 28);

    UINT dpi = window_dpi(win);
    int band_px  = dpi_scale(config()->bar_height, dpi);
    int media_px = dpi_scale(20, dpi);      /* less than one line of text */
    if (band_px < 1 || media_px < 1) { test_close_scene(win, NULL); return; }

    window_set_size(win, 400, band_px + media_px);
    render_set_status_text(window_render(win), "no media loaded");
    ui_invalidate(window_render(win));
    test_input_pump(win);

    Frame* f = test_frame_capture(win, window_render(win));
    if (!f) { test_close_scene(win, NULL); return; }

    int band_top = ui_bar_band_top(window_bar(win), f->h);
    expect(band_top == media_px,
           "the band starts at row %d in a %d-row window, expected %d",
           band_top, f->h, media_px);

    /* Without the media-area clip the text would run down into these rows. */
    expect_region_is(f, 0, band_top, f->w - 1, f->h - 1,
                     config()->bar_bg[0], config()->bar_bg[1], config()->bar_bg[2], 255,
                     "the status text was painted over the control-bar band");

    int left = 0, right = 0;
    int ink = test_ink_extent(f, 0, band_top, &left, &right);
    expect(ink > 0, "the status text vanished from the %d-row media area", band_top);

    test_frame_free(f);
    test_close_scene(win, NULL);
}

static void t2_14_status_text_clipped_at_the_band(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t2_14_status_text_clipped_at_the_band_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T2.15 */

/* A window no taller than the band has no media area: the band fills the whole
   client area, no status text is drawn, and the scene is still composited and
   published instead of being left blank. */
static void t2_15_band_covers_the_whole_window_body(Window* win)
{
    test_config_set_colour("display-background", 0x10, 0x20, 0x30);
    test_config_set_colour("bar-background", 0xF0, 0xAB, 0x11);

    UINT dpi = window_dpi(win);
    int band_px = dpi_scale(config()->bar_height, dpi);
    if (band_px < 1) { test_close_scene(win, NULL); return; }

    window_set_size(win, 400, band_px);
    render_set_status_text(window_render(win), "no media loaded");
    ui_invalidate(window_render(win));
    test_input_pump(win);

    int passes_before  = test_render_composite_count(window_render(win));
    int commits_before = test_render_commit_count(window_render(win));
    ui_invalidate(window_render(win));
    test_input_pump(win);

    Frame* f = test_frame_capture(win, window_render(win));
    if (!f) { test_close_scene(win, NULL); return; }

    expect(ui_bar_band_top(window_bar(win), f->h) == 0,
           "the band does not cover the %d-row client area", f->h);
    expect_region_is(f, 0, 0, f->w - 1, f->h - 1,
                     config()->bar_bg[0], config()->bar_bg[1], config()->bar_bg[2], 255,
                     "the client area is not fully painted when the band fills it");
    expect(test_render_composite_count(window_render(win)) == passes_before + 1,
           "the scene was composited %d times, expected once",
           test_render_composite_count(window_render(win)) - passes_before);
    expect(test_render_commit_count(window_render(win)) == commits_before + 1,
           "the scene was published %d times, expected once",
           test_render_commit_count(window_render(win)) - commits_before);

    test_frame_free(f);
    test_close_scene(win, NULL);
}

static void t2_15_band_covers_the_whole_window(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t2_15_band_covers_the_whole_window_body(win);
    window_destroy(win);
}


/* ------------------------------------------------------------ registration */

const Test phase2_bar_tests[] = {
    { "T2.12", "fullscreen is a toggle (F11, button, ESC)", t2_12_fullscreen_toggles },
    { "T2.13", "hidden controls are not clickable", t2_13_hidden_controls_are_not_clickable },
    { "T2.14", "status text is clipped at the control-bar band", t2_14_status_text_clipped_at_the_band },
    { "T2.15", "the band clamps when it fills the window", t2_15_band_covers_the_whole_window },
    { NULL, NULL, NULL },   /* end of table */
};
