#include "../definc.h"
//

#include "test_phase5_asyncload.h"
#include "test_core.h"
#include "fixtures.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../loaderthread.h"
#include "../media.h"
#include "../media_overlay.h"
#include "../image.h"
#include "../vieworder.h"
#include "../window.h"
#include "../render.h"
#include "../ui_bar.h"
#include "../input.h"
#include "../config.h"
#include "../util.h"

/* Phase 5 - decoding happens on the loader thread. Nothing here sleeps or reads
 * wall-clock time: a test waits for the loader's own state (preview handed over,
 * overlay armed, decode terminal, loader idle) and reads the screen at that
 * instant. The fixtures chosen for the "still running" assertions - the 48 MB
 * PPM and the 4 MP JPEG - take far longer than a composite pass, so the state a
 * test asserts cannot change while it is looking at the screen. */

/* ---------------------------------------------------------------- helpers */

/* The word for a loader's state, for failure messages. */
static const char* loader_state(LoaderThread* loader)
{
    switch (test_loader_status(loader)) {
        case LOADER_RUNNING: return "running";
        case LOADER_LOADED:  return "loaded";
        case LOADER_FAILED:  return "failed";
        default:             return "pending";
    }
}

/* Nothing on screen and no pipeline left: a decode running in an earlier test
 * can never reach an assertion of this one. */
static Frame* empty_scene(Window* win, int w, int h)
{
    render_clear_display(window_render(win));
    return test_open_scene(win, w, h);
}

/* The path of what is on screen, or an empty string when nothing is displayed. */
static const char* shown_path(Window* win)
{
    const char* p = media_current_path(render_media(window_render(win)));
    return p ? p : "";
}

/* Bottom edge of the display area: the client area beside the control bar. */
static int display_area_bottom(Window* win)
{
    BarAreas areas;
    test_client_areas(win, &areas);
    return areas.display.bottom;
}

/* Where the media on screen sits and which pixels it is drawn from. A preview
 * is displayed at the size of the media it stands for, so the view's rect and
 * the pixel buffer are not the same size. */
static void media_view_geometry(Window* win, MediaRect* r, int* sw, int* sh)
{
    Media* m = render_media(window_render(win));
    transform_rect(media_view(m), r);
    test_media_image_size(m, sw, sh);
}

/* The media pixel a screen point shows: destination cell d of a rect of
 * `displayed` cells covers the source span [d*S/D, (d+1)*S/D), sampled at the
 * centre of that span. */
static int media_index_at(int screen, int rect0, int displayed, int source)
{
    long long d = (long long)screen - (long long)rect0;
    if (d < 0)             d = 0;
    if (d >= displayed)    d = displayed - 1;
    return (int)((2 * d + 1) * (long long)source / (2 * (long long)displayed));
}

/* The media's pixels as they appear on screen: the four corners of the display
 * rect, and its centre when `centre` is set. `block` > 0 means the fixture's
 * colour is a function of the macroblock coordinate (JPEG). The view's rect is
 * pane-local, and these tests show one media in the whole display area. */
static void expect_screen_matches(Window* win, const Frame* f, unsigned int seed, int block,
                                  int tolerance, int centre)
{
    MediaRect r;
    int sw = 0, sh = 0;
    int xs[4], ys[4];

    expect(media_has_pixels(render_media(window_render(win))), "there is no media on screen to compare against");
    if (!media_has_pixels(render_media(window_render(win)))) return;

    media_view_geometry(win, &r, &sw, &sh);
    int rx0, ry0, rx1, ry1;
    test_media_display_rect(render_media(window_render(win)), &rx0, &ry0, &rx1, &ry1);
    xs[0] = rx0;     ys[0] = ry0;
    xs[1] = rx1 - 1; ys[1] = ry0;
    xs[2] = rx0;     ys[2] = ry1 - 1;
    xs[3] = rx1 - 1; ys[3] = ry1 - 1;

    for (int i = 0; i < 4; ++i) {
        int ix = media_index_at(xs[i], r.x0, r.dw, sw);
        int iy = media_index_at(ys[i], r.y0, r.dh, sh);
        int ex = ix, ey = iy;

        if (block > 1) { ex = ix / block; ey = iy / block; }
        pixel_bgra want = fixture_expected_pixel(seed, ex, ey);

        expect_region_close(f, xs[i], ys[i], xs[i], ys[i], want, tolerance,
                            "screen pixel (%d,%d), media pixel (%d,%d)",
                            xs[i], ys[i], ix, iy);
    }

    if (centre) {
        int sx = (rx0 + rx1) / 2, sy = (ry0 + ry1) / 2;
        int ix = media_index_at(sx, r.x0, r.dw, sw);
        int iy = media_index_at(sy, r.y0, r.dh, sh);
        int ex = ix, ey = iy;

        if (block > 1) { ex = ix / block; ey = iy / block; }
        pixel_bgra want = fixture_expected_pixel(seed, ex, ey);

        expect_region_close(f, sx, sy, sx, sy, want, tolerance,
                            "screen pixel (%d,%d), media pixel (%d,%d)",
                            sx, sy, ix, iy);
    }
}

/* Ink in rows 0..y1-1 (pixels that differ from the display background): the
 * bounding box it spans. */
static int ink_box(const Frame* f, int y1, int* left, int* top, int* right, int* bottom)
{
    const Config* cfg = app_config(test_app());
    int count = 0;

    *left = f->w; *top = f->h; *right = -1; *bottom = -1;
    if (y1 > f->h) y1 = f->h;
    if (y1 <= 0) return 0;

    for (int y = 0; y < y1; ++y) {
        for (int x = 0; x < f->w; ++x) {
            pixel_bgra px = test_frame_px(f, x, y);
            if (pixel_bgra_ascolor(px) == cfg->display_bg)
                continue;
            ++count;
            if (x < *left)   *left   = x;
            if (y < *top)    *top    = y;
            if (x > *right)  *right  = x;
            if (y > *bottom) *bottom = y;
        }
    }
    return count;
}

/* The glyph box "Loading..." occupies when centred in a `area_h` tall display area
 * of width `area_w`. Returns 0 when the font cannot be measured. */
static bool overlay_text_box(Window* win, int area_w, int area_h, int* x, int* y, int* w, int* h)
{
    static const wchar_t text[] = L"Loading...";
    SIZE ext;
    HDC dc = CreateCompatibleDC(NULL);

    *x = 0; *y = 0; *w = 0; *h = 0;
    if (!dc) return false;
    gle_warnif(SelectObject(dc, render_text_font(window_render(win))) == HGDI_ERROR);
    if (!GetTextExtentPoint32W(dc, text, (int)wcslen(text), &ext)) { gle_warnif(!DeleteDC(dc)); return false; }
    gle_warnif(!DeleteDC(dc));

    *w = ext.cx;
    *h = ext.cy;
    *x = (area_w - ext.cx) / 2;
    *y = (area_h - ext.cy) / 2;
    return true;
}

/* The box and the count of the area's pixels within `tol` units of an RGB
 * colour. A fixture's own colours never reach the overlay's ink: every channel
 * of every fixture pixel is 16 or more. */
static int colour_box(const Frame* f, int area_w, int area_h, color_bgr colour,
                      int tol, int* left, int* top, int* right, int* bottom)
{
    int count = 0;
    *left = area_w; *top = area_h; *right = -1; *bottom = -1;

    for (int y = 0; y < area_h; ++y) {
        for (int x = 0; x < area_w; ++x) {
            pixel_bgra px = test_frame_px(f, x, y);
            if (test_colours_close(pixel_bgra_ascolor(px), colour, tol)) {
                ++count;
                if (x < *left)  *left  = x;
                if (y < *top)   *top   = y;
                if (x > *right) *right = x;
                if (y > *bottom) *bottom = y;
            }
        }
    }
    return count;
}

/* T5.1 thumbnail_first: a JPEG that carries an EXIF thumbnail shows that
 * thumbnail while its picture is still being decoded. */
static void t5_1_thumbnail_first(Window* win)
{
    require_fixture_exif_preview_jpg();
    Config* cfg = window_config(win);
    char* path = fixture_path("exif_preview.jpg");
    Frame* scene = empty_scene(win, 800, 600);
    int w = 0, h = 0;

    /* The held decode sits long enough for the overlay mark to pass; this test
     * is about the preview, not the loading text. */
    expect(test_config_set_int(cfg, "loading-overlay-ms", 100000),
           "the overlay delay cannot be raised");

    test_loader_hold_upcoming(true);
    render_show(window_render(win), path);
    LoaderThread* loader = media_loader(render_media(window_render(win)));
    expect(loader != NULL, "no pipeline for exif_preview.jpg: %s", util_last_error());
    if (!loader) { test_frame_free(scene); free(path); return; }

    /* The embedded strip is handed over while the header is read; the decode is
     * stepped through that pass and stops at its next boundary. */
    int units = 0;
    while (!test_loader_preview(loader) && test_loader_step(loader)) ++units;
    expect(test_loader_preview(loader),
           "the embedded strip never arrived: the decode came to rest after %d units of work", units);
    expect(test_loader_status(loader) == LOADER_RUNNING,
           "the preview arrived when the decode was already %s", loader_state(loader));

    ui_invalidate(window_render(win));
    Frame* f = test_frame_capture(win, window_render(win));

    test_media_image_size(render_media(window_render(win)), &w, &h);
    expect(w == 32 && h == 32, "the screen holds %dx%d pixels; the embedded preview is 32x32", w, h);
    expect(test_media_displayed_is_preview(render_media(window_render(win))), "the preview is not recorded as a preview");
    expect(strcmp(shown_path(win), path) == 0,
           "the preview belongs to %s", shown_path(win));
    /* The preview stands for the 1200x900 picture it previews: it covers the whole
     * display area, its pixels sampled up. */
    int area_w, area_h;
    window_get_client_size(win, &area_w, &area_h);
    area_h = display_area_bottom(win);
    int left, top, right, bottom;
    ink_box(f, area_h, &left, &top, &right, &bottom);
    expect_region_ink(f, 0, 0, area_w - 1, area_h - 1,
                      color_bgr_aspixel(app_config(test_app())->display_bg, 255),
                      area_w * area_h, "the preview does not cover the display area");
    expect(left == 0 && top == 0 && right == area_w - 1 && bottom == area_h - 1,
           "the ink spans %d..%d x %d..%d of the %dx%d display area",
           left, right, top, bottom, area_w, area_h);
    if (test_failure_count())
        test_failure_image(f, 0, 0, area_w - 1, area_h - 1, left, top);

    int rx0, ry0, rx1, ry1;
    test_media_display_rect(render_media(window_render(win)), &rx0, &ry0, &rx1, &ry1);
    expect(rx1 - rx0 == area_w && ry1 - ry0 == area_h,
           "the 32x32 preview covers %dx%d; the 1200x900 picture clipped to the "
           "area covers %dx%d", rx1 - rx0, ry1 - ry0, area_w, area_h);
    expect_screen_matches(win, f, 9, 8, 1, 0);

    /* The full picture replaces the preview: same file, own pixels. */
    test_frame_free(f);
    test_loader_release(loader);
    expect(test_loader_wait_terminal(loader, 4000), "the held decode never finished");
    expect(test_loader_status(loader) == LOADER_LOADED, "the decode ended %s",
           loader_state(loader));
    ui_invalidate(window_render(win));
    f = test_frame_capture(win, window_render(win));

    test_media_image_size(render_media(window_render(win)), &w, &h);
    expect(w == 1200 && h == 900, "the promoted media is %dx%d, the file is 1200x900", w, h);
    expect(!test_media_displayed_is_preview(render_media(window_render(win))), "the full media is still flagged as a preview");
    expect_screen_matches(win, f, 4, 8, 1, 1);

    test_frame_free(f);
    test_frame_free(scene);
    free(path);
}

/* T5.2 loading_overlay: with the overlay delay set to 0 ms the "Loading..." text
 * is drawn in the display area of any decode still in flight; once the media is on
 * screen the overlay is gone. The delay is set to 0 so the test does not depend
 * on how fast the fixture decodes. */
static void t5_2_loading_overlay(Window* win)
{
    require_fixture_media1200x600_ppm();
    Config* cfg = window_config(win);
    expect(test_config_set_int(cfg, "loading-overlay-ms", 0),
           "the overlay delay cannot be set to 0");

    char* path = fixture_path("media1200x600.ppm");
    Frame* scene = empty_scene(win, 800, 600);
    int area = display_area_bottom(win);

    /* Held at its first unit of work: the decode stays in flight while the
     * overlay is read off the screen. */
    test_loader_hold_upcoming(true);

    render_show(window_render(win), path);
    LoaderThread* loader = media_loader(render_media(window_render(win)));
    expect(loader != NULL, "no pipeline for media1200x600.ppm: %s", util_last_error());
    expect(test_loader_wait_overlay(loader, 2000),
           "the decode never armed the overlay with a 0 ms delay");
    expect(test_loader_status(loader) == LOADER_RUNNING,
           "the decode is %s, so there is nothing in flight to overlay", loader_state(loader));
    expect(!media_has_pixels(render_media(window_render(win))), "the media's pixels arrived before the overlay armed");

    ui_invalidate(window_render(win));
    Frame* f = test_frame_capture(win, window_render(win));

    int tx, ty, tw, th;
    expect(overlay_text_box(win, f->w, area, &tx, &ty, &tw, &th), "the overlay text cannot be measured");

    int left, top, right, bottom;
    ink_box(f, area, &left, &top, &right, &bottom);
    expect_region_has_ink(f, 0, 0, f->w - 1, area - 1, 1,
                          "no overlay was drawn: the display area is empty");
    /* The shadow sits one pixel down and right of the glyphs, so the ink may
     * reach one column and one row past the text box. */
    expect(left >= tx - 1 && right <= tx + tw + 1,
           "the overlay ink spans columns %d..%d; the text box is %d..%d",
           left, right, tx, tx + tw - 1);
    expect(top >= ty - 1 && bottom <= ty + th + 1,
           "the overlay ink spans rows %d..%d; the text box is %d..%d",
           top, bottom, ty, ty + th - 1);
    if (test_failure_count())
        test_failure_image(f, 0, 0, f->w - 1, area - 1, left, top);
    expect(right - left + 1 >= tw / 2, "the ink is %d px wide, too narrow for \"%s\"",
           right - left + 1, "Loading...");
    if (test_failure_count())
        test_failure_image(f, 0, 0, f->w - 1, area - 1, left, top);

    /* The ink is the text colour: glyph interiors carry it untouched by the
     * antialiasing of the edges. */
    expect_region_colour_count(f, tx - 1, ty - 1, tx + tw + 1, ty + th + 1,
                               color_bgr_aspixel(cfg->text_fg, 255), 8, 1, 1000000,
                               "the overlay ink is not the configured text colour");
    test_frame_free(f);

    test_loader_release(loader);
    expect(test_loader_wait_terminal(loader, 4000), "the 1200x600 decode never finished");
    expect(test_loader_status(loader) == LOADER_LOADED, "the 1200x600 decode ended %s",
           loader_state(loader));
    expect(!loader_overlay_armed(loader), "the overlay is still armed once the media is loaded");
    expect(!test_media_loading(render_media(window_render(win))), "the media is still reported as loading");

    ui_invalidate(window_render(win));
    f = test_frame_capture(win, window_render(win));
    ink_box(f, area, &left, &top, &right, &bottom);
    expect(left == 0 && right == f->w - 1 && top == 0 && bottom == area - 1,
           "the media does not fill the display area: ink spans %d..%d, %d..%d",
           left, right, top, bottom);
    if (test_failure_count())
        test_failure_image(f, 0, 0, f->w - 1, area - 1, left, top);
    /* Where the overlay sat, the media's own pixels are now visible. */
    expect_screen_matches(win, f, 9, 0, 0, 1);
    test_frame_free(f);

    test_loader_hold_upcoming(false);
    test_frame_free(scene);
    free(path);
}

/* T5.3 no_overlay_for_fast: a small file decoded within the default overlay
 * delay never arms the overlay, and nothing but the media itself is drawn. */
static void t5_3_no_overlay_for_fast(Window* win)
{
    require_fixture_seed16_png();
    char* path = fixture_path("seed16.png");
    Frame* scene = empty_scene(win, 800, 600);
    int area = display_area_bottom(win);

    render_show(window_render(win), path);
    LoaderThread* loader = media_loader(render_media(window_render(win)));
    expect(loader != NULL, "no pipeline for seed16.png: %s", util_last_error());
    expect(test_loader_wait_terminal(loader, 2000), "the 16x16 decode never finished");
    expect(test_loader_status(loader) == LOADER_LOADED, "the 16x16 decode ended %s",
           loader_state(loader));
    expect(!loader_overlay_armed(loader), "the 16x16 decode armed the overlay");
    expect(!test_loader_preview(loader), "the PNG carries no preview stage");

    ui_invalidate(window_render(win));
    Frame* f = test_frame_capture(win, window_render(win));

    int left, top, right, bottom;
    ink_box(f, area, &left, &top, &right, &bottom);
    expect_region_ink(f, 0, 0, f->w - 1, area - 1,
                      color_bgr_aspixel(app_config(test_app())->display_bg, 255),
                      16 * 16, "the 16x16 media paints fewer than 256 pixels");
    expect(right - left + 1 == 16 && bottom - top + 1 == 16,
           "the ink spans %dx%d, wider than the media itself", right - left + 1, bottom - top + 1);
    if (test_failure_count())
        test_failure_image(f, 0, 0, f->w - 1, area - 1, left, top);
    expect_screen_matches(win, f, 11, 0, 0, 1);

    test_frame_free(f);
    test_frame_free(scene);
    free(path);
}

/* T5.4 previous_stays: while a new file decodes, the media already on screen is
 * untouched. */
static void t5_4_previous_stays(Window* win)
{
    require_fixture_media1200x600_ppm();
    require_fixture_seed64_png();
    char* shown  = fixture_path("seed64.png");
    char* coming = fixture_path("media1200x600.ppm");
    Frame* scene = empty_scene(win, 800, 600);

    render_show(window_render(win), shown);
    expect(render_media(window_render(win)) != NULL, "no pipeline for seed64.png: %s", util_last_error());
    expect(test_media_wait_loaded(render_media(window_render(win)), 2000), "seed64.png never finished loading");
    ui_invalidate(window_render(win));
    Frame* f = test_frame_capture(win, window_render(win));
    expect_screen_matches(win, f, 7, 0, 0, 0);
    test_frame_free(f);

    test_loader_hold_upcoming(true);   /* the incoming decode is held in flight */
    render_show(window_render(win), coming);
    LoaderThread* second = media_loader(split_side_a(render_split(window_render(win))));
    expect(second != NULL, "the navigation produced no pipeline for the incoming media: %s", util_last_error());
    expect(test_loader_wait_sitting(second, 2000), "the held decode never stopped at a unit of work");
    expect(test_loader_status(second) == LOADER_RUNNING,
           "the incoming media is %s before the screen is composited", loader_state(second));
    expect(test_loader_pending_stages(second) == 0, "the incoming media published a stage while held");

    ui_invalidate(window_render(win));
    f = test_frame_capture(win, window_render(win));

    int w = 0, h = 0;
    test_media_image_size(render_media(window_render(win)), &w, &h);
    expect(w == 64 && h == 64, "the screen switched to %dx%d while the incoming media was decoding", w, h);
    expect(strcmp(shown_path(win), shown) == 0,
           "the current path changed to %s before its decode finished", shown_path(win));
    expect(media_has_pixels(render_media(window_render(win))) && !media_error_text(render_media(window_render(win)))[0],
           "the previous media was replaced by an error");
    expect_screen_matches(win, f, 7, 0, 0, 0);
    test_frame_free(f);

    test_loader_release(second);
    expect(test_loader_wait_terminal(second, 4000), "the incoming media never finished");
    expect(test_loader_status(second) == LOADER_LOADED, "the incoming media ended %s", loader_state(second));
    ui_invalidate(window_render(win));
    f = test_frame_capture(win, window_render(win));
    test_media_image_size(render_media(window_render(win)), &w, &h);
    expect(w == 1200 && h == 600, "the promoted media is %dx%d, the file is 1200x600", w, h);
    expect(strcmp(shown_path(win), coming) == 0, "the screen still shows %s", shown_path(win));

    test_frame_free(f);
    test_frame_free(scene);
    free(shown);
    free(coming);
}

/* T5.5 cancel_on_navigate: navigating while a decode is in flight abandons it
 * and loads the neighbour instead. */
static void t5_5_cancel_on_navigate(Window* win)
{
    require_fixture_media1200x600_ppm();
    require_fixture_seed64_png();
    char* a = fixture_path("media1200x600.ppm");
    char* b = fixture_path("seed64.png");
    const char* order[2] = { a, b };
    Frame* scene = empty_scene(win, 800, 600);

    test_loader_hold_upcoming(true);

    vo_seed(window_view_order(win), order, 2, a);
    expect(vo_current_path(window_view_order(win)) && strcmp(vo_current_path(window_view_order(win)), a) == 0,
           "the view order starts at %s", vo_current_path(window_view_order(win)));

    render_show(window_render(win), a);
    LoaderThread* first = media_loader(split_side_a(render_split(window_render(win))));
    expect(first != NULL, "no pipeline for the held media: %s", util_last_error());
    expect(test_loader_held(first), "the held decode never stopped at a unit of work");
    long long buffers = test_image_live_buffers();

    test_loader_hold_upcoming(false);
    test_ui_send_key(win, VK_RIGHT);

    /* Navigation replaced the pipeline: the held decode is gone with it, and the
     * neighbour's pipeline is what the screen shows. */
    LoaderThread* second = media_loader(split_side_a(render_split(window_render(win))));
    expect(second != NULL && strcmp(split_side_a_path(render_split(window_render(win))), b) == 0,
           "navigation produced no pipeline for the neighbour");
    expect(test_media_wait_loaded(render_media(window_render(win)), 2000), "the neighbour never finished loading");
    expect(test_loader_status(second) == LOADER_LOADED, "the neighbour is %s", loader_state(second));

    /* The repaint harvests the neighbour's stage; the abandoned decode produced
     * no stage and left no pixels behind. */
    ui_invalidate(window_render(win));
    Frame* f = test_frame_capture(win, window_render(win));
    expect(test_loader_pending_stages(second) == 0, "%d stages are still queued",
           test_loader_pending_stages(second));

    int w = 0, h = 0;
    test_media_image_size(render_media(window_render(win)), &w, &h);
    expect(w == 64 && h == 64, "the screen shows %dx%d; the neighbour is 64x64", w, h);
    expect(strcmp(shown_path(win), b) == 0, "the screen shows %s", shown_path(win));
    expect(!test_media_displayed_is_preview(render_media(window_render(win))), "the neighbour is flagged as a preview");
    expect_screen_matches(win, f, 7, 0, 0, 1);

    expect(test_image_live_buffers() == buffers + 1,
           "%d pixel buffers are live; the abandoned decode produced none",
           (int)test_image_live_buffers());

    test_frame_free(f);
    test_frame_free(scene);
    free(a);
    free(b);
}

/* T5.6 zoom_survives_promotion: the promoted media keeps the on-screen centre of
 * the preview it replaces, so a zoom/pan anchor carried across the promotion
 * still points at the same place. */
static void t5_6_zoom_survives_promotion(Window* win)
{
    require_fixture_exif_preview_jpg();
    char* path = fixture_path("exif_preview.jpg");
    Frame* scene = empty_scene(win, 800, 600);
    int ax0, ay0, ax1, ay1, bx0, by0, bx1, by1;

    test_loader_hold_upcoming(true);
    render_show(window_render(win), path);
    LoaderThread* loader = media_loader(render_media(window_render(win)));
    expect(loader != NULL, "no pipeline for exif_preview.jpg: %s", util_last_error());
    int units = 0;
    while (!test_loader_preview(loader) && test_loader_step(loader)) ++units;
    expect(test_loader_preview(loader),
           "the embedded strip never arrived: the decode came to rest after %d units of work", units);
    ui_invalidate(window_render(win));

    test_media_display_rect(render_media(window_render(win)), &ax0, &ay0, &ax1, &ay1);
    int cx = (ax0 + ax1) / 2, cy = (ay0 + ay1) / 2;
    int half_w = (ax1 - ax0) / 2, half_h = (ay1 - ay0) / 2;

    test_loader_release(loader);
    expect(test_loader_wait_terminal(loader, 4000), "the held decode never finished");
    ui_invalidate(window_render(win));

    test_media_display_rect(render_media(window_render(win)), &bx0, &by0, &bx1, &by1);
    int cx2 = (bx0 + bx1) / 2, cy2 = (by0 + by1) / 2;

    expect(cx2 == cx && cy2 == cy,
           "the media centre moved from (%d,%d) to (%d,%d) when the preview was promoted",
           cx, cy, cx2, cy2);
    expect(bx1 - bx0 >= ax1 - ax0 && by1 - by0 >= ay1 - ay0,
           "the promoted media is smaller than the preview it replaced");
    expect(cx - half_w >= bx0 && cx + half_w <= bx1,
           "the preview's horizontal span %d..%d is not inside the media's %d..%d",
           cx - half_w, cx + half_w, bx0, bx1);
    expect(cy - half_h >= by0 && cy + half_h <= by1,
           "the preview's vertical span %d..%d is not inside the media's %d..%d",
           cy - half_h, cy + half_h, by0, by1);

    /* The same screen point carries the same image point before and after: the
     * centre of the media is the centre of the preview. */
    Frame* f = test_frame_capture(win, window_render(win));
    int rx0, ry0, rx1, ry1;
    test_media_display_rect(render_media(window_render(win)), &rx0, &ry0, &rx1, &ry1);
    expect(rx0 == bx0 && ry0 == by0 && rx1 == bx1 && ry1 == by1, "the display rect is not the media rect");

    test_frame_free(f);
    test_frame_free(scene);
    free(path);
}

/* T5.7 main_thread_never_blocks: bringing up a pipeline and repainting while its
 * decode is still running both come back without waiting for the decode. */
static void t5_7_main_thread_never_blocks(Window* win)
{
    require_fixture_media1200x600_ppm();
    char* path = fixture_path("media1200x600.ppm");
    Frame* scene = empty_scene(win, 800, 600);
    int c0, m0, b0;

    test_loader_hold_upcoming(true);

    c0 = test_render_composite_count(window_render(win));
    render_show(window_render(win), path);
    LoaderThread* loader = media_loader(split_side_a(render_split(window_render(win))));
    expect(loader != NULL, "no pipeline for the held media: %s", util_last_error());
    expect(test_loader_thread_id(loader) != GetCurrentThreadId(),
           "the decode runs on the UI thread (%lu)", (unsigned long)test_loader_thread_id(loader));

    /* render_show came back with the pipeline up and its decode not terminal: the
     * new unit was painted once. */
    int composited = test_render_composite_count(window_render(win)) - c0;
    expect(composited == 1, "bringing up a pipeline composited %d scenes", composited);
    expect(test_loader_status(loader) != LOADER_LOADED, "render_show returned a finished decode");

    /* The claimed worker wakes on its own schedule: the sitting event is what
     * proves the decode is in flight and stopped at a boundary. `held` alone is
     * set at loader creation and says nothing about that. */
    expect(test_loader_wait_sitting(loader, 4000),
           "the held decode never stopped at a unit of work");
    expect(test_loader_status(loader) == LOADER_RUNNING,
           "the decode is %s at its first boundary", loader_state(loader));

    c0 = test_render_composite_count(window_render(win));
    m0 = test_render_commit_count(window_render(win));
    b0 = test_render_blit_count(window_render(win));
    ui_invalidate(window_render(win));

    expect(test_render_composite_count(window_render(win)) == c0 + 1, "one repaint composed %d scenes",
           test_render_composite_count(window_render(win)) - c0);
    expect(test_render_commit_count(window_render(win)) == m0 + 1, "one repaint published %d scenes",
           test_render_commit_count(window_render(win)) - m0);
    expect(test_render_blit_count(window_render(win)) <= b0 + 1, "one repaint wrote the window %d times",
           test_render_blit_count(window_render(win)) - b0);
    expect(!test_render_pending(window_render(win)), "a composed scene was never committed");

    /* The repaint is back while the decode is still in flight, so it cannot have
     * waited for it. */
    expect(test_loader_status(loader) == LOADER_RUNNING,
           "the UI thread's repaint came back after the decode was %s", loader_state(loader));

    test_loader_release(loader);
    expect(test_loader_wait_terminal(loader, 4000), "the held decode never finished");
    expect(test_loader_status(loader) == LOADER_LOADED, "the held decode ended %s", loader_state(loader));

    ui_invalidate(window_render(win));
    Frame* f = test_frame_capture(win, window_render(win));
    expect_screen_matches(win, f, 9, 0, 0, 1);
    test_frame_free(f);

    test_frame_free(scene);
    free(path);
}

/* T5.8 loader_is_reentrant: 50 navigations in a row leave one loaded item and
 * no buffers behind. Every decode is held at its first unit of work, so no
 * request other than the newest can finish before navigation overtakes it:
 * exactly one decode reaches the screen. */
static void t5_8_loader_is_reentrant(Window* win)
{
    require_fixture_exif_preview_jpg();
    require_fixture_media1200x600_ppm();
    require_fixture_preview_psd();
    static const char* names[3] = { "exif_preview.jpg", "media1200x600.ppm", "preview.psd" };
    char* paths[61];
    const char* order[61];
    long long baseline;

    test_loader_hold_upcoming(true);

    paths[0] = fixture_path("media1200x600.ppm");
    order[0] = paths[0];
    for (int i = 1; i < 61; ++i) {
        paths[i] = fixture_path(names[i % 3]);
        order[i] = paths[i];
    }

    Frame* scene = empty_scene(win, 800, 600);
    vo_seed(window_view_order(win), order, 61, order[0]);

    render_show(window_render(win), order[0]);
    LoaderThread* loader = media_loader(split_side_a(render_split(window_render(win))));
    expect(loader != NULL, "no pipeline for the first item: %s", util_last_error());
    expect(test_loader_held(loader), "the first decode never stopped at a unit of work");

    baseline = test_image_live_buffers();

    for (int i = 0; i < 50; ++i) {
        test_ui_send_key(win, VK_RIGHT);
        expect(render_split(window_render(win)) != NULL, "navigation %d produced no pipeline", i);
    }

    /* Every navigation replaced the pipeline before its decode finished: only
     * the newest one is left, and only it can reach the screen. */
    expect(strcmp(split_side_a_path(render_split(window_render(win))), order[50]) == 0,
           "the pipeline on screen decodes %s, not %s",
           split_side_a_path(render_split(window_render(win))), order[50]);

    LoaderThread* last = media_loader(split_side_a(render_split(window_render(win))));
    test_loader_release(last);
    expect(test_loader_wait_terminal(last, 4000), "the newest decode never finished");
    expect(test_loader_status(last) == LOADER_LOADED, "the newest decode ended %s", loader_state(last));

    /* The newest item publishes its stages in order: the embedded preview first,
     * then the media. Each composite harvests one of them. */
    while (test_loader_pending_stages(last)) ui_invalidate(window_render(win));

    int w = 0, h = 0;
    test_media_image_size(render_media(window_render(win)), &w, &h);
    expect(w > 0 && h > 0, "nothing is on screen after 50 navigations");
    expect(strcmp(shown_path(win), order[50]) == 0,
           "the screen shows %s, the last navigation was %s", shown_path(win), order[50]);
    expect(!test_media_displayed_is_preview(render_media(window_render(win))), "the last item is still shown as a preview");
    expect(test_loader_pending_stages(last) == 0, "%d stages are still queued", test_loader_pending_stages(last));

    expect(test_image_live_buffers() == baseline + 1,
           "%d pixel buffers are live; the displayed item is one", (int)test_image_live_buffers());
    render_clear_display(window_render(win));
    ui_invalidate(window_render(win));
    expect(test_image_live_buffers() == baseline,
           "%d pixel buffers survived the abandoned decodes", (int)test_image_live_buffers());
    expect(test_image_live_bytes() == 0, "%zu bytes of pixels are still held", test_image_live_bytes());

    for (int i = 0; i < 61; ++i) free(paths[i]);
    test_frame_free(scene);
}

/* A PSD's flattened preview plane is handed over before its channel planes are
 * decoded: the preview is a real image, not a placeholder. */
static void t5_9_psd_preview_first(Window* win)
{
    require_fixture_preview_psd();
    char* path = fixture_path("preview.psd");
    Frame* scene = empty_scene(win, 800, 600);
    render_show(window_render(win), path);
    LoaderThread* loader = media_loader(render_media(window_render(win)));
    int w = 0, h = 0;

    expect(loader != NULL, "no pipeline for preview.psd: %s", util_last_error());
    expect(test_loader_wait_thumbnail(loader, 2000), "preview.psd handed over no embedded preview");
    expect(test_loader_status(loader) == LOADER_RUNNING,
           "the preview arrived when the decode was already %s", loader_state(loader));

    ui_invalidate(window_render(win));
    Frame* f = test_frame_capture(win, window_render(win));

    test_media_image_size(render_media(window_render(win)), &w, &h);
    expect(w == 1200 && h == 900, "the preview is %dx%d, the PSD's preview plane is 1200x900", w, h);
    expect(test_media_displayed_is_preview(render_media(window_render(win))), "the PSD preview is not recorded as a preview");
    /* Clipped to the display area: the whole area is covered by the preview. */
    int area = display_area_bottom(win);
    expect_region_has_ink(f, 0, 0, f->w - 1, area - 1, 1, "the PSD preview painted nothing");
    expect_screen_matches(win, f, 12, 0, 0, 1);

    test_frame_free(f);
    expect(test_loader_wait_terminal(loader, 3000), "preview.psd never finished loading");
    expect(test_loader_status(loader) == LOADER_LOADED, "preview.psd ended %s", loader_state(loader));
    ui_invalidate(window_render(win));
    f = test_frame_capture(win, window_render(win));
    test_media_image_size(render_media(window_render(win)), &w, &h);
    expect(w == 1200 && h == 900, "the full media is %dx%d, the file is 1200x900", w, h);
    expect(!test_media_displayed_is_preview(render_media(window_render(win))), "the full media is still flagged as a preview");
    expect_screen_matches(win, f, 7, 0, 0, 1);
    test_frame_free(f);

    test_frame_free(scene);
    free(path);
}

/* A decode the UI thread no longer wants publishes nothing: its stage is
 * discarded with its pipeline, and only the pipeline on screen can hand one
 * over. */
static void t5_10_no_stage_from_abandoned_pipeline(Window* win)
{
    require_fixture_media1200x600_ppm();
    require_fixture_seed8_png();
    char* a = fixture_path("media1200x600.ppm");
    char* b = fixture_path("seed8.png");
    Frame* scene = empty_scene(win, 800, 600);

    test_loader_hold_upcoming(true);

    render_show(window_render(win), a);
    LoaderThread* loader = media_loader(render_media(window_render(win)));
    expect(loader != NULL, "no pipeline for the held media: %s", util_last_error());
    expect(test_loader_held(loader), "the held decode never stopped at a unit of work");
    expect(!test_loader_preview(loader), "a PPM has no embedded preview");

    long long buffers = test_image_live_buffers();

    /* Navigating away drops the pipeline mid-decode: nothing it read reaches
     * the queue or the screen. */
    test_loader_hold_upcoming(false);
    render_show(window_render(win), b);
    Media* item = render_media(window_render(win));
    expect(item != NULL, "navigating produced no item for seed8.png: %s", util_last_error());
    expect(test_media_wait_loaded(item, 2000), "seed8.png never finished loading");
    /* The navigation's own composite may already have taken the item's single
     * stage: nothing from the abandoned decode can be in the queue. */
    expect(test_loader_pending_stages(media_loader(item)) <= 1, "the loaded item queued %d stages",
           test_loader_pending_stages(media_loader(item)));

    ui_invalidate(window_render(win));
    Frame* f = test_frame_capture(win, window_render(win));
    int w = 0, h = 0;
    test_media_image_size(render_media(window_render(win)), &w, &h);
    expect(w == 8 && h == 8, "the screen shows %dx%d; the file is 8x8", w, h);
    expect(strcmp(shown_path(win), b) == 0, "the screen shows %s", shown_path(win));
    expect_screen_matches(win, f, 1, 0, 0, 1);
    expect(test_image_live_buffers() == buffers + 1,
           "%d pixel buffers are live; the abandoned decode produced none",
           (int)test_image_live_buffers());
    test_frame_free(f);

    test_frame_free(scene);
    free(a);
    free(b);
}
/* T5.19 preview_at_media_size: a preview is displayed at the resolution of the
 * media it stands for. The 200x200 EXIF preview of an 800x800 picture covers the
 * display area at 100% zoom instead of its own 200x200, and at 25% zoom the view is
 * exactly 200x200 - the preview shown one pixel per media pixel. */
static void t5_19_preview_at_media_size(Window* win)
{
    require_fixture_exif_preview_4x_jpg();
    Config* cfg = window_config(win);
    char* path = fixture_path("exif_preview_4x.jpg");
    Frame* scene = empty_scene(win, 800, 600);
    int w = 0, h = 0, rx0, ry0, rx1, ry1;

    /* The held decode sits long enough for the overlay mark to pass; this test
     * is about the preview, not the loading text. */
    expect(test_config_set_int(cfg, "loading-overlay-ms", 100000),
           "the overlay delay cannot be raised");

    test_loader_hold_upcoming(true);
    render_show(window_render(win), path);
    LoaderThread* loader = media_loader(render_media(window_render(win)));
    expect(loader != NULL, "no pipeline for exif_preview_4x.jpg: %s", util_last_error());
    int units = 0;
    while (!test_loader_preview(loader) && test_loader_step(loader)) ++units;
    expect(test_loader_preview(loader),
           "the embedded strip never arrived: the decode came to rest after %d units of work", units);
    expect(test_loader_status(loader) == LOADER_RUNNING,
           "the preview arrived when the decode was already %s", loader_state(loader));

    ui_invalidate(window_render(win));
    Frame* f = test_frame_capture(win, window_render(win));

    test_media_image_size(render_media(window_render(win)), &w, &h);
    expect(w == 200 && h == 200, "the preview holds %dx%d pixels", w, h);
    expect(transform_zoom_percent(media_view(render_media(window_render(win)))) == 100,
           "the preview reads %d%% zoom",
           transform_zoom_percent(media_view(render_media(window_render(win)))));

    int area_w, area_h;
    window_get_client_size(win, &area_w, &area_h);
    area_h = display_area_bottom(win);

    test_media_display_rect(render_media(window_render(win)), &rx0, &ry0, &rx1, &ry1);
    expect(rx1 - rx0 == area_w && ry1 - ry0 == area_h,
           "the preview covers %dx%d of the screen; the 800x800 picture clipped "
           "to the area covers %dx%d", rx1 - rx0, ry1 - ry0, area_w, area_h);

    expect_region_ink(f, 0, 0, area_w - 1, area_h - 1,
                      color_bgr_aspixel(app_config(test_app())->display_bg, 255),
                      area_w * area_h, "the preview does not cover the display area");
    expect_screen_matches(win, f, 6, 8, 1, 1);

    /* At 25% zoom the view is the preview's own size: one screen pixel per media
     * pixel, and every macroblock of the picture lands in exactly one of them. */
    transform_zoom_ratio(media_view(render_media(window_render(win))), 1, 4, false);
    ui_invalidate(window_render(win));
    test_frame_free(f);
    f = test_frame_capture(win, window_render(win));
    test_media_display_rect(render_media(window_render(win)), &rx0, &ry0, &rx1, &ry1);
    expect(rx1 - rx0 == 200 && ry1 - ry0 == 200,
           "the view is %dx%d at 25%% zoom; 25%% of an 800x800 media is 200x200",
           rx1 - rx0, ry1 - ry0);
    expect_screen_matches(win, f, 6, 8, 1, 1);

    /* The promoted media keeps the same view. */
    test_loader_release(loader);
    expect(test_loader_wait_terminal(loader, 4000), "the held decode never finished");
    ui_invalidate(window_render(win));
    test_frame_free(f);
    f = test_frame_capture(win, window_render(win));
    test_media_display_rect(render_media(window_render(win)), &rx0, &ry0, &rx1, &ry1);
    expect(rx1 - rx0 == 200 && ry1 - ry0 == 200,
           "the promoted media is displayed as %dx%d, its preview as 200x200",
           rx1 - rx0, ry1 - ry0);
    expect_screen_matches(win, f, 3, 8, 1, 1);

    test_frame_free(f);
    test_frame_free(scene);
    free(path);
}

/* T5.20 loading_text_over_preview: the "Loading..." text is painted on top of the
 * preview that stands for a decode still in flight, and its ink is gone once the
 * picture itself arrives. */
static void t5_20_loading_text_over_preview(Window* win)
{
    require_fixture_exif_preview_jpg();
    const Config* cfg = window_config(win);
    char* path = fixture_path("exif_preview.jpg");
    Frame* scene = empty_scene(win, 800, 600);

    test_loader_hold_upcoming(true);
    render_show(window_render(win), path);
    LoaderThread* loader = media_loader(render_media(window_render(win)));
    expect(loader != NULL, "no pipeline for exif_preview.jpg: %s", util_last_error());
    if (!loader) { test_frame_free(scene); free(path); return; }

    /* The embedded strip is handed over while the header is read: step the held
     * decode through that pass until the preview is on the pipeline. */
    /* The embedded strip is handed over while the header is read: step the held
     * decode through that pass until the preview is on the pipeline. */
    int units = 0;
    while (!test_loader_preview(loader) && test_loader_step(loader)) ++units;
    expect(test_loader_preview(loader),
           "the embedded strip never arrived: the decode came to rest after %d units of work", units);
    expect(test_loader_held(loader), "the decode ran past its next boundary");
    expect(test_loader_wait_overlay(loader, 2000),
           "the held decode never armed the overlay");
    expect(test_loader_status(loader) == LOADER_RUNNING,
           "the decode is %s while its preview is displayed", loader_state(loader));
    expect(media_overlay_wanted(render_media(window_render(win))),
           "the decode in flight wants no overlay over the preview it is building");

    ui_invalidate(window_render(win));
    Frame* f = test_frame_capture(win, window_render(win));

    /* The display area as the composite used it: the band is hidden while a still
     * media - preview or picture - is on screen. */
    int area_w, area_h;
    window_get_client_size(win, &area_w, &area_h);
    area_h = display_area_bottom(win);

    color_bgr shade = media_overlay_shadow_color(cfg);
    int gl, gt, gr, gb;
    int glyph  = colour_box(f, area_w, area_h, cfg->text_fg, 6, &gl, &gt, &gr, &gb);

    expect_region_colour_count(f, 0, 0, area_w - 1, area_h - 1,
                               color_bgr_aspixel(cfg->text_fg, 255), 6, 21, 1000000,
                               "the loading text is not drawn over the preview");
    expect_region_colour_count(f, 0, 0, area_w - 1, area_h - 1,
                               color_bgr_aspixel(shade, 255), 6, 21, 1000000,
                               "the loading text has no shadow over the preview");
    expect(abs((gl + gr) / 2 - area_w / 2) <= 3, "the text spans columns %d..%d of a %d wide area", gl, gr, area_w);
    expect(abs((gt + gb) / 2 - area_h / 2) <= 3, "the text spans rows %d..%d of a %d tall area", gt, gb, area_h);

    /* Everything the overlay does not ink is the preview standing for the media. */
    int shadow = colour_box(f, area_w, area_h, shade, 6, &gl, &gt, &gr, &gb);
    int bare   = colour_box(f, area_w, area_h, cfg->display_bg, 0, &gl, &gt, &gr, &gb);
    expect(bare == shadow, "%d pixels show bare display background and %d are overlay "
                           "shadow in the %dx%d area", bare, shadow, area_w, area_h);
    if (test_failure_count())
        test_failure_image(f, 0, 0, area_w - 1, area_h - 1, -1, -1);
    expect_screen_matches(win, f, 9, 8, 1, 0);

    test_loader_release(loader);
    expect(test_loader_wait_terminal(loader, 4000), "the released decode never finished");
    expect(!media_overlay_wanted(render_media(window_render(win))),
           "the overlay is still wanted once the media's own pixels are on screen");

    ui_invalidate(window_render(win));
    test_frame_free(f);
    f = test_frame_capture(win, window_render(win));
    expect_region_colour_count(f, 0, 0, area_w - 1, area_h - 1,
                               color_bgr_aspixel(cfg->text_fg, 255), 6, 0, 0,
                               "the loading text is still on screen after the decode");
    expect_region_colour_count(f, 0, 0, area_w - 1, area_h - 1,
                               color_bgr_aspixel(shade, 255), 6, 0, 0,
                               "the overlay shadow is still on screen after the decode");
    expect_region_ink(f, 0, 0, area_w - 1, area_h - 1,
                      color_bgr_aspixel(cfg->display_bg, 255), area_w * area_h,
                      "the picture does not ink the whole display area");
    expect_screen_matches(win, f, 4, 8, 1, 1);

    test_frame_free(f);
    test_frame_free(scene);
    free(path);
}

const Test phase5_tests[] = {
    INTEGRATION_TEST("T5.1", "thumbnail_first", t5_1_thumbnail_first),
    INTEGRATION_TEST("T5.2", "loading_overlay", t5_2_loading_overlay),
    INTEGRATION_TEST("T5.3", "no_overlay_for_fast", t5_3_no_overlay_for_fast),
    INTEGRATION_TEST("T5.4", "previous_stays", t5_4_previous_stays),
    INTEGRATION_TEST("T5.5", "cancel_on_navigate", t5_5_cancel_on_navigate),
    INTEGRATION_TEST("T5.6", "zoom_survives_promotion", t5_6_zoom_survives_promotion),
    INTEGRATION_TEST("T5.7", "main_thread_never_blocks", t5_7_main_thread_never_blocks),
    INTEGRATION_TEST("T5.8", "loader_is_reentrant", t5_8_loader_is_reentrant),
    INTEGRATION_TEST("T5.9", "psd_preview_first", t5_9_psd_preview_first),
    INTEGRATION_TEST("T5.10", "no_stage_from_abandoned_pipeline", t5_10_no_stage_from_abandoned_pipeline),
    INTEGRATION_TEST("T5.19", "preview_at_media_size", t5_19_preview_at_media_size),
    INTEGRATION_TEST("T5.20", "loading_text_over_preview", t5_20_loading_text_over_preview),
    TEST_TABLE_END,
};
