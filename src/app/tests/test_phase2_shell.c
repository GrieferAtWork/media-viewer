#include "../application_windows.h"
#include "../definc.h"
//

#include "test_phase2_shell.h"
#include "test_core.h"
#include "fixtures.h"

#include <stdio.h>
#include <string.h>

#include "../window.h"
#include "../render.h"
#include "../ui_bar.h"
#include "../config.h"
#include "../input.h"
#include "../media.h"
#include "../vieworder.h"
#include "../util.h"

/* Scene setup and the ink probes (test_open_scene, test_frame_free,
 * test_control_shown, test_ink_extent) live in test_core.c and are shared with
 * test_phase2_bar.c. */

/* --------------------------------------------------------------- T2.1 */

/* window_set_size() makes the client area exactly the requested size - the
 * non-client border is measured, never assumed - and the composite buffer and
 * the capture follow it. */
static void t2_1_client_size(Window* win)
{

    window_set_size(win, 640, 480);
    test_input_pump(win);

    int cw = 0, ch = 0;
    window_get_client_size(win, &cw, &ch);
    expect(cw == 640 && ch == 480,
           "window_set_size(win, 640,480) produced a %dx%d client area", cw, ch);

    int bw = 0, bh = 0;
    test_render_buffer_size(window_render(win), &bw, &bh);
    expect(bw == cw && bh == ch,
           "the composite buffer is %dx%d while the client area is %dx%d",
           bw, bh, cw, ch);

    Frame* f = test_open_scene(win, 640, 480);
    expect(f != NULL, "test_frame_capture failed: %s", util_last_error());
    if (f) {
        expect(f->w == 640 && f->h == 480,
               "the captured frame is %dx%d, not 640x480", f->w, f->h);
        test_frame_free(f);
    }

    /* Odd dimensions are not rounded: the client area is exact. */
    window_set_size(win, 331, 227);
    test_input_pump(win);
    window_get_client_size(win, &cw, &ch);
    expect(cw == 331 && ch == 227, "a 331x227 request gave %dx%d", cw, ch);

    /* Degenerate requests are clamped: the smallest client area Windows
     * accepts is painted. */
    window_set_size(win, 0, -8);
    test_input_pump(win);
    window_get_client_size(win, &cw, &ch);
    expect(cw >= 1 && ch >= 1, "a 0x-8 request gave %dx%d", cw, ch);

}

/* --------------------------------------------------------------- T2.2 */

/* With no media loaded every pixel that is not the control-bar band is the
 * configured display background, pixel for pixel. */
static void t2_2_background_colour(Window* win)
{
    test_bar_on(win);
    Config* cfg = window_config(win);

    const color_bgr display = color_bgr_of(0x56, 0x34, 0x12);
    const color_bgr bar     = color_bgr_of(0x11, 0xAB, 0xF0);

    expect(test_config_set_colour(cfg, "display-background", display),
           "the display background could not be set");
    expect(test_config_set_colour(cfg, "bar-background", bar),
           "the control bar colour could not be set");

    Frame* f = test_open_scene(win, 512, 384);
    if (!f) return;

    int band_top = test_band_top(win);
    expect(band_top > 0, "the control bar covers no rows of a 384-row client area");

    int mid = f->w / 2;

    /* The whole display area is the configured background, pixel for pixel. */
    expect_region_is(f, 0, 0, f->w - 1, band_top - 1, color_bgr_aspixel(display, 255),
                     "the display area is not uniformly the configured display background");
    expect_region_is(f, 0, band_top, f->w - 1, f->h - 1, color_bgr_aspixel(bar, 255),
                     "the control-bar band is not the configured bar colour");

    /* The band boundary is exactly one pixel sharp: the row above the band is
     * background, the row at the band is the bar colour. */
    expect_region_is(f, mid, band_top - 1, mid, band_top - 1, color_bgr_aspixel(display, 255),
                     "the row just above the band is not display background");
    expect_region_is(f, mid, band_top, mid, band_top, color_bgr_aspixel(bar, 255),
                     "the first row of the band is not the bar colour");

    test_frame_free(f);
}

/* --------------------------------------------------------------- T2.3 */

/* A redraw of an unchanged scene is bit-identical, and a composed scene only
 * reaches the window when render_commit() blits it. */
static void t2_3_no_flicker(Window* win)
{
    test_bar_on(win);
    Config* cfg = window_config(win);

    Frame* before = test_open_scene(win, 600, 400);
    if (!before) return;

    int passes_before = test_render_composite_count(window_render(win));
    int commits_before = test_render_commit_count(window_render(win));

    ui_invalidate(window_render(win));
    ui_invalidate(window_render(win));
    test_input_pump(win);

    Frame* after = test_frame_capture(win, window_render(win));
    expect(after != NULL, "the second capture failed: %s", util_last_error());
    if (after) {
        expect(after->w == before->w && after->h == before->h,
              "a redraw changed the frame size to %dx%d", after->w, after->h);
        expect_region_like(before, 0, 0, before->w - 1, before->h - 1,
                           after, 0, 0, 0, "a redraw of the same view changed the picture");
        test_frame_free(after);
    }

    expect(test_render_composite_count(window_render(win)) - passes_before == 2,
           "two ui_invalidate() calls produced %d render passes",
           test_render_composite_count(window_render(win)) - passes_before);
    expect(test_render_commit_count(window_render(win)) - commits_before == 2,
           "two ui_invalidate() calls produced %d commits",
           test_render_commit_count(window_render(win)) - commits_before);

    /* The composed scene reaches the window only when it is committed. */
    test_config_set_colour(cfg, "display-background", color_bgr_of(0x00, 0x00, 0xFF));
    render_stage(window_render(win));
    expect(test_render_pending(window_render(win)), "render_stage() did not leave a scene to publish");

    render_commit(window_render(win));
    expect(!test_render_pending(window_render(win)), "render_commit() left the composed scene pending");

    Frame* published = test_frame_capture(win, window_render(win));
    if (published) {
        expect_region_is(published, 0, 0, published->w - 1,
                         test_band_top(win) - 1, pixel_bgra_of(0x00, 0x00, 0xFF, 255),
                         "the committed scene did not appear on screen");
        test_frame_free(published);
    }

    test_frame_free(before);
}

/* --------------------------------------------------------------- T2.4 */

/* Fullscreen removes the control bar: its rows become plain display
 * background, the button is gone, and ESC brings it back - unless the config
 * says fullscreen may keep the bar. */
static void t2_4_fullscreen_hides_bar(Window* win)
{
    test_bar_on(win);
    Config* cfg = window_config(win);

    Frame* normal = test_open_scene(win, 700, 500);
    if (!normal) return;

    int cw, ch;
    window_get_client_size(win, &cw, &ch);
    int band_top = test_band_top(win);
    expect(band_top > 0 && ui_bar_is_visible(window_bar(win)), "the bar is not visible before fullscreen");

    expect_region_is(normal, 0, ch - 1, cw - 1, ch - 1,
                     color_bgr_aspixel(cfg->bar_bg, 255),
                     "the bottom row of the window is not the control-bar band");

    HWND btn = ui_bar_control(window_bar(win), SLOT_FULLSCREEN);
    expect(btn != NULL, "the fullscreen control does not exist");
    expect(test_control_shown(btn), "the fullscreen control is hidden while the bar is shown");
    test_frame_free(normal);

    test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_FULLSCREEN));
    expect(window_is_fullscreen(win), "clicking the Fullscreen button did not enter fullscreen");

    int mw, mh;
    window_monitor_size(win, &mw, &mh);
    window_get_client_size(win, &cw, &ch);
    expect(cw == mw && ch == mh, "fullscreen client area is %dx%d, the monitor is %dx%d",
           cw, ch, mw, mh);

    expect(!ui_bar_is_visible(window_bar(win)), "the control bar survived fullscreen");
    expect(ui_bar_thickness(window_bar(win)) == 0, "the bar reports a height of %d in fullscreen",
           ui_bar_thickness(window_bar(win)));
    expect(btn && !test_control_shown(btn), "the fullscreen button is still shown in fullscreen");

    Frame* fs = test_frame_capture(win, window_render(win));
    if (fs) {
        expect_region_is(fs, 0, ch - 1, cw - 1, ch - 1,
                         color_bgr_aspixel(cfg->display_bg, 255),
                         "the rows the control bar used to occupy are not display background");
        expect_region_is(fs, 0, 0, cw - 1, ch - 1,
                         color_bgr_aspixel(cfg->display_bg, 255),
                         "fullscreen left something other than the background on screen");
        test_frame_free(fs);
    }

    test_ui_send_key(win, VK_ESCAPE);
    expect(!window_is_fullscreen(win), "ESC did not leave fullscreen");
    expect(ui_bar_is_visible(window_bar(win)), "the control bar did not come back after ESC");

    Frame* back = test_frame_capture(win, window_render(win));
    if (back) {
        int back_band = test_band_top(win);
        expect(back_band > 0, "the bar band is missing after leaving fullscreen");
        expect_region_is(back, 0, back_band, back->w - 1, back->h - 1,
                         color_bgr_aspixel(cfg->bar_bg, 255),
                         "the restored bar band is not the configured bar colour");
        test_frame_free(back);
    }

    /* Config override: fullscreen keeps the bar when its own rule says so. */
    config_set(cfg, "fullscreen-bar-visibility", "always");
    ui_invalidate(window_render(win));
    window_set_fullscreen(win, true);
    test_input_pump(win);
    expect(ui_bar_is_visible(window_bar(win)),
           "the bar was hidden in fullscreen although fullscreen-bar-visibility is always");
    window_set_fullscreen(win, false);
    test_input_pump(win);
    expect(!window_is_fullscreen(win), "the window did not return from fullscreen");

}

/* --------------------------------------------------------------- T5 (T2.5) */

/* Every control-bar dimension is the logical config value scaled by the
 * window's actual DPI, and the real child-window geometry matches it. */
static void t2_5_dpi_scaling(Window* win)
{
    test_bar_on(win);
    Config* cfg = window_config(win);

    UINT dpi = window_dpi(win);
    expect(dpi >= 96, "the window reports a DPI of %u", (unsigned)dpi);

    expect(dpi_scale(100, 96)  == 100, "100 logical px at 96 dpi scaled to %d",
           dpi_scale(100, 96));
    expect(dpi_scale(100, 192) == 200, "100 logical px at 192 dpi scaled to %d",
           dpi_scale(100, 192));
    expect(dpi_scale(100, 144) == 150, "100 logical px at 144 dpi scaled to %d",
           dpi_scale(100, 144));
    expect(dpi_scale(100, 240) == 250, "100 logical px at 240 dpi scaled to %d",
           dpi_scale(100, 240));

    /* Logical size: the band and its controls scale with the DPI together, so
     * every control keeps its configured width at any display scale. */
    test_window_set_size_logical(win, 1200, 600);
    ui_invalidate(window_render(win));
    test_input_pump(win);

    int want_bar = dpi_scale(cfg->bar_thickness, dpi);
    expect(ui_bar_thickness(window_bar(win)) == want_bar,
           "the bar is %d device px, config bar-thickness %d scaled by DPI %u is %d",
           ui_bar_thickness(window_bar(win)), cfg->bar_thickness, (unsigned)dpi, want_bar);

    /* Doubling the logical value doubles the device geometry exactly. */
    int doubled = cfg->bar_thickness * 2;
    test_config_set_int(cfg, "bar-thickness", doubled);
    ui_invalidate(window_render(win));
    expect(ui_bar_thickness(window_bar(win)) == dpi_scale(doubled, dpi),
           "bar-thickness %d gives %d device px at DPI %u",
           doubled, ui_bar_thickness(window_bar(win)), (unsigned)dpi);
    test_config_reset(cfg);
    test_config_gpu_off(cfg); /* the video pane is d3d11 by default */

    /* The leftmost control of the band carries the geometry: it sits at the
     * padding, at the configured size, centred in the band. */
    BarSlot first = SLOT_COUNT;
    for (BarSlot i = 0; i < SLOT_COUNT; ++i)
        if (test_ui_bar_control_shown(window_bar(win), i)) { first = i; break; }

    HWND btn = first < SLOT_COUNT ? ui_bar_control(window_bar(win), first) : NULL;
    expect(btn != NULL, "there is no control to measure");
    if (btn) {
        ui_invalidate(window_render(win));

        RECT br;
        gle_warnif(!app_GetWindowRect(test_app(), btn, &br));
        POINT o = { 0, 0 };
        gle_warnif(!app_ClientToScreen(test_app(), window_handle(win), &o));   /* child rects come back in screen coords */

        RECT cl;
        gle_warnif(!app_GetClientRect(test_app(), window_handle(win), &cl));
        int client_h = cl.bottom - cl.top;
        int band_top = test_band_top(win);
        int band_h   = test_band_height(win);
        int bw = dpi_scale(cfg->button_w, dpi);
        int bh = dpi_scale(cfg->button_h, dpi);
        int pad = dpi_scale(cfg->bar_pad, dpi);
        int y_off = (band_h - bh) / 2;

        int bx = br.left - o.x, by = br.top - o.y;
        int w = br.right - br.left, h = br.bottom - br.top;

        expect(h == bh, "the fullscreen button is %d px tall; config button-height %d "
                        "at DPI %u is %d", h, cfg->button_h, (unsigned)dpi, bh);
        expect(w == bw, "the fullscreen button is %d px wide; config button-width %d "
                        "at DPI %u is %d", w, cfg->button_w, (unsigned)dpi, bw);
        expect(bx == pad, "the button starts at x=%d, expected the DPI-scaled padding %d",
               bx, pad);
        expect(by == band_top + y_off, "the button is at row %d, expected row %d "
                                       "(band top %d + centring offset %d)",
               by, band_top + y_off, band_top, y_off);
        expect(by >= band_top && by + h <= client_h,
               "the button spans rows %d..%d but the band is rows %d..%d",
               by, by + h - 1, band_top, client_h - 1);

        /* Only the client area clamps the band: a client area smaller than the
         * band leaves a band too short for its controls, which are then held to
         * the window's bottom edge and reach above the band. */
        window_set_size(win, 600, 20);
        ui_invalidate(window_render(win));
        test_input_pump(win);
        int clamp_band = test_band_height(win);
        expect(clamp_band == 20, "a 20-row client area leaves a %d-row band", clamp_band);
        expect(test_control_shown(btn), "a %d-row band hid a %d px control",
               clamp_band, bh);

        RECT cr;
        gle_warnif(!app_GetWindowRect(test_app(), btn, &cr));
        int cy = cr.top - o.y, chh = cr.bottom - cr.top;
        expect(cy + chh == 20, "the control spans rows %d..%d, expected its bottom at row 19",
               cy, cy + chh - 1);
        if (bh > clamp_band) {
            int short_band_top = test_band_top(win);
            expect(cy < short_band_top, "the control stays inside the band that starts at row %d",
                   short_band_top);
        }

        window_set_size(win, 600, 400);
        ui_invalidate(window_render(win));
        test_input_pump(win);
        expect(test_control_shown(btn), "the control vanished after the window grew back");
    }

}

/* --------------------------------------------------------------- T2.6 */

/* A resize is answered by exactly one render pass, and the new capture shows
 * the control bar at the bottom of the new geometry. */
static void t2_6_resize_reactivity(Window* win)
{
    test_bar_on(win);
    const Config* cfg = window_config(win);
    render_set_status_text(window_render(win), NULL);

    window_set_size(win, 640, 480);
    test_input_pump(win);

    int passes_before = test_render_composite_count(window_render(win));
    int commits_before = test_render_commit_count(window_render(win));

    window_set_size(win, 500, 300);
    test_input_pump(win);

    int cw, ch;
    window_get_client_size(win, &cw, &ch);
    expect(cw == 500 && ch == 300, "the client area is %dx%d after a resize to 500x300",
           cw, ch);

    int passes = test_render_composite_count(window_render(win)) - passes_before;
    int commits = test_render_commit_count(window_render(win)) - commits_before;
    expect(passes == 1, "the resize triggered %d render passes, expected exactly 1",
           passes);
    expect(commits == 1, "the resize published %d frames, expected exactly 1", commits);

    Frame* f = test_frame_capture(win, window_render(win));
    if (f) {
        int band_top = test_band_top(win);
        expect(band_top == f->h - ui_bar_thickness(window_bar(win)),
               "the bar band starts at row %d in a %d-row window", band_top, f->h);
        expect_region_is(f, 0, 0, f->w - 1, band_top - 1,
                         color_bgr_aspixel(cfg->display_bg, 255),
                         "the resized capture does not show the display background");
        expect_region_is(f, 0, band_top, f->w - 1, f->h - 1,
                         color_bgr_aspixel(cfg->bar_bg, 255),
                         "the resized capture does not show the control bar in its new position");
        test_frame_free(f);
    }

    /* Resizing to the same size is a no-op: no extra pass, no damage. */
    window_set_size(win, 500, 300);
    test_input_pump(win);
    expect(test_render_composite_count(window_render(win)) == passes_before + 1,
           "resizing to the same size added render passes");

}

/* --------------------------------------------------------------- T2.7 */

/* Degenerate sizes: the smallest window Windows will draw and a window far
 * bigger than the monitor. Both must render without crashing, and the band
 * must clamp instead of spilling outside the client area. */
static void t2_7_degenerate_sizes(Window* win)
{
    test_bar_on(win);
    const Config* cfg = window_config(win);
    render_set_status_text(window_render(win), NULL);

    /* ---- the minimum geometry the OS accepts ---------------------------- */
    window_set_size(win, 1, 1);
    test_input_pump(win);

    int cw = 0, ch = 0;
    window_get_client_size(win, &cw, &ch);
    expect(cw >= 1 && ch >= 1, "the smallest window the OS accepted is %dx%d", cw, ch);

    int bw = 0, bh = 0;
    test_render_buffer_size(window_render(win), &bw, &bh);
    expect(bw == cw && bh == ch,
           "the composite buffers are %dx%d for a %dx%d client area", bw, bh, cw, ch);

    int band = test_band_height(win);
    int want_band = ui_bar_thickness(window_bar(win));
    if (want_band > ch) want_band = ch;
    expect(band == want_band, "the band is %d rows in a %d-row client area", band, ch);
    expect(test_band_top(win) == ch - band,
           "the clamped band starts at row %d, expected %d",
           test_band_top(win), ch - band);

    Frame* tiny = test_frame_capture(win, window_render(win));
    expect(tiny != NULL, "capturing the smallest window failed: %s", util_last_error());
    if (tiny) {
        expect(tiny->w == cw && tiny->h == ch, "the tiny capture is %dx%d, expected %dx%d",
               tiny->w, tiny->h, cw, ch);
        if (band == ch) {
            expect_region_is(tiny, 0, 0, tiny->w - 1, tiny->h - 1,
                             color_bgr_aspixel(cfg->bar_bg, 255),
                             "a window shorter than the bar is not filled with the bar colour");
        } else {
            expect_region_is(tiny, 0, 0, tiny->w - 1, band - 1,
                             color_bgr_aspixel(cfg->display_bg, 255),
                             "the display area of the tiny window is not the display background");
        }
        test_frame_free(tiny);
    }

    HWND btn = ui_bar_control(window_bar(win), SLOT_FULLSCREEN);
    expect(test_control_shown(btn),
          "a control that cannot fit inside a %d-row band is not shown", band);
    int gx, gy, gw, gh;
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_FULLSCREEN, &gx, &gy, &gw, &gh),
          "the control has no geometry");
    expect(gy + gh == ch, "the control ends at row %d, expected the client bottom (row %d)",
           gy + gh - 1, ch - 1);

    /* ---- a window far larger than the monitor ---------------------------- */
    window_set_size(win, 3000, 3000);
    test_input_pump(win);
    window_get_client_size(win, &cw, &ch);
    expect(cw >= 1 && ch >= 1, "the oversized request gave a %dx%d client area", cw, ch);

    test_render_buffer_size(window_render(win), &bw, &bh);
    expect(bw == cw && bh == ch,
           "the composite buffers are %dx%d for the oversized %dx%d client area",
           bw, bh, cw, ch);

    Frame* big = test_frame_capture(win, window_render(win));
    expect(big != NULL, "capturing the oversized window failed: %s", util_last_error());
    if (big) {
        int big_band = test_band_top(win);
        expect(big_band > 0, "the oversized window has no control-bar band");
        expect_region_is(big, 0, 0, big->w - 1, big_band - 1,
                         color_bgr_aspixel(cfg->display_bg, 255),
                         "the oversized display area is not the display background");
        expect_region_is(big, 0, big_band, big->w - 1, big->h - 1,
                         color_bgr_aspixel(cfg->bar_bg, 255),
                         "the oversized window has no control bar at its bottom");
        test_frame_free(big);
    }

    /* The buffers are heap allocated, so a size no window can have is still
     * composable: render_resize() does not cap it. */
    render_resize(window_render(win), 3000, 3000);
    render_stage(window_render(win));
    render_commit(window_render(win));
    test_render_buffer_size(window_render(win), &bw, &bh);
    expect(bw == 3000 && bh == 3000, "render_resize(3000,3000) produced %dx%d buffers",
           bw, bh);

    ui_invalidate(window_render(win));   /* back to the real client size */
}

/* --------------------------------------------------------------- T2.8 */

/* The three control-bar visibility modes, and the media kind the
 * "video+animation" mode keys on. */
static void t2_8_bar_visibility_modes(Window* win)
{
    require_fixture_anim4_gif();
    require_fixture_seed8_png();
    Config* cfg = window_config(win);

    Frame* f = test_open_scene(win, 400, 300);
    if (!f) return;

    expect(config_set(cfg, "control-bar-visibility", "never"),
           "the visibility mode could not be set to never");
    ui_invalidate(window_render(win));
    expect(ui_bar_thickness(window_bar(win)) == 0, "'never' leaves a bar thickness of %d", ui_bar_thickness(window_bar(win)));

    Frame* none = test_frame_capture(win, window_render(win));
    if (none) {
        expect_region_is(none, 0, 0, none->w - 1, none->h - 1,
                         color_bgr_aspixel(cfg->display_bg, 255),
                         "'never' still paints a control-bar band");
        test_frame_free(none);
    }
    HWND btn = ui_bar_control(window_bar(win), SLOT_FULLSCREEN);
    expect(!test_control_shown(btn), "'never' leaves the bar controls shown");

    test_frame_free(f);

    config_set(cfg, "control-bar-visibility", "always");
    ui_invalidate(window_render(win));
    expect(ui_bar_thickness(window_bar(win)) == dpi_scale(cfg->bar_thickness, window_dpi(win)),
           "'always' hides the bar even though nothing else asks for it");

    Frame* yes = test_frame_capture(win, window_render(win));
    if (yes) {
        int band = test_band_top(win);
        expect(band > 0, "'always' paints no control-bar band");
        expect_region_is(yes, 0, band, yes->w - 1, yes->h - 1,
                         color_bgr_aspixel(cfg->bar_bg, 255),
                         "'always' does not paint the control bar");
        expect(test_control_shown(btn), "'always' leaves its control hidden");
        test_frame_free(yes);
    }

    /* "video+animation": the media on screen decides. A still hides the bar, an
     * animation shows it; with nothing loaded the bar is the window shell. */
    config_set(cfg, "control-bar-visibility", "video+animation");

    Frame* still = test_scene(win, "seed8.png", 400, 300);
    expect(media_item_present(render_media(window_render(win))), "the still image is not on screen");
    expect(!media_is_animated(render_media(window_render(win))), "a still image is treated as animated");
    expect(ui_bar_thickness(window_bar(win)) == 0, "a still image still gets a control bar");
    test_frame_free(still);

    Frame* anim = test_scene(win, "anim4.gif", 400, 300);
    expect(media_is_animated(render_media(window_render(win))), "anim4.gif is not treated as animated");
    expect(ui_bar_thickness(window_bar(win)) > 0, "an animation has no control bar");
    test_frame_free(anim);

    test_media_clear(render_media(window_render(win)));
    ui_invalidate(window_render(win));
    expect(!media_item_present(render_media(window_render(win))), "clearing the item left it on screen");
    expect(ui_bar_thickness(window_bar(win)) > 0, "with no media the bar disappeared");

}

/* --------------------------------------------------------------- T2.9 */

/* The status text belongs to the display area, not to the bar: it is painted when
 * the bar is there, when the bar is switched off, and in fullscreen - and
 * nowhere when there is no status text. */
static void t2_9_status_text_in_display_area(Window* win)
{
    test_bar_on(win);
    Config* cfg = window_config(win);
    const color_bgr display = color_bgr_of(0x30, 0x20, 0x10);
    expect(test_config_set_colour(cfg, "display-background", display),
           "the display background could not be set");
    expect(test_config_set_colour(cfg, "bar-background", color_bgr_of(0x11, 0xAB, 0xF0)),
           "the control bar colour could not be set");
    expect(test_config_set_colour(cfg, "text-color", color_bgr_of(0xFF, 0xFF, 0xFF)),
           "the text colour could not be set");

    window_set_size(win, 600, 400);
    render_set_status_text(window_render(win), "no media loaded");
    ui_invalidate(window_render(win));
    test_input_pump(win);

    Frame* f = test_frame_capture(win, window_render(win));
    if (!f) return;

    int band_top = test_band_top(win);
    expect(band_top > 0, "the control bar is not painted in a 600x400 window");

    int left = 0, right = 0;
    int ink = test_ink_extent(f, 0, band_top, &left, &right);
    expect_region_has_ink(f, 0, 0, f->w - 1, band_top - 1, 1,
                          "the status text is missing from the display area");
    /* Centred horizontally in the display area. */
    if (ink > 0)
        expect((left + right) / 2 >= f->w / 2 - 3 && (left + right) / 2 <= f->w / 2 + 3,
               "the status text is not centred: it spans columns %d..%d of %d",
               left, right, f->w);
    if (test_failure_count())
        test_failure_image(f, 0, 0, f->w - 1, band_top - 1, left <= right ? left : -1, -1);
    expect_region_is(f, 0, band_top, f->w - 1, f->h - 1,
                     color_bgr_aspixel(cfg->bar_bg, 255),
                     "the status text spilled into the control-bar band");
    test_frame_free(f);

    /* With no bar at all the display area is the whole client area. */
    config_set(cfg, "control-bar-visibility", "never");
    ui_invalidate(window_render(win));
    test_input_pump(win);
    f = test_frame_capture(win, window_render(win));
    if (f) {
        expect(test_band_top(win) < 0, "'never' still reserves a control-bar band");
        ink = test_ink_extent(f, 0, f->h, &left, &right);
        expect_region_has_ink(f, 0, 0, f->w - 1, f->h - 1, 1,
                              "the status text vanishes when the control bar is hidden");
        if (ink > 0)
            expect((left + right) / 2 >= f->w / 2 - 3 && (left + right) / 2 <= f->w / 2 + 3,
                   "the status text is not centred without a bar: columns %d..%d of %d",
                   left, right, f->w);
        if (test_failure_count())
            test_failure_image(f, 0, 0, f->w - 1, f->h - 1, left <= right ? left : -1, -1);
        test_frame_free(f);
    }

    /* Fullscreen: the bar is gone, so the text fills the whole client area. */
    test_config_reset(cfg);
    test_config_gpu_off(cfg); /* the video pane is d3d11 by default */
    test_config_set_colour(cfg, "display-background", display);
    window_set_fullscreen(win, true);
    test_input_pump(win);
    f = test_frame_capture(win, window_render(win));
    if (f) {
        expect(test_band_top(win) < 0, "fullscreen still paints a control-bar band");
        /* Scan only the middle rows: the text is centred vertically. */
        int mid = f->h / 2;
        ink = test_ink_extent(f, mid / 2, mid + f->h / 2, &left, &right);
        expect_region_has_ink(f, 0, mid / 2, f->w - 1, mid + f->h / 2 - 1, 1,
                              "the status text is not painted in fullscreen");
        test_frame_free(f);
    }
    window_set_fullscreen(win, false);
    test_input_pump(win);

    /* Nothing is painted when there is no status text. */
    render_set_status_text(window_render(win), NULL);
    ui_invalidate(window_render(win));
    test_input_pump(win);
    f = test_frame_capture(win, window_render(win));
    if (f) {
        band_top = test_band_top(win);
        expect(band_top > 0, "the control bar disappeared after leaving fullscreen");
        expect_region_rgb_is(f, 0, 0, f->w - 1, band_top - 1,
                             color_bgr_aspixel(cfg->display_bg, 255), 0,
                             "rows of the display area are painted with no status text set");
        test_frame_free(f);
    }

}

/* --------------------------------------------------------------- T2.10 */

/* Fullscreen has its own visibility rule; leaving it returns to the regular
 * one, so the bar is never latched off. */
static void t2_10_fullscreen_visibility_rule(Window* win)
{
    require_fixture_anim4_gif();
    require_fixture_seed8_png();
    Config* cfg = window_config(win);
    config_set(cfg, "control-bar-visibility", "video+animation");
    config_set(cfg, "fullscreen-bar-visibility", "always");

    /* A still image: the media rule hides the bar outside fullscreen. */
    Frame* still = test_scene(win, "seed8.png", 600, 400);
    test_frame_free(still);
    window_set_size(win, 600, 400);
    ui_invalidate(window_render(win));
    test_input_pump(win);
    expect(!ui_bar_is_visible(window_bar(win)), "a still image shows the control bar");

    window_set_fullscreen(win, true);
    test_input_pump(win);
    expect(ui_bar_is_visible(window_bar(win)),
           "fullscreen-bar-visibility=always still hid the bar in fullscreen");

    window_set_fullscreen(win, false);
    test_input_pump(win);
    expect(!ui_bar_is_visible(window_bar(win)),
           "leaving fullscreen kept the fullscreen rule on the bar");

    /* The media rule applies again. */
    Frame* anim = test_scene(win, "anim4.gif", 600, 400);
    test_frame_free(anim);
    expect(ui_bar_is_visible(window_bar(win)), "the bar cannot come back after fullscreen");
    HWND btn = ui_bar_control(window_bar(win), SLOT_FULLSCREEN);
    expect(test_control_shown(btn), "the bar is visible but its control is hidden");

    /* "video+animation" in fullscreen follows the media, like the regular rule. */
    config_set(cfg, "fullscreen-bar-visibility", "video+animation");
    ui_invalidate(window_render(win));
    window_set_fullscreen(win, true);
    test_input_pump(win);
    expect(ui_bar_is_visible(window_bar(win)), "fullscreen hid the bar for an animation");
    test_frame_free(test_scene(win, "seed8.png", 600, 400));
    ui_invalidate(window_render(win));
    expect(!ui_bar_is_visible(window_bar(win)), "fullscreen showed the bar for a still image");
    window_set_fullscreen(win, false);
    test_input_pump(win);

}

/* --------------------------------------------------------------- T2.11 */

/* Closing the window takes its controls with it: the bar keeps their handles,
 * and a click on them fails. */
static void t2_11_closed_window_controls(void)
{
    Window* win = window_create(test_app(), NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    test_bar_on(win);
    window_set_size(win, 400, 300);
    ui_invalidate(window_render(win));
    test_input_pump(win);

    expect(test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_FULLSCREEN)), "clicking the fullscreen control was refused");
    expect(window_is_fullscreen(win), "the fullscreen click did not enter fullscreen");
    window_set_fullscreen(win, false);
    test_input_pump(win);

    window_request_close(win);
    test_input_pump(win);

    expect(window_handle(win) == NULL, "the window did not close");
    HWND dead = ui_bar_control(window_bar(win), SLOT_FULLSCREEN);
    expect(dead != NULL && !app_IsWindow(test_app(), dead),
           "a control of a closed window is still a live window");
    expect(!test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_FULLSCREEN)),
           "clicking a control of a closed window reported success");
    expect(!window_is_fullscreen(win), "a stale control brought the window fullscreen");

    /* The closed object is finished: a fresh one takes its place. */
    window_destroy(win);
    expect(win = window_create(test_app(), NULL), "the window could not be recreated: %s", util_last_error());
    test_input_pump(win);

    HWND btn = ui_bar_control(window_bar(win), SLOT_FULLSCREEN);
    expect(btn != NULL && app_IsWindow(test_app(), btn), "the recreated window has no fullscreen control");
    expect(test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_FULLSCREEN)), "the recreated control cannot be clicked");
    expect(window_is_fullscreen(win), "the recreated control did not enter fullscreen");
    window_set_fullscreen(win, false);
    test_input_pump(win);

    window_destroy(win);
}

/* --------------------------------------------------------------- T2.16 */

/* WM_DPICHANGED hands the app a rect for the new monitor. Applying it keeps the
 * composite buffers and the capture in step with the client area. */
static void t2_16_dpi_change_refits(Window* win)
{
    test_bar_on(win);
    const Config* cfg = window_config(win);
    window_set_size(win, 600, 400);
    ui_invalidate(window_render(win));
    test_input_pump(win);

    RECT outer;
    gle_warnif(!app_GetWindowRect(test_app(), window_handle(win), &outer));
    int w = outer.right - outer.left, h = outer.bottom - outer.top;
    RECT suggested = { outer.left + 37, outer.top + 21,
                       outer.left + 37 + w - 60, outer.top + 21 + h - 40 };

    app_SendMessageW(test_app(), window_handle(win), WM_DPICHANGED,
                 (WPARAM)app_GetDpiForWindow(test_app(), window_handle(win)), (LPARAM)&suggested);
    test_input_pump(win);

    RECT now;
    gle_warnif(!app_GetWindowRect(test_app(), window_handle(win), &now));
    expect(now.left == suggested.left && now.top == suggested.top &&
           now.right == suggested.right && now.bottom == suggested.bottom,
           "WM_DPICHANGED was ignored: the window sits at (%d,%d)-(%d,%d), "
           "the suggested rect is (%d,%d)-(%d,%d)",
           now.left, now.top, now.right, now.bottom,
           suggested.left, suggested.top, suggested.right, suggested.bottom);

    int cw = 0, ch = 0, bw = 0, bh = 0;
    window_get_client_size(win, &cw, &ch);
    test_render_buffer_size(window_render(win), &bw, &bh);
    expect(bw == cw && bh == ch,
           "after the DPI change the buffers are %dx%d for a %dx%d client area",
           bw, bh, cw, ch);

    Frame* f = test_frame_capture(win, window_render(win));
    if (f) {
        expect(f->w == cw && f->h == ch, "the capture is %dx%d for a %dx%d client area",
               f->w, f->h, cw, ch);
        int band_top = test_band_top(win);
        expect(band_top > 0, "the control bar disappeared after the DPI change");
        expect_region_is(f, 0, band_top, f->w - 1, f->h - 1,
                         color_bgr_aspixel(cfg->bar_bg, 255),
                         "the band does not fill the bottom of the window after the DPI change");
        test_frame_free(f);
    }

}

/* --------------------------------------------------------------- T2.17 */

/* The title bar names the media the viewer is on - its basename, never the
 * whole path - and the message the empty display area carries when nothing is
 * displayed. */
static void t2_17_title_names_the_item(void)
{
    require_fixture_empty_png();
    require_fixture_seed64_png();
    /* The window is built here: the assertion needs a title given at creation,
     * which the harness's plain test window never has. */
    Window* win = window_create(test_app(), "holiday.jpg");
    if (!win) {
        expect(false, "the test window could not be created: %s", util_last_error());
        return;
    }

    char* title;

    /* A window created on a file starts with that file's name. */
    title = test_window_title(win);
    expect(strcmp(title, "holiday.jpg") == 0,
           "a window opened on \"holiday.jpg\" is titled \"%s\"", title);
    free(title);

    Frame* f = test_open_scene(win, 600, 400);

    /* The item on screen takes over: its basename, never the whole path. */
    char* path = fixture_path("seed64.png");
    expect(test_render_load(window_render(win), path), "seed64.png could not be loaded: %s", util_last_error());
    title = test_window_title(win);
    expect(strcmp(title, "seed64.png") == 0,
           "the title reads \"%s\"; the item on screen is %s", title, path);
    free(title);

    /* A decode that fails still names the file it tried to read. */
    char* broken = fixture_path("empty.png");
    expect(!test_render_load(window_render(win), broken), "the empty fixture reported as loaded");
    title = test_window_title(win);
    expect(strcmp(title, "empty.png") == 0,
           "the title reads \"%s\" while the error view holds %s", title, broken);
    free(title);

    /* The media object is emptied while the pipeline still holds the item: the
     * title keeps naming that item. Only a pipeline with no item gives way to the
     * placeholder message. */
    test_media_clear(render_media(window_render(win)));
    title = test_window_title(win);
    expect(strcmp(title, "empty.png") == 0,
           "after test_media_clear(render_media()) the title reads \"%s\"", title);
    free(title);

    render_clear_display(window_render(win));
    title = test_window_title(win);
    expect(strcmp(title, "no media loaded") == 0,
           "after render_clear_display() the title reads \"%s\"", title);
    free(title);

    free(path);
    free(broken);
    test_frame_free(f);
    window_destroy(win);
}

/* -------------------------------- T2.18 a view-order step keeps the title on the item */

/* A step replaces the unit on the pipeline: the media the cursor left keeps painting
 * its pane until the one that replaces it is ready, and the object of a pane the new
 * unit does not have is destroyed with it. Through all of that the title names the
 * media the pipeline is on - the media of a split unit, never the .txt beside it. */
static void t2_18_title_follows_a_view_order_step(Window* win)
{
    require_fixture_media100x50_ppm();
    require_fixture_pair_png();
    require_fixture_pair_txt();
    require_fixture_seed64_png();
    require_fixture_seed8_png();
    char* first  = fixture_path("seed64.png");
    char* second = fixture_path("media100x50.ppm");
    char* pair   = fixture_path("pair.png");
    char* pair_b = fixture_path("pair.txt");
    char* last   = fixture_path("seed8.png");
    const char* order[5] = { first, second, pair, pair_b, last };
    static const char* shown[4] = { "seed64.png", "media100x50.ppm", "pair.png", "seed8.png" };
    Frame* f = test_open_scene(win, 800, 600);
    char* title;

    vo_seed(window_view_order(win), order, 5, first);
    expect(test_render_load(window_render(win), first), "seed64.png could not be loaded: %s", util_last_error());

    /* One step at a time, including the composite that follows it. */
    for (int i = 0; i < 4; ++i) {
        if (i) { test_ui_send_key(win, VK_RIGHT); test_input_pump(win); }
        expect(test_render_wait_idle(window_render(win), 2000), "the step to %s never came to rest", shown[i]);
        ui_invalidate(window_render(win));
        title = test_window_title(win);
        expect(strcmp(title, shown[i]) == 0,
               "the title reads \"%s\" while the pipeline is on %s", title, shown[i]);
        free(title);
    }

    /* Back into a unit: the media pane holds pair.png, the title names it. */
    test_ui_send_key(win, VK_LEFT);
    test_input_pump(win);
    expect(test_render_wait_idle(window_render(win), 2000), "the step back never came to rest");
    ui_invalidate(window_render(win));
    title = test_window_title(win);
    expect(strcmp(title, "pair.png") == 0,
           "the title reads \"%s\" for the unit pair.png + pair.txt", title);
    free(title);

    free(first); free(second); free(pair); free(pair_b); free(last);
    test_frame_free(f);
}

/* -------------------------------- T2.27 the title mode picks what the title bar shows */

/* `window-title` chooses the title-bar text: the basename (default), the whole
 * path, or the app name. With no item on the pipeline the basename and full-path
 * modes fall back to the message the empty display area carries; the fixed mode keeps
 * its own name. */
static void t2_27_title_mode_selects_the_text(void)
{
    require_fixture_seed64_png();
    Window* win = window_create(test_app(), "holiday.jpg");
    if (!win) {
        expect(false, "the test window could not be created: %s", util_last_error());
        return;
    }

    Config* cfg = window_config(win);
    char* before = test_config_value_text(cfg, "window-title");
    char* path   = fixture_path("seed64.png");
    Frame* f = test_open_scene(win, 600, 400);

    static const struct { const char* mode; const char* none; const char* item; } modes[] = {
        { "basename",  NO_MEDIA_MESSAGE, "seed64.png" },
        { "full-path", NO_MEDIA_MESSAGE, NULL },        /* NULL: the path itself */
        { "fixed",     APP_TITLE_TEXT,   APP_TITLE_TEXT },
    };

    for (int i = 0; i < (int)countof(modes); ++i) {
        expect(config_set(cfg, "window-title", modes[i].mode),
               "'%s' was refused as a title mode", modes[i].mode);

        render_clear_display(window_render(win));
        char* title = test_window_title(win);
        expect(strcmp(title, modes[i].none) == 0,
               "the '%s' mode titles an empty pipeline \"%s\"", modes[i].mode, title);
        free(title);

        expect(test_render_load(window_render(win), path),
               "seed64.png could not be loaded: %s", util_last_error());
        const char* want = modes[i].item ? modes[i].item : path;
        title = test_window_title(win);
        expect(strcmp(title, want) == 0,
               "the '%s' mode titles the window \"%s\" for the item %s",
               modes[i].mode, title, want);
        free(title);
    }

    config_set(cfg, "window-title", before);
    free(before);
    free(path);
    test_frame_free(f);
    window_destroy(win);
}

const Test phase2_tests[] = {
    INTEGRATION_TEST("T2.1", "client area is exactly the requested size", t2_1_client_size),
    INTEGRATION_TEST("T2.2", "display background fills the display area", t2_2_background_colour),
    INTEGRATION_TEST("T2.3", "redraws are flicker-free and atomic", t2_3_no_flicker),
    INTEGRATION_TEST("T2.4", "fullscreen hides the control bar", t2_4_fullscreen_hides_bar),
    INTEGRATION_TEST("T2.5", "UI geometry scales with the window DPI", t2_5_dpi_scaling),
    INTEGRATION_TEST("T2.6", "a resize triggers exactly one render pass", t2_6_resize_reactivity),
    INTEGRATION_TEST("T2.7", "1x1 and 3000x3000 windows behave", t2_7_degenerate_sizes),
    INTEGRATION_TEST("T2.8", "control-bar visibility modes", t2_8_bar_visibility_modes),
    INTEGRATION_TEST("T2.9", "status text is painted in the display area", t2_9_status_text_in_display_area),
    INTEGRATION_TEST("T2.10", "fullscreen has its own visibility rule", t2_10_fullscreen_visibility_rule),
    UNIT_TEST("T2.11", "closed-window controls are not clickable", t2_11_closed_window_controls),
    INTEGRATION_TEST("T2.16", "a DPI change re-fits the window and buffers", t2_16_dpi_change_refits),
    UNIT_TEST("T2.17", "the title bar names the item on screen", t2_17_title_names_the_item),
    REAL_INTEGRATION_TEST("T2.18", "a view-order step keeps the title on the item", t2_18_title_follows_a_view_order_step),
    UNIT_TEST("T2.27", "the title mode picks the title-bar text", t2_27_title_mode_selects_the_text),
    TEST_TABLE_END,
};
