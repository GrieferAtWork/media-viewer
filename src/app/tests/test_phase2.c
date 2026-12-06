#include "../definc.h"
//

#include "test_phase2.h"
#include "test_phase2_bar.h"
#include "test_core.h"

#include <stdio.h>
#include <string.h>

#include "../window.h"
#include "../render.h"
#include "../ui_bar.h"
#include "../config.h"
#include "../input.h"
#include "../util.h"

/* Scene setup and the ink probes (test_open_scene, test_close_scene,
   test_control_shown, test_ink_extent) live in test_core.c and are shared with
   test_phase2_bar.c. */

/* --------------------------------------------------------------- T2.1 */

/* window_set_size() makes the client area exactly the requested size - the
   non-client border is measured, never assumed - and the composite buffer and
   the capture follow it. */
static void t2_1_client_size(void)
{
    config_reset();

    window_set_size(640, 480);
    input_pump();

    int cw = 0, ch = 0;
    window_get_client_size(&cw, &ch);
    expect(cw == 640 && ch == 480,
           "window_set_size(640,480) produced a %dx%d client area", cw, ch);

    int bw = 0, bh = 0;
    render_buffer_size(&bw, &bh);
    expect(bw == cw && bh == ch,
           "the composite buffer is %dx%d while the client area is %dx%d",
           bw, bh, cw, ch);

    Frame* f = test_open_scene(640, 480);
    expect(f != NULL, "frame_capture failed: %s", util_last_error());
    if (f) {
        expect(f->w == 640 && f->h == 480,
               "the captured frame is %dx%d, not 640x480", f->w, f->h);
        frame_free(f);
    }

    /* Odd dimensions are not rounded: the client area is exact. */
    window_set_size(331, 227);
    input_pump();
    window_get_client_size(&cw, &ch);
    expect(cw == 331 && ch == 227, "a 331x227 request gave %dx%d", cw, ch);

    /* Degenerate requests are clamped rather than ignored; the smallest client
       area Windows accepts is still painted correctly (see T2.7). */
    window_set_size(0, -8);
    input_pump();
    window_get_client_size(&cw, &ch);
    expect(cw >= 1 && ch >= 1, "a 0x-8 request gave %dx%d", cw, ch);

    test_close_scene(NULL);
}

/* --------------------------------------------------------------- T2.2 */

/* With no media loaded every pixel that is not the control-bar band is the
   configured display background, pixel for pixel. */
static void t2_2_background_colour(void)
{
    config_reset();

    const int dr = 0x12, dg = 0x34, db = 0x56;
    const int br = 0xF0, bg = 0xAB, bb = 0x11;

    expect(config_set_colour("display-background", dr, dg, db) == 1,
           "the display background could not be set");
    expect(config_set_colour("bar-background", br, bg, bb) == 1,
           "the control bar colour could not be set");

    Frame* f = test_open_scene(512, 384);
    if (!f) { test_close_scene(NULL); return; }

    int band_top = ui_bar_band_top(f->h);
    expect(band_top > 0, "the control bar covers no rows of a 384-row client area");

    int mid = f->w / 2;

    /* The whole media area is the configured background, pixel for pixel. */
    expect_region_is(f, 0, 0, f->w - 1, band_top - 1, dr, dg, db, 255,
                     "the media area is not uniformly the configured display background");
    expect_region_is(f, 0, band_top, f->w - 1, f->h - 1, br, bg, bb, 255,
                     "the control-bar band is not the configured bar colour");

    /* The band boundary is exactly one pixel sharp: the row above the band is
       background, the row at the band is the bar colour. */
    expect_region_is(f, mid, band_top - 1, mid, band_top - 1, dr, dg, db, 255,
                     "the row just above the band is not display background");
    expect_region_is(f, mid, band_top, mid, band_top, br, bg, bb, 255,
                     "the first row of the band is not the bar colour");

    test_close_scene(f);
}

/* --------------------------------------------------------------- T2.3 */

/* A redraw of an unchanged scene is bit-identical, and a scene that is only
   half composed never reaches the screen: the staged buffer is invisible until
   render_commit() publishes it in one step. */
static void t2_3_no_flicker(void)
{
    config_reset();

    Frame* before = test_open_scene(600, 400);
    if (!before) { test_close_scene(NULL); return; }

    int passes_before = render_composite_count();
    int commits_before = render_commit_count();

    ui_invalidate();
    ui_invalidate();
    input_pump();

    Frame* after = frame_capture();
    expect(after != NULL, "the second capture failed: %s", util_last_error());
    if (after) {
        expect(after->w == before->w && after->h == before->h,
              "a redraw changed the frame size to %dx%d", after->w, after->h);
        int first_diff = -1;
        size_t n = (size_t)after->w * after->h * 4;
        for (size_t i = 0; i < n; ++i)
            if (after->rgba[i] != before->rgba[i]) { first_diff = (int)i; break; }
        expect(first_diff == -1, "redraw differs at byte %d", first_diff);
        frame_free(after);
    }

    expect(render_composite_count() - passes_before == 2,
           "two ui_invalidate() calls produced %d render passes",
           render_composite_count() - passes_before);
    expect(render_commit_count() - commits_before == 2,
           "two ui_invalidate() calls produced %d commits",
           render_commit_count() - commits_before);

    /* Stage-only: the new scene is composed but not published. */
    Frame* snapshot = frame_capture();
    int old_r, old_g, old_b, old_a;
    frame_px(snapshot, 10, 10, &old_r, &old_g, &old_b, &old_a);

    config_set_colour("display-background", 0xFF, 0x00, 0x00);
    render_stage();
    expect(render_pending() == 1, "render_stage() did not leave a scene to publish");

    Frame* mid = frame_capture();
    if (mid) {
        int r, g, b, a;
        frame_px(mid, 10, 10, &r, &g, &b, &a);
        expect(r == old_r && g == old_g && b == old_b,
               "a half-composed frame is already visible: (%02x,%02x,%02x) instead of "
               "(%02x,%02x,%02x)", r, g, b, old_r, old_g, old_b);
        frame_free(mid);
    }

    render_commit();
    expect(render_pending() == 0, "render_commit() left the staged scene pending");

    Frame* published = frame_capture();
    if (published) {
        expect_region_is(published, 0, 0, published->w - 1,
                         ui_bar_band_top(published->h) - 1, 0xFF, 0x00, 0x00, 255,
                         "the committed scene did not appear on screen");
        frame_free(published);
    }

    config_reset();
    ui_invalidate();
    frame_free(snapshot);
    frame_free(before);
    test_close_scene(NULL);
}

/* --------------------------------------------------------------- T2.4 */

/* Fullscreen removes the control bar: its rows become plain display
   background, the button is gone, and ESC brings it back - unless the config
   says fullscreen may keep the bar. */
static void t2_4_fullscreen_hides_bar(void)
{
    config_reset();

    Frame* normal = test_open_scene(700, 500);
    if (!normal) { test_close_scene(NULL); return; }

    int cw, ch;
    window_get_client_size(&cw, &ch);
    int band_top = ui_bar_band_top(ch);
    expect(band_top > 0 && ui_bar_is_visible(), "the bar is not visible before fullscreen");

    expect_region_is(normal, 0, ch - 1, cw - 1, ch - 1,
                     config()->bar_bg[0], config()->bar_bg[1], config()->bar_bg[2], 255,
                     "the bottom row of the window is not the control-bar band");

    HWND btn = ui_bar_control("fullscreen");
    expect(btn != NULL, "the fullscreen control does not exist");
    expect(test_control_shown(btn), "the fullscreen control is hidden while the bar is shown");
    frame_free(normal);

    ui_click_button("fullscreen");
    expect(window_is_fullscreen() == 1, "clicking the Fullscreen button did not enter fullscreen");

    int mw, mh;
    window_monitor_size(&mw, &mh);
    window_get_client_size(&cw, &ch);
    expect(cw == mw && ch == mh, "fullscreen client area is %dx%d, the monitor is %dx%d",
           cw, ch, mw, mh);

    expect(ui_bar_is_visible() == 0, "the control bar survived fullscreen");
    expect(ui_bar_height() == 0, "the bar reports a height of %d in fullscreen",
           ui_bar_height());
    expect(btn && !test_control_shown(btn), "the fullscreen button is still shown in fullscreen");

    Frame* fs = frame_capture();
    if (fs) {
        expect_region_is(fs, 0, ch - 1, cw - 1, ch - 1,
                         config()->display_bg[0], config()->display_bg[1],
                         config()->display_bg[2], 255,
                         "the rows the control bar used to occupy are not display background");
        expect_region_is(fs, 0, 0, cw - 1, ch - 1,
                         config()->display_bg[0], config()->display_bg[1],
                         config()->display_bg[2], 255,
                         "fullscreen left something other than the background on screen");
        frame_free(fs);
    }

    ui_send_key(VK_ESCAPE);
    expect(window_is_fullscreen() == 0, "ESC did not leave fullscreen");
    expect(ui_bar_is_visible() == 1, "the control bar did not come back after ESC");

    Frame* back = frame_capture();
    if (back) {
        int back_band = ui_bar_band_top(back->h);
        expect(back_band > 0, "the bar band is missing after leaving fullscreen");
        expect_region_is(back, 0, back_band, back->w - 1, back->h - 1,
                         config()->bar_bg[0], config()->bar_bg[1],
                         config()->bar_bg[2], 255,
                         "the restored bar band is not the configured bar colour");
        frame_free(back);
    }

    /* Config override: fullscreen keeps the bar when asked to. */
    config_set_bool("fullscreen-hides-bar", 0);
    ui_invalidate();
    window_set_fullscreen(1);
    input_pump();
    expect(ui_bar_is_visible() == 1,
           "the bar was hidden in fullscreen although fullscreen-hides-bar is false");
    window_set_fullscreen(0);
    input_pump();
    expect(window_is_fullscreen() == 0, "the window did not return from fullscreen");

    test_close_scene(NULL);
}

/* --------------------------------------------------------------- T5 (T2.5) */

/* Every control-bar dimension is the logical config value scaled by the
   window's actual DPI, and the real child-window geometry matches it. */
static void t2_5_dpi_scaling(void)
{
    config_reset();

    UINT dpi = window_dpi();
    expect(dpi >= 96, "the window reports a DPI of %u", (unsigned)dpi);

    expect(dpi_scale(100, 96)  == 100, "100 logical px at 96 dpi scaled to %d",
           dpi_scale(100, 96));
    expect(dpi_scale(100, 192) == 200, "100 logical px at 192 dpi scaled to %d",
           dpi_scale(100, 192));
    expect(dpi_scale(100, 144) == 150, "100 logical px at 144 dpi scaled to %d",
           dpi_scale(100, 144));
    expect(dpi_scale(100, 240) == 250, "100 logical px at 240 dpi scaled to %d",
           dpi_scale(100, 240));

    /* Wide enough that every control fits at its configured width. */
    window_set_size(1200, 600);
    ui_invalidate();
    input_pump();

    int want_bar = dpi_scale(config()->bar_height, dpi);
    expect(ui_bar_height() == want_bar,
           "the bar is %d device px, config bar-height %d scaled by DPI %u is %d",
           ui_bar_height(), config()->bar_height, (unsigned)dpi, want_bar);

    /* Doubling the logical value doubles the device geometry exactly. */
    int doubled = config()->bar_height * 2;
    config_set_int("bar-height", doubled);
    ui_invalidate();
    expect(ui_bar_height() == dpi_scale(doubled, dpi),
           "bar-height %d gives %d device px at DPI %u",
           doubled, ui_bar_height(), (unsigned)dpi);
    config_reset();

    /* The leftmost control of the band carries the geometry: it sits at the
       padding, at the configured size, centred in the band. */
    static const char* band_order[] = { "prev", "next", "fullscreen", "playpause",
                                        "seek", "zoomfit", "zoomin", "zoomout", "volume" };
    const char* first_id = NULL;
    for (size_t i = 0; i < sizeof(band_order) / sizeof(band_order[0]); ++i)
        if (ui_bar_control_shown(band_order[i])) { first_id = band_order[i]; break; }

    HWND btn = first_id ? ui_bar_control(first_id) : NULL;
    expect(btn != NULL, "there is no control to measure");
    if (btn) {
        config_reset();
        ui_invalidate();

        RECT br;
        GetWindowRect(btn, &br);
        POINT o = { 0, 0 };
        ClientToScreen(window_handle(), &o);   /* child rects come back in screen coords */

        RECT cl;
        GetClientRect(window_handle(), &cl);
        int client_h = cl.bottom - cl.top;
        int band_top = ui_bar_band_top(client_h);
        int band_h   = ui_bar_band_height(client_h);
        int bw = dpi_scale(config()->button_w, dpi);
        int bh = dpi_scale(config()->button_h, dpi);
        int pad = dpi_scale(config()->bar_pad, dpi);
        int y_off = (band_h - bh) / 2;

        int bx = br.left - o.x, by = br.top - o.y;
        int w = br.right - br.left, h = br.bottom - br.top;

        expect(h == bh, "the fullscreen button is %d px tall; config button-height %d "
                        "at DPI %u is %d", h, config()->button_h, (unsigned)dpi, bh);
        expect(w == bw, "the fullscreen button is %d px wide; config button-width %d "
                        "at DPI %u is %d", w, config()->button_w, (unsigned)dpi, bw);
        expect(bx == pad, "the button starts at x=%d, expected the DPI-scaled padding %d",
               bx, pad);
        expect(by == band_top + y_off, "the button is at row %d, expected row %d "
                                       "(band top %d + centring offset %d)",
               by, band_top + y_off, band_top, y_off);
        expect(by >= band_top && by + h <= client_h,
               "the button spans rows %d..%d but the band is rows %d..%d",
               by, by + h - 1, band_top, client_h - 1);

        /* bar-height is normalized to button-height + 2*bar-pad, so the band
           always fits its controls; only a client area smaller than the band
           can clamp it away. */
        window_set_size(600, 20);
        ui_invalidate();
        input_pump();
        int clamp_band = ui_bar_band_height(20);
        expect(clamp_band == 20, "a 20-row client area leaves a %d-row band", clamp_band);
        expect(!test_control_shown(btn), "a %d-row band still shows a %d px control",
               clamp_band, bh);

        window_set_size(600, 400);
        ui_invalidate();
        expect(test_control_shown(btn), "the control stayed hidden after the window grew back");
    }

    test_close_scene(NULL);
}

/* --------------------------------------------------------------- T2.6 */

/* A resize is answered by exactly one render pass, and the new capture shows
   the control bar at the bottom of the new geometry. */
static void t2_6_resize_reactivity(void)
{
    config_reset();
    render_set_status_text(NULL);

    window_set_size(640, 480);
    input_pump();

    int passes_before = render_composite_count();
    int commits_before = render_commit_count();

    window_set_size(500, 300);
    input_pump();

    int cw, ch;
    window_get_client_size(&cw, &ch);
    expect(cw == 500 && ch == 300, "the client area is %dx%d after a resize to 500x300",
           cw, ch);

    int passes = render_composite_count() - passes_before;
    int commits = render_commit_count() - commits_before;
    expect(passes == 1, "the resize triggered %d render passes, expected exactly 1",
           passes);
    expect(commits == 1, "the resize published %d frames, expected exactly 1", commits);

    Frame* f = frame_capture();
    if (f) {
        int band_top = ui_bar_band_top(f->h);
        expect(band_top == f->h - ui_bar_height(),
               "the bar band starts at row %d in a %d-row window", band_top, f->h);
        expect_region_is(f, 0, 0, f->w - 1, band_top - 1,
                         config()->display_bg[0], config()->display_bg[1],
                         config()->display_bg[2], 255,
                         "the resized capture does not show the display background");
        expect_region_is(f, 0, band_top, f->w - 1, f->h - 1,
                         config()->bar_bg[0], config()->bar_bg[1],
                         config()->bar_bg[2], 255,
                         "the resized capture does not show the control bar in its new position");
        frame_free(f);
    }

    /* Resizing to the same size is a no-op: no extra pass, no damage. */
    window_set_size(500, 300);
    input_pump();
    expect(render_composite_count() == passes_before + 1,
           "resizing to the same size added render passes");

    test_close_scene(NULL);
}

/* --------------------------------------------------------------- T2.7 */

/* Degenerate sizes: the smallest window Windows will draw and a window far
   bigger than the monitor. Both must render without crashing, and the band
   must clamp instead of spilling outside the client area. */
static void t2_7_degenerate_sizes(void)
{
    config_reset();
    render_set_status_text(NULL);

    /* ---- the minimum geometry the OS accepts ---------------------------- */
    window_set_size(1, 1);
    input_pump();

    int cw = 0, ch = 0;
    window_get_client_size(&cw, &ch);
    expect(cw >= 1 && ch >= 1, "the smallest window the OS accepted is %dx%d", cw, ch);

    int bw = 0, bh = 0;
    render_buffer_size(&bw, &bh);
    expect(bw == cw && bh == ch,
           "the composite buffers are %dx%d for a %dx%d client area", bw, bh, cw, ch);

    int band = ui_bar_band_height(ch);
    int want_band = ui_bar_height();
    if (want_band > ch) want_band = ch;
    expect(band == want_band, "the band is %d rows in a %d-row client area", band, ch);
    expect(ui_bar_band_top(ch) == ch - band,
           "the clamped band starts at row %d, expected %d",
           ui_bar_band_top(ch), ch - band);

    Frame* tiny = frame_capture();
    expect(tiny != NULL, "capturing the smallest window failed: %s", util_last_error());
    if (tiny) {
        expect(tiny->w == cw && tiny->h == ch, "the tiny capture is %dx%d, expected %dx%d",
               tiny->w, tiny->h, cw, ch);
        if (band == ch) {
            expect_region_is(tiny, 0, 0, tiny->w - 1, tiny->h - 1,
                             config()->bar_bg[0], config()->bar_bg[1],
                             config()->bar_bg[2], 255,
                             "a window shorter than the bar is not filled with the bar colour");
        } else {
            expect_region_is(tiny, 0, 0, tiny->w - 1, band - 1,
                             config()->display_bg[0], config()->display_bg[1],
                             config()->display_bg[2], 255,
                             "the media area of the tiny window is not the display background");
        }
        frame_free(tiny);
    }

    HWND btn = ui_bar_control("fullscreen");
    expect(!test_control_shown(btn),
          "a control that cannot fit inside a %d-row band is still shown", band);

    /* ---- a window far larger than the monitor ---------------------------- */
    window_set_size(3000, 3000);
    input_pump();
    window_get_client_size(&cw, &ch);
    expect(cw >= 1 && ch >= 1, "the oversized request gave a %dx%d client area", cw, ch);

    render_buffer_size(&bw, &bh);
    expect(bw == cw && bh == ch,
           "the composite buffers are %dx%d for the oversized %dx%d client area",
           bw, bh, cw, ch);

    Frame* big = frame_capture();
    expect(big != NULL, "capturing the oversized window failed: %s", util_last_error());
    if (big) {
        int big_band = ui_bar_band_top(big->h);
        expect(big_band > 0, "the oversized window has no control-bar band");
        expect_region_is(big, 0, 0, big->w - 1, big_band - 1,
                         config()->display_bg[0], config()->display_bg[1],
                         config()->display_bg[2], 255,
                         "the oversized media area is not the display background");
        expect_region_is(big, 0, big_band, big->w - 1, big->h - 1,
                         config()->bar_bg[0], config()->bar_bg[1],
                         config()->bar_bg[2], 255,
                         "the oversized window has no control bar at its bottom");
        frame_free(big);
    }

    /* The buffers are heap allocated, so a size no window can have is still
       composable: render_resize() does not cap it. */
    render_resize(3000, 3000);
    render_stage();
    render_commit();
    render_buffer_size(&bw, &bh);
    expect(bw == 3000 && bh == 3000, "render_resize(3000,3000) produced %dx%d buffers",
           bw, bh);

    ui_invalidate();   /* back to the real client size */
    test_close_scene(NULL);
}

/* --------------------------------------------------------------- T2.8 */

/* The three control-bar visibility modes, and the media kind the
   "video+animation" mode keys on. */
static void t2_8_bar_visibility_modes(void)
{
    config_reset();

    Frame* f = test_open_scene(400, 300);
    if (!f) { test_close_scene(NULL); return; }

    expect(config_set("control-bar-visibility", "never") == 1,
           "the visibility mode could not be set to never");
    ui_invalidate();
    expect(ui_bar_height() == 0, "'never' leaves a bar height of %d", ui_bar_height());

    Frame* none = frame_capture();
    if (none) {
        expect_region_is(none, 0, 0, none->w - 1, none->h - 1,
                         config()->display_bg[0], config()->display_bg[1],
                         config()->display_bg[2], 255,
                         "'never' still paints a control-bar band");
        frame_free(none);
    }
    HWND btn = ui_bar_control("fullscreen");
    expect(!test_control_shown(btn), "'never' leaves the bar controls shown");

    frame_free(f);

    config_set("control-bar-visibility", "always");
    ui_invalidate();
    expect(ui_bar_height() == dpi_scale(config()->bar_height, window_dpi()),
           "'always' hides the bar even though nothing else asks for it");

    Frame* yes = frame_capture();
    if (yes) {
        int band = ui_bar_band_top(yes->h);
        expect(band > 0, "'always' paints no control-bar band");
        expect_region_is(yes, 0, band, yes->w - 1, yes->h - 1,
                         config()->bar_bg[0], config()->bar_bg[1],
                         config()->bar_bg[2], 255,
                         "'always' does not paint the control bar");
        expect(test_control_shown(btn), "'always' leaves its control hidden");
        frame_free(yes);
    }

    /* "video+animation": a still/text media hides the bar, an animated one
       shows it. The loader sets these flags from Phase 5 on. */
    config_set("control-bar-visibility", "video+animation");
    ui_bar_media_loaded(1);
    ui_bar_media_animated(0);
    ui_invalidate();
    expect(ui_bar_height() == 0, "a still image still gets a control bar");

    ui_bar_media_animated(1);
    ui_invalidate();
    expect(ui_bar_height() > 0, "an animation has no control bar");

    ui_bar_media_loaded(0);
    ui_bar_media_animated(0);

    test_close_scene(NULL);
}

/* --------------------------------------------------------------- T2.9 */

/* The status text belongs to the media area, not to the bar: it is painted when
   the bar is there, when the bar is switched off, and in fullscreen - and
   nowhere when there is no status text. */
static void t2_9_status_text_in_media_area(void)
{
    config_reset();
    const int dr = 0x10, dg = 0x20, db = 0x30;
    expect(config_set_colour("display-background", dr, dg, db) == 1,
           "the display background could not be set");
    expect(config_set_colour("bar-background", 0xF0, 0xAB, 0x11) == 1,
           "the control bar colour could not be set");
    expect(config_set_colour("text-color", 0xFF, 0xFF, 0xFF) == 1,
           "the text colour could not be set");

    window_set_size(600, 400);
    render_set_status_text("no media loaded");
    ui_invalidate();
    input_pump();

    Frame* f = frame_capture();
    if (!f) { test_close_scene(NULL); return; }

    int band_top = ui_bar_band_top(f->h);
    expect(band_top > 0, "the control bar is not painted in a 600x400 window");

    int left = 0, right = 0;
    int ink = test_ink_extent(f, 0, band_top, &left, &right);
    expect(ink > 0, "the status text is missing from the media area (rows 0..%d)",
           band_top - 1);
    /* Centred horizontally in the media area. */
    if (ink > 0)
        expect((left + right) / 2 >= f->w / 2 - 3 && (left + right) / 2 <= f->w / 2 + 3,
               "the status text is not centred: it spans columns %d..%d of %d",
               left, right, f->w);
    expect_region_is(f, 0, band_top, f->w - 1, f->h - 1,
                     config()->bar_bg[0], config()->bar_bg[1], config()->bar_bg[2], 255,
                     "the status text spilled into the control-bar band");
    frame_free(f);

    /* With no bar at all the media area is the whole client area. */
    config_set("control-bar-visibility", "never");
    ui_invalidate();
    input_pump();
    f = frame_capture();
    if (f) {
        expect(ui_bar_band_top(f->h) < 0, "'never' still reserves a control-bar band");
        ink = test_ink_extent(f, 0, f->h, &left, &right);
        expect(ink > 0, "the status text vanishes when the control bar is hidden");
        if (ink > 0)
            expect((left + right) / 2 >= f->w / 2 - 3 && (left + right) / 2 <= f->w / 2 + 3,
                   "the status text is not centred without a bar: columns %d..%d of %d",
                   left, right, f->w);
        frame_free(f);
    }

    /* Fullscreen: the bar is gone, so the text fills the whole client area. */
    config_reset();
    config_set_colour("display-background", dr, dg, db);
    window_set_fullscreen(1);
    input_pump();
    f = frame_capture();
    if (f) {
        expect(ui_bar_band_top(f->h) < 0, "fullscreen still paints a control-bar band");
        /* Scan only the middle rows: the text is centred vertically. */
        int mid = f->h / 2;
        ink = test_ink_extent(f, mid / 2, mid + f->h / 2, &left, &right);
        expect(ink > 0, "the status text is not painted in fullscreen");
        frame_free(f);
    }
    window_set_fullscreen(0);
    input_pump();

    /* Nothing is painted when there is no status text. */
    render_set_status_text(NULL);
    ui_invalidate();
    input_pump();
    f = frame_capture();
    if (f) {
        band_top = ui_bar_band_top(f->h);
        expect(band_top > 0, "the control bar disappeared after leaving fullscreen");
        expect(test_ink_extent(f, 0, band_top, &left, &right) == 0,
               "rows of the media area are painted with no status text set");
        frame_free(f);
    }

    test_close_scene(NULL);
}

/* --------------------------------------------------------------- T2.10 */

/* Fullscreen turns the bar's master switch off for the duration; leaving it
   must restore what was there before, not latch the bar off permanently. */
static void t2_10_fullscreen_restores_master(void)
{
    config_reset();
    config_set("control-bar-visibility", "video+animation");

    /* A still image: the media rule hides the bar, the master switch is on. */
    ui_bar_media_loaded(1);
    ui_bar_media_animated(0);
    window_set_size(600, 400);
    ui_invalidate();
    input_pump();
    expect(ui_bar_is_visible() == 0, "a still image shows the control bar");
    expect(ui_bar_master_visible() == 1, "the bar master switch is already off");

    window_set_fullscreen(1);
    input_pump();
    expect(ui_bar_master_visible() == 0, "fullscreen did not switch the bar off");

    window_set_fullscreen(0);
    input_pump();

    expect(ui_bar_master_visible() == 1,
           "leaving fullscreen left the bar master switch off: the bar can never return");

    /* The bar is available again as soon as the media rule allows it. */
    ui_bar_media_animated(1);
    ui_invalidate();
    expect(ui_bar_is_visible() == 1, "the bar cannot come back after fullscreen");
    HWND btn = ui_bar_control("fullscreen");
    expect(test_control_shown(btn), "the bar is visible but its control is hidden");

    ui_bar_media_loaded(0);
    ui_bar_media_animated(0);
    test_close_scene(NULL);
}

/* --------------------------------------------------------------- T2.11 */

/* Controls of a closed window are gone: their ids survive, but a click on them
   must fail rather than fire a command against a destroyed HWND. */
static void t2_11_closed_window_controls(void)
{
    config_reset();
    window_set_size(400, 300);
    ui_invalidate();
    input_pump();

    expect(ui_click_button("fullscreen") == 1, "clicking the fullscreen control was refused");
    expect(window_is_fullscreen() == 1, "the fullscreen click did not enter fullscreen");
    window_set_fullscreen(0);
    input_pump();

    window_close();
    input_pump();

    expect(ui_bar_control("fullscreen") == NULL,
           "the handle of a control whose window is closed is still around");
    expect(ui_control_by_id("fullscreen") == NULL,
           "the registry still holds a handle for a control whose window is closed");
    expect(ui_click_button("fullscreen") == 0,
           "clicking a control of a closed window reported success");
    expect(window_is_fullscreen() == 0, "a stale control brought the window fullscreen");

    expect(window_create() == 1, "the window could not be recreated: %s", util_last_error());
    input_pump();

    HWND btn = ui_bar_control("fullscreen");
    expect(btn != NULL && IsWindow(btn), "the recreated window has no fullscreen control");
    expect(ui_click_button("fullscreen") == 1, "the recreated control cannot be clicked");
    expect(window_is_fullscreen() == 1, "the recreated control did not enter fullscreen");
    window_set_fullscreen(0);
    input_pump();

    test_close_scene(NULL);
}

/* --------------------------------------------------------------- T2.16 */

/* WM_DPICHANGED hands the app a rect for the new monitor. Applying it keeps the
   composite buffers and the capture in step with the client area. */
static void t2_16_dpi_change_refits(void)
{
    config_reset();
    window_set_size(600, 400);
    ui_invalidate();
    input_pump();

    RECT outer;
    GetWindowRect(window_handle(), &outer);
    int w = outer.right - outer.left, h = outer.bottom - outer.top;
    RECT suggested = { outer.left + 37, outer.top + 21,
                       outer.left + 37 + w - 60, outer.top + 21 + h - 40 };

    SendMessageW(window_handle(), WM_DPICHANGED,
                 (WPARAM)GetDpiForWindow(window_handle()), (LPARAM)&suggested);
    input_pump();

    RECT now;
    GetWindowRect(window_handle(), &now);
    expect(now.left == suggested.left && now.top == suggested.top &&
           now.right == suggested.right && now.bottom == suggested.bottom,
           "WM_DPICHANGED was ignored: the window sits at (%d,%d)-(%d,%d), "
           "the suggested rect is (%d,%d)-(%d,%d)",
           now.left, now.top, now.right, now.bottom,
           suggested.left, suggested.top, suggested.right, suggested.bottom);

    int cw = 0, ch = 0, bw = 0, bh = 0;
    window_get_client_size(&cw, &ch);
    render_buffer_size(&bw, &bh);
    expect(bw == cw && bh == ch,
           "after the DPI change the buffers are %dx%d for a %dx%d client area",
           bw, bh, cw, ch);

    Frame* f = frame_capture();
    if (f) {
        expect(f->w == cw && f->h == ch, "the capture is %dx%d for a %dx%d client area",
               f->w, f->h, cw, ch);
        int band_top = ui_bar_band_top(f->h);
        expect(band_top > 0, "the control bar disappeared after the DPI change");
        expect_region_is(f, 0, band_top, f->w - 1, f->h - 1,
                         config()->bar_bg[0], config()->bar_bg[1], config()->bar_bg[2], 255,
                         "the band does not fill the bottom of the window after the DPI change");
        frame_free(f);
    }

    test_close_scene(NULL);
}

void register_phase2_tests(void)
{
    test_register("T2.1", "client area is exactly the requested size",  t2_1_client_size);
    test_register("T2.2", "display background fills the media area",    t2_2_background_colour);
    test_register("T2.3", "redraws are flicker-free and atomic",        t2_3_no_flicker);
    test_register("T2.4", "fullscreen hides the control bar",           t2_4_fullscreen_hides_bar);
    test_register("T2.5", "UI geometry scales with the window DPI",     t2_5_dpi_scaling);
    test_register("T2.6", "a resize triggers exactly one render pass",  t2_6_resize_reactivity);
    test_register("T2.7", "1x1 and 3000x3000 windows behave",           t2_7_degenerate_sizes);
    test_register("T2.8", "control-bar visibility modes",               t2_8_bar_visibility_modes);
    test_register("T2.9", "status text is painted in the media area",   t2_9_status_text_in_media_area);
    test_register("T2.10", "fullscreen does not kill the bar switch",   t2_10_fullscreen_restores_master);
    test_register("T2.11", "closed-window controls are not clickable",  t2_11_closed_window_controls);
    test_register("T2.16", "a DPI change re-fits the window and buffers", t2_16_dpi_change_refits);

    /* The control-bar half of the phase registers its own tests (T2.12-T2.15). */
    register_phase2_bar_tests();
}
