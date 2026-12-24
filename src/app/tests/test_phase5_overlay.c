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

/* --------------------------------------------------------------------------
   Phase 5, part 2: the "Loading..." overlay painted over the media already on
   screen, the loader messages that move it, and the release of a decode that
   navigation abandoned.
   -------------------------------------------------------------------------- */
static const char* loader_state(LoaderThread* loader)
{
    switch (loader_status(loader)) {
        case LOADER_RUNNING: return "running";
        case LOADER_LOADED:  return "loaded";
        case LOADER_FAILED:  return "failed";
        default:             return "pending";
    }
}
static Frame* empty_scene(Window* win, int w, int h)
{
    render_clear_display(window_render(win));
    return test_open_scene(win, w, h);
}
static const char* shown_path(Window* win)
{
    const char* p = media_current_path(render_media(window_render(win)));
    return p ? p : "";
}
static int display_area_bottom(Window* win)
{
    BarAreas areas;
    test_client_areas(win, &areas);
    return areas.display.bottom;
}
static void media_origin(Window* win, int* ox, int* oy)
{
    int w, h;
    const Image* im;

    window_get_client_size(win, &w, &h);
    im = test_media_image(render_media(window_render(win)));
    *ox = (w - im->w) / 2;
    *oy = (display_area_bottom(win) - im->h) / 2;
}
static int ink_box(const Frame* f, int y1, int* left, int* top, int* right,
                   int* bottom, int* brightest)
{
    const Config* cfg = app_config(test_app());
    int count = 0;

    *left = f->w; *top = f->h; *right = -1; *bottom = -1; *brightest = 0;
    if (y1 > f->h) y1 = f->h;
    if (y1 <= 0) return 0;

    for (int y = 0; y < y1; ++y) {
        for (int x = 0; x < f->w; ++x) {
            pixel_bgra px = test_frame_px(f, x, y);
            int r = pixel_bgra_getr(px), g = pixel_bgra_getg(px), b = pixel_bgra_getb(px);
            if (pixel_bgra_ascolor(px) == cfg->display_bg)
                continue;
            ++count;
            if (x < *left)   *left   = x;
            if (y < *top)    *top    = y;
            if (x > *right)  *right  = x;
            if (y > *bottom) *bottom = y;
            if (r + g + b > *brightest) *brightest = r + g + b;
        }
    }
    return count;
}
static void expect_screen_matches(Window* win, const Frame* f, unsigned int seed, int block,
                                  int tolerance, int centre)
{
    int rx0, ry0, rx1, ry1, ox, oy;
    int xs[4], ys[4];

    expect(media_has_pixels(render_media(window_render(win))), "there is no media on screen to compare against");
    if (!media_has_pixels(render_media(window_render(win)))) return;

    test_media_display_rect(render_media(window_render(win)), &rx0, &ry0, &rx1, &ry1);
    media_origin(win, &ox, &oy);
    xs[0] = rx0;     ys[0] = ry0;
    xs[1] = rx1 - 1; ys[1] = ry0;
    xs[2] = rx0;     ys[2] = ry1 - 1;
    xs[3] = rx1 - 1; ys[3] = ry1 - 1;

    for (int i = 0; i < 4; ++i) {
        int ix = xs[i] - ox, iy = ys[i] - oy;
        int ex = ix, ey = iy;

        if (block > 1) { ex = ix / block; ey = iy / block; }
        pixel_bgra want = fixture_expected_pixel(seed, ex, ey);
        pixel_bgra got  = test_frame_px(f, xs[i], ys[i]);
        int er = pixel_bgra_getr(want), eg = pixel_bgra_getg(want),
            eb = pixel_bgra_getb(want), ea = pixel_bgra_geta(want);
        int r = pixel_bgra_getr(got), g = pixel_bgra_getg(got),
            b = pixel_bgra_getb(got), a = pixel_bgra_geta(got);

        expect(abs(r - er) <= tolerance && abs(g - eg) <= tolerance &&
               abs(b - eb) <= tolerance && a == ea,
               "screen pixel (%d,%d) is %d,%d,%d,%d; media pixel (%d,%d) is %d,%d,%d,%d",
               xs[i], ys[i], r, g, b, a, ix, iy, er, eg, eb, ea);
    }

    if (centre) {
        int sx = (rx0 + rx1) / 2, sy = (ry0 + ry1) / 2;
        int ix = sx - ox, iy = sy - oy;
        int ex = ix, ey = iy;

        if (block > 1) { ex = ix / block; ey = iy / block; }
        pixel_bgra want = fixture_expected_pixel(seed, ex, ey);
        pixel_bgra got  = test_frame_px(f, sx, sy);
        int er = pixel_bgra_getr(want), eg = pixel_bgra_getg(want),
            eb = pixel_bgra_getb(want);
        int r = pixel_bgra_getr(got), g = pixel_bgra_getg(got), b = pixel_bgra_getb(got);

        expect(abs(r - er) <= tolerance && abs(g - eg) <= tolerance &&
               abs(b - eb) <= tolerance,
               "screen pixel (%d,%d) is %d,%d,%d; media pixel (%d,%d) is %d,%d,%d",
               sx, sy, r, g, b, ix, iy, er, eg, eb);
    }
}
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
static bool changed_box(const Frame* a, const Frame* b, int y1, int* left, int* top,
                       int* right, int* bottom, int* count)
{
    if (!a || !b || a->w != b->w || a->h != b->h) return false;
    if (y1 > a->h) y1 = a->h;

    *left = a->w; *top = a->h; *right = -1; *bottom = -1; *count = 0;
    for (int y = 0; y < y1; ++y) {
        for (int x = 0; x < a->w; ++x) {
            if (test_frame_px(a, x, y) == test_frame_px(b, x, y)) continue;
            ++*count;
            if (x < *left)  *left  = x;
            if (y < *top)   *top   = y;
            if (x > *right) *right = x;
            if (y > *bottom) *bottom = y;
        }
    }
    return true;
}
static bool frames_equal(const Frame* a, const Frame* b)
{
    if (!a || !b || a->w != b->w || a->h != b->h) return false;
    return memcmp(a->bgra, b->bgra, (size_t)a->w * (size_t)a->h * 4) == 0;
}
/* T5.11 overlay_by_nudge: only the loader's message makes the UI
   composite. The test never repaints after posting the request; the
   "Loading..." text appears and disappears through the loader's nudge. */
static void t5_11_overlay_comes_and_goes_by_nudge(Window* win)
{
    require_fixture_media1200x600_ppm();
    const Config* cfg = window_config(win);
    char* path = fixture_path("media1200x600.ppm");   /* held: the decode stays in flight */
    Frame* scene = empty_scene(win, 800, 600);

    test_loader_hold_upcoming(true);

    /* Captured before the media is put on the pipeline: the overlay cannot have
       armed yet, so the difference the nudge makes is the text itself. */
    Frame* before = test_frame_capture(win, window_render(win));               /* nothing but the background */
    render_show(window_render(win), path);
    LoaderThread* loader = media_loader(render_media(window_render(win)));
    expect(loader != NULL, "no pipeline for the held media: %s", util_last_error());

    expect(test_loader_wait_overlay(loader, 2000),
           "the held decode never armed the overlay");
    expect(loader_status(loader) == LOADER_RUNNING,
           "the decode is %s, so nothing is in flight to overlay",
           loader_state(loader));

    test_input_pump(win);                                  /* no ui_invalidate() at all */

    /* The display area is measured at the moment of the composite: while nothing
       is loaded the control bar is the window's shell. */
    int area = display_area_bottom(win);
    Frame* f = test_frame_capture(win, window_render(win));

    int left, top, right, bottom, ink, bright;
    expect(changed_box(before, f, area, &left, &top, &right, &bottom, &ink),
           "the two captures cannot be compared");
    expect(ink > 0, "the nudge repainted nothing: the display area is still empty");

    int tx, ty, tw, th;
    expect(overlay_text_box(win, f->w, area, &tx, &ty, &tw, &th),
           "the overlay text cannot be measured");
    expect(left >= tx - 1 && right <= tx + tw + 1 &&
           top >= ty - 1 && bottom <= ty + th + 1,
           "the ink spans columns %d..%d rows %d..%d; the centred \"Loading...\" cell "
           "is %d..%d, %d..%d", left, right, top, bottom, tx, tx + tw - 1, ty, ty + th - 1);

    ink_box(f, area, &left, &top, &right, &bottom, &bright);
    expect(bright * 5 >= 3 * (color_bgr_getr(cfg->text_fg) + color_bgr_getg(cfg->text_fg) +
                              color_bgr_getb(cfg->text_fg)),
           "the overlay ink peaks at %d, not near the text colour %d,%d,%d",
           bright, color_bgr_getr(cfg->text_fg), color_bgr_getg(cfg->text_fg),
           color_bgr_getb(cfg->text_fg));

    /* The frame the nudge painted is the frame the app composites. */
    ui_invalidate(window_render(win));
    Frame* forced = test_frame_capture(win, window_render(win));
    expect(frames_equal(f, forced), "the nudged frame differs from a forced composite");
    test_frame_free(forced);
    test_frame_free(f);

    /* The media arrives: the same nudge takes the overlay off. */
    test_loader_release(loader);
    expect(test_loader_wait_terminal(loader, 4000), "the held decode never finished");
    expect(loader_idle(loader), "the loader never came to rest");
    expect(!loader_overlay_armed(loader), "the overlay is still armed once the media is loaded");

    test_input_pump(win);
    f = test_frame_capture(win, window_render(win));
    expect(media_has_pixels(render_media(window_render(win))), "the loaded media never reached the screen");
    /* The media covers the whole area, so the pixels where the text sat are
       the media's own - the overlay is gone. */
    expect_screen_matches(win, f, 9, 0, 0, 1);
    test_frame_free(f);

    test_frame_free(before);
    test_frame_free(scene);
    free(path);
}

/* T5.12 overlay_over_previous_media: the real GUI case - an item is already on
   screen, a slow decode comes up beside it, and only the loader's nudge can
   paint the overlay over it. Navigating on abandons that decode, and the
   overlay has to go away again without any further input. */
static void t5_12_overlay_over_previous_media(Window* win)
{
    require_fixture_media1200x600_ppm();
    require_fixture_seed64_png();
    require_fixture_seed8_png();
    char* shown  = fixture_path("seed64.png");
    char* slow   = fixture_path("media1200x600.ppm");
    char* tiny   = fixture_path("seed8.png");
    const char* order[3] = { shown, slow, tiny };
    Frame* scene = empty_scene(win, 800, 600);

    vo_seed(window_view_order(win), order, 3, shown);

    render_show(window_render(win), shown);
    expect(render_media(window_render(win)) != NULL, "no pipeline for seed64.png: %s", util_last_error());
    expect(test_media_wait_loaded(render_media(window_render(win)), 2000), "seed64.png never finished loading");
    ui_invalidate(window_render(win));
    Frame* before = test_frame_capture(win, window_render(win));
    expect_screen_matches(win, before, 7, 0, 0, 0);

    /* Navigation brings up the held item: its decode runs and the overlay arms. */
    test_loader_hold_upcoming(true);
    test_ui_send_key(win, VK_RIGHT);
    LoaderThread* second = media_loader(split_side_a(render_split(window_render(win))));
    expect(second != NULL, "navigation produced no pipeline for the held media: %s", util_last_error());
    expect(test_loader_wait_overlay(second, 2000),
           "the held decode never armed the overlay");

    test_input_pump(win);                                  /* nothing but the nudge repaints */
    ui_invalidate(window_render(win));                                    /* the composite caught up with the pipeline */
    Frame* f = test_frame_capture(win, window_render(win));
    int area = display_area_bottom(win);

    expect_screen_matches(win, f, 7, 0, 0, 0);         /* the previous item is still shown */

    int left, top, right, bottom, ink;
    expect(changed_box(before, f, area, &left, &top, &right, &bottom, &ink),
           "the two captures cannot be compared");
    expect(ink > 0, "the overlay never appeared over the previous media");

    int tx, ty, tw, th;
    expect(overlay_text_box(win, f->w, area, &tx, &ty, &tw, &th),
           "the overlay text cannot be measured");
    expect(left >= tx - 1 && right <= tx + tw + 1 &&
           top >= ty - 1 && bottom <= ty + th + 1,
           "the ink spans columns %d..%d rows %d..%d; the centred \"Loading...\" cell "
           "is %d..%d, %d..%d", left, right, top, bottom, tx, tx + tw - 1, ty, ty + th - 1);

    /* Navigating on drops the pipeline mid-decode: nothing it decodes reaches
       the screen, and the overlay is gone without another input. */
    test_loader_hold_upcoming(false);
    test_ui_send_key(win, VK_RIGHT);
    Media* next = split_side_a(render_split(window_render(win)));
    expect(next != NULL, "the second navigation produced no item: %s", util_last_error());
    expect(test_media_wait_loaded(next, 2000), "seed8.png never finished loading");
    expect(!loader_overlay_armed(media_loader(next)), "a decode is still in flight for the item on screen");

    test_input_pump(win);
    ui_invalidate(window_render(win));                                    /* the composite caught up with the pipeline */
    Frame* g = test_frame_capture(win, window_render(win));
    area = display_area_bottom(win);
    expect(strcmp(shown_path(win), tiny) == 0, "the screen shows %s", shown_path(win));

    /* Only the neighbour's own pixels are inked now: nothing reaches beyond the
       media's rect, where the 160 px wide text would have been. */
    int cl, ct, cr, cb, bright;
    int painted = ink_box(g, area, &cl, &ct, &cr, &cb, &bright);
    int rx0, ry0, rx1, ry1;
    test_media_display_rect(render_media(window_render(win)), &rx0, &ry0, &rx1, &ry1);
    expect(painted == 0 || (cl >= rx0 && cr < rx1 && ct >= ry0 && cb < ry1),
           "ink spans %d..%d, %d..%d; the media on screen occupies %d..%d, %d..%d",
           cl, cr, ct, cb, rx0, rx1 - 1, ry0, ry1 - 1);

    /* The scene is settled: another composite pass paints the same frame. */
    ui_invalidate(window_render(win));
    Frame* forced = test_frame_capture(win, window_render(win));
    expect(frames_equal(g, forced), "a second composite pass paints a different frame");
    test_frame_free(forced);

    test_frame_free(g);
    test_frame_free(f);
    test_frame_free(before);
    test_frame_free(scene);
    free(shown);
    free(slow);
    free(tiny);
}

/* T5.13 pipelines_do_not_accumulate: a pipeline a navigation abandoned is gone -
   its decode stopped, its pixel buffers released, its worker back in the pool. */
static void t5_13_abandoned_pipelines_are_freed(Window* win)
{
    require_fixture_media1200x600_ppm();
    require_fixture_seed64_png();
    char* a = fixture_path("media1200x600.ppm");
    char* b = fixture_path("seed64.png");
    const char* order[2] = { a, b };
    Frame* scene = empty_scene(win, 800, 600);

    vo_seed(window_view_order(win), order, 2, a);

    test_loader_hold_upcoming(true);
    render_show(window_render(win), a);
    expect(test_loader_held(media_loader(render_media(window_render(win)))),
           "the held decode never stopped at a unit of work");

    test_loader_hold_upcoming(false);
    render_show(window_render(win), b);
    expect(test_media_wait_loaded(render_media(window_render(win)), 2000), "seed64.png never finished loading");
    ui_invalidate(window_render(win));

    expect(split_side_a_path(render_split(window_render(win))) &&
           strcmp(split_side_a_path(render_split(window_render(win))), b) == 0,
           "the pipeline on screen decodes %s", split_side_a_path(render_split(window_render(win))));
    expect(test_image_live_buffers() == 1, "%d pixel buffers are live; only the displayed item has one",
           (int)test_image_live_buffers());
    expect(test_loader_pending_stages(media_loader(render_media(window_render(win)))) == 0,
           "%d stages of an abandoned decode are still queued",
           test_loader_pending_stages(media_loader(render_media(window_render(win)))));

    test_frame_free(scene);
    free(a);
    free(b);
}

/* T5.14 overlay_shadow: the overlay's glyphs carry a shadow whose ink stands
   away from the text colour. Setting the display background to the text colour
   makes the glyphs themselves invisible, so the only ink in the area is the
   shadow - one pixel down and right of the text box. */
static void t5_14_overlay_shadow(Window* win)
{
    require_fixture_media1200x600_ppm();
    Config* cfg = window_config(win);
    test_config_set_colour(cfg, "text-color", color_bgr_of(120, 120, 120));
    test_config_set_colour(cfg, "display-background", color_bgr_of(120, 120, 120));

    color_bgr shade = media_overlay_shadow_color(cfg);
    int text_lum   = (color_bgr_getr(cfg->text_fg) * 299 + color_bgr_getg(cfg->text_fg) * 587 +
                      color_bgr_getb(cfg->text_fg) * 114) / 1000;
    int shadow_lum = (color_bgr_getr(shade) * 299 + color_bgr_getg(shade) * 587 +
                      color_bgr_getb(shade) * 114) / 1000;
    expect(abs(text_lum - shadow_lum) >= 128,
           "the shadow ink %d,%d,%d does not contrast the text colour %d,%d,%d",
           color_bgr_getr(shade), color_bgr_getg(shade), color_bgr_getb(shade),
           color_bgr_getr(cfg->text_fg), color_bgr_getg(cfg->text_fg),
           color_bgr_getb(cfg->text_fg));

    char* path = fixture_path("media1200x600.ppm");   /* held: the decode stays in flight */
    Frame* scene = empty_scene(win, 800, 600);
    test_loader_hold_upcoming(true);
    render_show(window_render(win), path);
    LoaderThread* loader = media_loader(render_media(window_render(win)));

    expect(loader != NULL, "no pipeline for the held media: %s", util_last_error());
    expect(test_loader_wait_overlay(loader, 2000),
           "the held decode never armed the overlay");

    ui_invalidate(window_render(win));
    Frame* f = test_frame_capture(win, window_render(win));
    int area = display_area_bottom(win);

    int tx, ty, tw, th;
    expect(overlay_text_box(win, f->w, area, &tx, &ty, &tw, &th),
           "the overlay text cannot be measured");

    int left, top, right, bottom, bright;
    int ink = ink_box(f, area, &left, &top, &right, &bottom, &bright);
    expect(ink > 0, "no shadow ink: the area holds only the background");
    expect(left >= tx + 1 && top >= ty + 1,
          "the ink starts at %d,%d; a shadow offset by one pixel cannot start "
          "before %d,%d", left, top, tx + 1, ty + 1);
    expect(right <= tx + tw && bottom <= ty + th,
           "the ink spans %d..%d, %d..%d; the shadow box is %d..%d, %d..%d",
           left, right, top, bottom, tx, tx + tw, ty, ty + th);
    expect(right - left + 1 >= tw / 2, "the ink is %d px wide, too narrow for \"%s\"",
           right - left + 1, "Loading...");
    expect(bright >= (color_bgr_getr(shade) + color_bgr_getg(shade) + color_bgr_getb(shade)) * 3 / 4,
           "the shadow ink peaks at %d, not near %d,%d,%d", bright,
           color_bgr_getr(shade), color_bgr_getg(shade), color_bgr_getb(shade));

    test_frame_free(f);
    test_loader_release(loader);
    expect(test_loader_wait_terminal(loader, 4000), "the held decode never finished");
    expect(!loader_overlay_armed(loader), "the overlay is still armed once the media is loaded");
    ui_invalidate(window_render(win));
    f = test_frame_capture(win, window_render(win));
    int cl, ct, cr, cb, lum;
    ink = ink_box(f, area, &cl, &ct, &cr, &cb, &lum);
    expect(ink > 0 && cl <= left - 1 && ct <= top - 1,
           "the media did not replace the overlay: ink still spans %d..%d, %d..%d",
           left, right, top, bottom);
    test_frame_free(f);

    test_frame_free(scene);
    free(path);
}

/* T5.15 title_names_the_item: the title bar names the file whose decode has just
   started, long before its pixels reach the screen. */
static void t5_15_title_names_the_item(Window* win)
{
    require_fixture_media1200x600_ppm();
    require_fixture_seed64_png();
    char* shown  = fixture_path("seed64.png");
    char* coming = fixture_path("media1200x600.ppm");
    Frame* scene = empty_scene(win, 800, 600);
    char* title;

    render_show(window_render(win), shown);
    expect(test_media_wait_loaded(render_media(window_render(win)), 2000), "seed64.png never finished loading");
    ui_invalidate(window_render(win));                       /* seed64.png lands on the screen */
    title = test_window_title(win);
    expect(strcmp(title, "seed64.png") == 0,
           "the title reads \"%s\" for the item on screen", title);
    free(title);

    test_loader_hold_upcoming(true);
    render_show(window_render(win), coming);
    LoaderThread* loader = media_loader(split_side_a(render_split(window_render(win))));
    expect(loader != NULL, "no pipeline for the incoming media: %s", util_last_error());
    expect(test_loader_wait_running(loader, 2000),
           "the incoming decode never reached its first unit of work");
    expect(test_loader_held(loader), "the held decode never stopped at a unit of work");
    expect(loader_status(loader) == LOADER_RUNNING,
           "%s is %s when the title is checked", path_basename(coming), loader_state(loader));

    title = test_window_title(win);
    expect(strcmp(title, "media1200x600.ppm") == 0,
           "the title reads \"%s\" while the media is being decoded", title);
    free(title);

    /* The media on screen is still the previous one. */
    ui_invalidate(window_render(win));
    int w = 0, h = 0;
    test_media_image_size(render_media(window_render(win)), &w, &h);
    expect(w == 64 && h == 64, "the screen switched to %dx%d before the media decoded", w, h);

    test_loader_release(loader);
    expect(test_loader_wait_terminal(loader, 4000), "the incoming media never finished");
    title = test_window_title(win);
    expect(strcmp(title, "media1200x600.ppm") == 0,
           "the title reads \"%s\" once the decode is over", title);
    free(title);

    /* The media object is emptied, the pipeline is not: the title keeps naming
       the item. Only an empty pipeline shows the message the display area carries. */
    test_media_clear(render_media(window_render(win)));
    title = test_window_title(win);
    expect(strcmp(title, "media1200x600.ppm") == 0,
           "the title reads \"%s\" while the pipeline holds the media", title);
    free(title);

    render_clear_display(window_render(win));
    title = test_window_title(win);
    expect(strcmp(title, "no media loaded") == 0,
           "the title reads \"%s\" with no pipeline at all", title);
    free(title);

    test_frame_free(scene);
    free(shown);
    free(coming);
}

/* T5.16 two_media_objects: a Media owns its decode thread, its queue and its
   stages. Two of them run side by side and know nothing about each other. */
static void t5_16_two_loader_objects_are_independent(Window* win)
{
    require_fixture_seed64_png();
    require_fixture_seed8_png();
    char* a_path = fixture_path("seed64.png");
    char* b_path = fixture_path("seed8.png");

    Media* first  = test_media_create(win, a_path);
    Media* second = test_media_create(win, b_path);
    expect(first != NULL && second != NULL, "a media item could not come up: %s",
           util_last_error());

    LoaderThread* l1 = media_loader(first);
    LoaderThread* l2 = media_loader(second);

    DWORD id_first  = test_loader_thread_id(l1);
    DWORD id_second = test_loader_thread_id(l2);
    expect(id_first != 0 && id_second != 0, "a loader reports no thread id (%lu, %lu)",
           (unsigned long)id_first, (unsigned long)id_second);
    expect(id_first != id_second, "both items decode on thread %lu", (unsigned long)id_first);
    expect(id_first != GetCurrentThreadId(), "the first item decodes on the UI thread");
    expect(id_second != GetCurrentThreadId(), "the second item decodes on the UI thread");

    expect(loader_status(l1) == LOADER_LOADED, "seed64.png ended %s on the first item",
           loader_state(l1));
    expect(loader_status(l2) == LOADER_LOADED, "seed8.png ended %s on the second item",
           loader_state(l2));

    /* Each item holds the pixels its own decode published, and nothing else. */
    int w = 0, h = 0;
    test_media_image_size(first, &w, &h);
    expect(w == 64 && h == 64, "the first item holds %dx%d; seed64.png is 64x64", w, h);
    test_media_image_size(second, &w, &h);
    expect(w == 8 && h == 8, "the second item holds %dx%d; seed8.png is 8x8", w, h);
    expect(test_loader_pending_stages(l1) == 0, "the first item queued %d stages",
           test_loader_pending_stages(l1));
    expect(test_loader_pending_stages(l2) == 0, "the second item queued %d stages",
           test_loader_pending_stages(l2));
    expect(loader_idle(l1) && loader_idle(l2), "an item is still busy after its decode finished");

    /* Destroying one item leaves the other's decode and pixels untouched. */
    media_destroy(first);
    expect(loader_status(l2) == LOADER_LOADED, "the second item became %s", loader_state(l2));
    expect(media_has_pixels(second), "the second item lost its pixels");

    media_destroy(second);

    free(a_path);
    free(b_path);
}
const Test phase5_overlay_tests[] = {
    INTEGRATION_TEST("T5.11", "overlay_by_nudge", t5_11_overlay_comes_and_goes_by_nudge),
    INTEGRATION_TEST("T5.12", "overlay_over_previous_media", t5_12_overlay_over_previous_media),
    INTEGRATION_TEST("T5.13", "abandoned_pipelines_are_freed", t5_13_abandoned_pipelines_are_freed),
    INTEGRATION_TEST("T5.14", "overlay_shadow", t5_14_overlay_shadow),
    INTEGRATION_TEST("T5.15", "title_names_the_item", t5_15_title_names_the_item),
    INTEGRATION_TEST("T5.16", "loader_objects_are_independent", t5_16_two_loader_objects_are_independent),
    TEST_TABLE_END,
};
