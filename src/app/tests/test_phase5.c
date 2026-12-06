#include "../definc.h"
//

#include "test_phase5.h"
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
   the clock: a test waits for the loader's own state (preview handed over,
   overlay armed, decode terminal, loader idle) and reads the screen at that
   instant. The fixtures chosen for the "still running" assertions - the 48 MB
   PPM and the 4 MP JPEG - take far longer than a composite pass, so the state a
   test asserts cannot change while it is looking at the screen. */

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
    can never reach an assertion of this one. */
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

/* Bottom edge of the media area: the client height minus the control bar. */
static int media_area_bottom(Window* win)
{
    int w, h;
    window_get_client_size(win, &w, &h);
    return h - ui_bar_height(window_bar(win));
}

/* Where image pixel (0,0) lands: the media is centred in the media area. */
static void media_origin(Window* win, int* ox, int* oy)
{
    int w, h;
    const Image* im;

    window_get_client_size(win, &w, &h);
    im = test_media_image(render_media(window_render(win)));
    *ox = (w - im->w) / 2;
    *oy = (media_area_bottom(win) - im->h) / 2;
}

/* Ink in rows 0..y1-1 (pixels that differ from the display background): its
   bounding box and the brightest ink found, as a channel sum. */
static int ink_box(const Frame* f, int y1, int* left, int* top, int* right,
                   int* bottom, int* brightest)
{
    const Config* c = config();
    int count = 0;

    *left = f->w; *top = f->h; *right = -1; *bottom = -1; *brightest = 0;
    if (y1 > f->h) y1 = f->h;
    if (y1 <= 0) return 0;

    for (int y = 0; y < y1; ++y) {
        for (int x = 0; x < f->w; ++x) {
            int r, g, b, a;
            if (!test_frame_px(f, x, y, &r, &g, &b, &a)) return 0;
            if (r == c->display_bg[0] && g == c->display_bg[1] && b == c->display_bg[2])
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

/* The media's pixels as they appear on screen: the four corners of the display
   rect, and its centre when `centre` is set. `block` > 0 means the fixture's
   colour is a function of the macroblock coordinate (JPEG). */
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
        int er, eg, eb, ea, r, g, b, a;

        if (block > 1) { ex = ix / block; ey = iy / block; }
        fixture_expected_pixel(seed, ex, ey, &er, &eg, &eb, &ea);

        expect(test_frame_px(f, xs[i], ys[i], &r, &g, &b, &a),
               "screen point (%d,%d) is outside the capture", xs[i], ys[i]);
        expect(abs(r - er) <= tolerance && abs(g - eg) <= tolerance &&
               abs(b - eb) <= tolerance && a == ea,
               "screen pixel (%d,%d) is %d,%d,%d,%d; media pixel (%d,%d) is %d,%d,%d,%d",
               xs[i], ys[i], r, g, b, a, ix, iy, er, eg, eb, ea);
    }

    if (centre) {
        int sx = (rx0 + rx1) / 2, sy = (ry0 + ry1) / 2;
        int ix = sx - ox, iy = sy - oy;
        int ex = ix, ey = iy;
        int er, eg, eb, ea, r, g, b, a;

        if (block > 1) { ex = ix / block; ey = iy / block; }
        fixture_expected_pixel(seed, ex, ey, &er, &eg, &eb, &ea);

        expect(test_frame_px(f, sx, sy, &r, &g, &b, &a),
               "the centre of the media is outside the capture");
        expect(abs(r - er) <= tolerance && abs(g - eg) <= tolerance &&
               abs(b - eb) <= tolerance,
               "screen pixel (%d,%d) is %d,%d,%d; media pixel (%d,%d) is %d,%d,%d",
               sx, sy, r, g, b, ix, iy, er, eg, eb);
    }
}

/* The glyph box "Loading..." occupies when centred in a `area_h` tall media area
   of width `area_w`. Returns 0 when the font cannot be measured. */
static bool overlay_text_box(Window* win, int area_w, int area_h, int* x, int* y, int* w, int* h)
{
    static const wchar_t text[] = L"Loading...";
    SIZE ext;
    HDC dc = CreateCompatibleDC(NULL);

    *x = 0; *y = 0; *w = 0; *h = 0;
    if (!dc) return false;
    SelectObject(dc, render_text_font(window_render(win)));
    if (!GetTextExtentPoint32W(dc, text, (int)wcslen(text), &ext)) { DeleteDC(dc); return false; }
    DeleteDC(dc);

    *w = ext.cx;
    *h = ext.cy;
    *x = (area_w - ext.cx) / 2;
    *y = (area_h - ext.cy) / 2;
    return true;
}

/* Pixels in rows 0..y1-1 that differ between two captures of the same frame:
   how many, and their bounding box. Returns 0 when the frames cannot be
   compared. */
static bool changed_box(const Frame* a, const Frame* b, int y1, int* left, int* top,
                       int* right, int* bottom, int* count)
{
    if (!a || !b || a->w != b->w || a->h != b->h) return false;
    if (y1 > a->h) y1 = a->h;

    *left = a->w; *top = a->h; *right = -1; *bottom = -1; *count = 0;
    for (int y = 0; y < y1; ++y) {
        for (int x = 0; x < a->w; ++x) {
            int r1, g1, b1, a1, r2, g2, b2, a2;
            if (!test_frame_px(a, x, y, &r1, &g1, &b1, &a1)) return false;
            if (!test_frame_px(b, x, y, &r2, &g2, &b2, &a2)) return false;
            if (r1 == r2 && g1 == g2 && b1 == b2 && a1 == a2) continue;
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

/* ------------------------------------------------------------------ tests */

/* T5.1 thumbnail_first: a JPEG that carries an EXIF thumbnail shows that
   thumbnail while its 2000x2000 picture is still being decoded. */
static void t5_1_thumbnail_first_body(Window* win)
{
    char* path = fixture_path("exif_thumb.jpg");
    Frame* scene = empty_scene(win, 800, 600);
    int w = 0, h = 0;

    render_show(window_render(win), path);
    LoaderThread* loader = media_loader(render_media(window_render(win)));
    expect(loader != NULL, "no pipeline for exif_thumb.jpg: %s", util_last_error());
    if (!loader) { test_close_scene(win, scene); free(path); return; }

    expect(test_loader_wait_thumbnail(loader, 2000), "exif_thumb.jpg handed over no embedded preview");
    expect(test_loader_status(loader) == LOADER_RUNNING,
           "the preview arrived when the decode was already %s", loader_state(loader));

    ui_invalidate(window_render(win));
    Frame* f = test_frame_capture(win, window_render(win));

    test_media_image_size(render_media(window_render(win)), &w, &h);
    expect(w == 32 && h == 32, "the screen shows %dx%d; the embedded thumbnail is 32x32", w, h);
    expect(test_media_displayed_is_preview(render_media(window_render(win))), "the thumbnail is not recorded as a preview");
    expect(strcmp(shown_path(win), path) == 0,
           "the preview belongs to %s", shown_path(win));
    /* A file that already shows its own preview carries no "Loading..." text:
       the ink is exactly the 32x32 thumbnail. */
    int left, top, right, bottom, bright;
    int ink = ink_box(f, media_area_bottom(win), &left, &top, &right, &bottom, &bright);
    expect(ink == 32 * 32, "%d pixels are inked; the thumbnail covers 1024", ink);
    expect(right - left + 1 == 32 && bottom - top + 1 == 32,
           "the ink spans %dx%d, more than the thumbnail", right - left + 1, bottom - top + 1);

    int rx0, ry0, rx1, ry1;
    test_media_display_rect(render_media(window_render(win)), &rx0, &ry0, &rx1, &ry1);
    expect(rx1 - rx0 == 32 && ry1 - ry0 == 32,
           "the thumbnail covers %dx%d of the screen", rx1 - rx0, ry1 - ry0);
    expect_screen_matches(win, f, 5, 8, 1, 1);
    /* The full picture replaces the preview: same file, own pixels. */
    test_frame_free(f);
    expect(test_loader_wait_terminal(loader, 3000), "the 2000x2000 decode never finished");
    expect(test_loader_status(loader) == LOADER_LOADED, "the 2000x2000 decode ended %s",
           loader_state(loader));
    ui_invalidate(window_render(win));
    f = test_frame_capture(win, window_render(win));

    test_media_image_size(render_media(window_render(win)), &w, &h);
    expect(w == 2000 && h == 2000, "the promoted media is %dx%d, the file is 2000x2000", w, h);
    expect(!test_media_displayed_is_preview(render_media(window_render(win))), "the full media is still flagged as a preview");
    expect_screen_matches(win, f, 2, 8, 1, 1);

    test_frame_free(f);
    test_close_scene(win, scene);
    free(path);
}

static void t5_1_thumbnail_first(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t5_1_thumbnail_first_body(win);
    window_destroy(win);
}

/* T5.2 loading_overlay: a decode past 10 ms draws "Loading..." in the media
   area; once the media is on screen the overlay is gone. */
static void t5_2_loading_overlay_body(Window* win)
{
    char* path = fixture_path("huge.ppm");        /* 8000x2000: far past 10 ms */
    Frame* scene = empty_scene(win, 800, 600);
    int area = media_area_bottom(win);

    render_show(window_render(win), path);
    LoaderThread* loader = media_loader(render_media(window_render(win)));
    expect(loader != NULL, "no pipeline for huge.ppm: %s", util_last_error());
    expect(test_loader_wait_overlay(loader, 2000),
           "the 8000x2000 decode never passed the %d ms mark", LOADER_OVERLAY_MS);
    expect(test_loader_status(loader) == LOADER_RUNNING,
           "the decode is %s, so there is nothing in flight to overlay", loader_state(loader));
    expect(!media_has_pixels(render_media(window_render(win))), "the media's pixels arrived before the overlay armed");

    ui_invalidate(window_render(win));
    Frame* f = test_frame_capture(win, window_render(win));

    int tx, ty, tw, th;
    expect(overlay_text_box(win, f->w, area, &tx, &ty, &tw, &th), "the overlay text cannot be measured");

    int left, top, right, bottom, bright;
    int ink = ink_box(f, area, &left, &top, &right, &bottom, &bright);
    expect(ink > 0, "no overlay was drawn: the media area is empty");
    /* The shadow sits one pixel down and right of the glyphs, so the ink may
       reach one column and one row past the text box. */
    expect(left >= tx - 1 && right <= tx + tw + 1,
           "the overlay ink spans columns %d..%d; the text box is %d..%d",
           left, right, tx, tx + tw - 1);
    expect(top >= ty - 1 && bottom <= ty + th + 1,
           "the overlay ink spans rows %d..%d; the text box is %d..%d",
           top, bottom, ty, ty + th - 1);
    expect(right - left + 1 >= tw / 2, "the ink is %d px wide, too narrow for \"%s\"",
           right - left + 1, "Loading...");

    /* The ink is the text colour: antialiased glyph edges dim the outer pixels,
       so the brightest ink must be most of the configured text colour. */
    const Config* c = config();
    expect(bright * 5 >= 3 * (c->text_fg[0] + c->text_fg[1] + c->text_fg[2]),
           "the overlay ink peaks at %d, not near the text colour %d,%d,%d",
           bright, c->text_fg[0], c->text_fg[1], c->text_fg[2]);
    test_frame_free(f);

    expect(test_loader_wait_terminal(loader, 4000), "the 8000x2000 decode never finished");
    expect(test_loader_status(loader) == LOADER_LOADED, "the 8000x2000 decode ended %s",
           loader_state(loader));
    expect(!loader_overlay_armed(loader), "the overlay is still armed once the media is loaded");
    expect(!test_media_loading(render_media(window_render(win))), "the media is still reported as loading");

    ui_invalidate(window_render(win));
    f = test_frame_capture(win, window_render(win));
    ink = ink_box(f, area, &left, &top, &right, &bottom, &bright);
    expect(left == 0 && right == f->w - 1 && top == 0 && bottom == area - 1,
           "the media does not fill the media area: ink spans %d..%d, %d..%d",
           left, right, top, bottom);
    /* Where the overlay sat, the media's own pixels are now visible. */
    expect_screen_matches(win, f, 9, 0, 0, 1);
    test_frame_free(f);

    test_close_scene(win, scene);
    free(path);
}

static void t5_2_loading_overlay(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t5_2_loading_overlay_body(win);
    window_destroy(win);
}

/* T5.3 no_overlay_for_fast: a small file that decodes under 10 ms never arms
   the overlay, and nothing but the media itself is drawn. */
static void t5_3_no_overlay_for_fast_body(Window* win)
{
    char* path = fixture_path("seed16.png");
    Frame* scene = empty_scene(win, 800, 600);
    int area = media_area_bottom(win);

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

    int left, top, right, bottom, bright;
    int ink = ink_box(f, area, &left, &top, &right, &bottom, &bright);
    expect(ink == 16 * 16, "%d pixels are inked; the 16x16 media is 256 pixels", ink);
    expect(right - left + 1 == 16 && bottom - top + 1 == 16,
           "the ink spans %dx%d, wider than the media itself", right - left + 1, bottom - top + 1);
    expect_screen_matches(win, f, 11, 0, 0, 1);

    test_frame_free(f);
    test_close_scene(win, scene);
    free(path);
}

static void t5_3_no_overlay_for_fast(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t5_3_no_overlay_for_fast_body(win);
    window_destroy(win);
}

/* T5.4 previous_stays: while a new file decodes, the media already on screen is
   untouched. */
static void t5_4_previous_stays_body(Window* win)
{
    char* shown  = fixture_path("seed64.png");
    char* coming = fixture_path("huge.ppm");
    Frame* scene = empty_scene(win, 800, 600);

    render_show(window_render(win), shown);
    expect(render_media(window_render(win)) != NULL, "no pipeline for seed64.png: %s", util_last_error());
    expect(test_media_wait_loaded(render_media(window_render(win)), 2000), "seed64.png never finished loading");
    ui_invalidate(window_render(win));
    Frame* f = test_frame_capture(win, window_render(win));
    expect_screen_matches(win, f, 7, 0, 0, 0);
    test_frame_free(f);

    render_show(window_render(win), coming);
    LoaderThread* second = media_loader(split_side_a(render_split(window_render(win))));
    expect(second != NULL, "the navigation produced no pipeline for huge.ppm: %s", util_last_error());
    expect(test_loader_wait_running(second, 2000), "the loader thread never picked up huge.ppm");
    expect(test_loader_status(second) == LOADER_RUNNING,
           "huge.ppm is %s before the screen is composited", loader_state(second));
    expect(test_loader_pending_stages(second) == 0, "huge.ppm published a stage while it was decoding");

    ui_invalidate(window_render(win));
    f = test_frame_capture(win, window_render(win));

    int w = 0, h = 0;
    test_media_image_size(render_media(window_render(win)), &w, &h);
    expect(w == 64 && h == 64, "the screen switched to %dx%d while huge.ppm was decoding", w, h);
    expect(strcmp(shown_path(win), shown) == 0,
           "the current path changed to %s before its decode finished", shown_path(win));
    expect(media_has_pixels(render_media(window_render(win))) && !media_error_text(render_media(window_render(win)))[0],
           "the previous media was replaced by an error");
    expect_screen_matches(win, f, 7, 0, 0, 0);
    test_frame_free(f);

    expect(test_loader_wait_terminal(second, 4000), "huge.ppm never finished");
    expect(test_loader_status(second) == LOADER_LOADED, "huge.ppm ended %s", loader_state(second));
    ui_invalidate(window_render(win));
    f = test_frame_capture(win, window_render(win));
    test_media_image_size(render_media(window_render(win)), &w, &h);
    expect(w == 8000 && h == 2000, "the promoted media is %dx%d, the file is 8000x2000", w, h);
    expect(strcmp(shown_path(win), coming) == 0, "the screen still shows %s", shown_path(win));

    test_frame_free(f);
    test_close_scene(win, scene);
    free(shown);
    free(coming);
}

static void t5_4_previous_stays(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t5_4_previous_stays_body(win);
    window_destroy(win);
}

/* T5.5 cancel_on_navigate: navigating while a decode is in flight abandons it
   and loads the neighbour instead. */
static void t5_5_cancel_on_navigate_body(Window* win)
{
    char* a = fixture_path("huge.ppm");
    char* b = fixture_path("seed64.png");
    const char* order[2] = { a, b };
    Frame* scene = empty_scene(win, 800, 600);

    vo_seed(window_view_order(win), order, 2, a);
    expect(vo_current_path(window_view_order(win)) && strcmp(vo_current_path(window_view_order(win)), a) == 0,
           "the view order starts at %s", vo_current_path(window_view_order(win)));

    render_show(window_render(win), a);
    LoaderThread* first = media_loader(split_side_a(render_split(window_render(win))));
    expect(first != NULL, "no pipeline for huge.ppm: %s", util_last_error());
    expect(test_loader_wait_running(first, 2000), "the loader thread never started huge.ppm");
    long long buffers = test_image_live_buffers();

    test_ui_send_key(win, VK_RIGHT);

    /* Navigation replaced the pipeline: the huge decode is gone with it, and the
       neighbour's pipeline is what the screen shows. */
    LoaderThread* second = media_loader(split_side_a(render_split(window_render(win))));
    expect(second != NULL && strcmp(split_side_a_path(render_split(window_render(win))), b) == 0,
           "navigation produced no pipeline for the neighbour");
    expect(test_media_wait_loaded(render_media(window_render(win)), 2000), "the neighbour never finished loading");
    expect(test_loader_status(second) == LOADER_LOADED, "the neighbour is %s", loader_state(second));

    /* The repaint harvests the neighbour's stage; the abandoned decode produced
       no stage and left no pixels behind. */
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
           "%d pixel buffers are live; the abandoned 48 MB decode produced none",
           (int)test_image_live_buffers());

    test_frame_free(f);
    test_close_scene(win, scene);
    free(a);
    free(b);
}

static void t5_5_cancel_on_navigate(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t5_5_cancel_on_navigate_body(win);
    window_destroy(win);
}

/* T5.6 zoom_survives_promotion: the promoted media keeps the on-screen centre of
   the preview it replaces, so a zoom/pan anchor carried across the promotion
   still points at the same place. */
static void t5_6_zoom_survives_promotion_body(Window* win)
{
    char* path = fixture_path("exif_thumb.jpg");
    Frame* scene = empty_scene(win, 800, 600);
    int ax0, ay0, ax1, ay1, bx0, by0, bx1, by1;

    render_show(window_render(win), path);
    LoaderThread* loader = media_loader(render_media(window_render(win)));
    expect(loader != NULL, "no pipeline for exif_thumb.jpg: %s", util_last_error());
    expect(test_loader_wait_thumbnail(loader, 2000), "exif_thumb.jpg handed over no embedded preview");
    ui_invalidate(window_render(win));

    test_media_display_rect(render_media(window_render(win)), &ax0, &ay0, &ax1, &ay1);
    int cx = (ax0 + ax1) / 2, cy = (ay0 + ay1) / 2;
    int half_w = (ax1 - ax0) / 2, half_h = (ay1 - ay0) / 2;

    expect(test_loader_wait_terminal(loader, 3000), "the 2000x2000 decode never finished");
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
       centre of the media is the centre of the preview. */
    Frame* f = test_frame_capture(win, window_render(win));
    int rx0, ry0, rx1, ry1;
    test_media_display_rect(render_media(window_render(win)), &rx0, &ry0, &rx1, &ry1);
    expect(rx0 == bx0 && ry0 == by0 && rx1 == bx1 && ry1 == by1, "the display rect is not the media rect");

    test_frame_free(f);
    test_close_scene(win, scene);
    free(path);
}

static void t5_6_zoom_survives_promotion(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t5_6_zoom_survives_promotion_body(win);
    window_destroy(win);
}

/* T5.7 main_thread_never_blocks: bringing up a pipeline and repainting while its
   decode is still running both come back without waiting for the decode. */
static void t5_7_main_thread_never_blocks_body(Window* win)
{
    char* path = fixture_path("huge.ppm");
    Frame* scene = empty_scene(win, 800, 600);
    int c0, m0, b0;

    c0 = test_render_composite_count(window_render(win));
    render_show(window_render(win), path);
    LoaderThread* loader = media_loader(split_side_a(render_split(window_render(win))));
    expect(loader != NULL, "no pipeline for huge.ppm: %s", util_last_error());
    expect(test_loader_thread_id(loader) != GetCurrentThreadId(),
           "the decode runs on the UI thread (%lu)", (unsigned long)test_loader_thread_id(loader));

    /* The call returned before the worker thread could have decoded anything: no
       composite happened, and the decode is not terminal. */
    expect(test_render_composite_count(window_render(win)) == c0, "bringing up a pipeline composited %d scenes",
           test_render_composite_count(window_render(win)) - c0);
    expect(test_loader_status(loader) != LOADER_LOADED, "render_show returned a finished decode");

    expect(test_loader_wait_running(loader, 2000), "the loader thread never picked up the decode");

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
       waited for it. */
    expect(test_loader_status(loader) == LOADER_RUNNING,
           "the UI thread's repaint came back after the decode was %s", loader_state(loader));

    expect(test_loader_wait_terminal(loader, 4000), "huge.ppm never finished");
    expect(test_loader_status(loader) == LOADER_LOADED, "huge.ppm ended %s", loader_state(loader));

    ui_invalidate(window_render(win));
    Frame* f = test_frame_capture(win, window_render(win));
    expect_screen_matches(win, f, 9, 0, 0, 1);
    test_frame_free(f);

    test_close_scene(win, scene);
    free(path);
}

static void t5_7_main_thread_never_blocks(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t5_7_main_thread_never_blocks_body(win);
    window_destroy(win);
}

/* T5.8 loader_is_reentrant: 50 navigations in a row leave one loaded item and
   no buffers behind. Every queued file takes far longer to decode than a key
   press takes, so no request other than the newest can finish before navigation
   overtakes it: exactly one decode reaches the screen. */
static void t5_8_loader_is_reentrant_body(Window* win)
{
    static const char* names[3] = { "exif_thumb.jpg", "huge.ppm", "preview.psd" };
    char* paths[61];
    const char* order[61];
    long long baseline;

    paths[0] = fixture_path("huge.ppm");
    order[0] = paths[0];
    for (int i = 1; i < 61; ++i) {
        paths[i] = fixture_path(names[i % 3]);
        order[i] = paths[i];
    }

    Frame* scene = empty_scene(win, 800, 600);
    vo_seed(window_view_order(win), order, 61, order[0]);

    render_show(window_render(win), order[0]);
    LoaderThread* loader = media_loader(split_side_a(render_split(window_render(win))));
    expect(loader != NULL, "no pipeline for huge.ppm: %s", util_last_error());
    expect(test_loader_wait_running(loader, 2000), "the loader thread never started huge.ppm");

    baseline = test_image_live_buffers();

    for (int i = 0; i < 50; ++i) {
        test_ui_send_key(win, VK_RIGHT);
        expect(render_split(window_render(win)) != NULL, "navigation %d produced no pipeline", i);
    }

    /* Every navigation replaced the pipeline before its decode finished: only
       the newest one is left, and only it can reach the screen. */
    expect(strcmp(split_side_a_path(render_split(window_render(win))), order[50]) == 0,
           "the pipeline on screen decodes %s, not %s",
           split_side_a_path(render_split(window_render(win))), order[50]);

    LoaderThread* last = media_loader(split_side_a(render_split(window_render(win))));
    expect(test_loader_wait_terminal(last, 4000), "the newest decode never finished");
    expect(test_loader_status(last) == LOADER_LOADED, "the newest decode ended %s", loader_state(last));

    /* The newest item publishes its stages in order: the embedded preview first,
       then the media. Each composite harvests one of them. */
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
    test_close_scene(win, scene);
}

static void t5_8_loader_is_reentrant(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t5_8_loader_is_reentrant_body(win);
    window_destroy(win);
}

/* A PSD's flattened preview plane is handed over before its channel planes are
   decoded: the preview is a real image, not a placeholder. */
static void t5_9_psd_preview_first_body(Window* win)
{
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
    /* Clipped to the media area: the whole area is covered by the preview. */
    int left, top, right, bottom, bright;
    int area = media_area_bottom(win);
    expect(ink_box(f, area, &left, &top, &right, &bottom, &bright) > 0,
           "the PSD preview painted nothing");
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

    test_close_scene(win, scene);
    free(path);
}

static void t5_9_psd_preview_first(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t5_9_psd_preview_first_body(win);
    window_destroy(win);
}

/* A decode the UI thread no longer wants publishes nothing: its stage is
   discarded with its pipeline, and only the pipeline on screen can hand one
   over. */
static void t5_10_no_stage_from_abandoned_pipeline_body(Window* win)
{
    char* a = fixture_path("huge.ppm");
    char* b = fixture_path("seed8.png");
    Frame* scene = empty_scene(win, 800, 600);

    render_show(window_render(win), a);
    LoaderThread* loader = media_loader(render_media(window_render(win)));
    expect(loader != NULL, "no pipeline for huge.ppm: %s", util_last_error());
    expect(test_loader_wait_running(loader, 2000), "the loader thread never started huge.ppm");
    expect(!test_loader_preview(loader), "a PPM has no embedded preview");

    long long buffers = test_image_live_buffers();

    /* Navigating away drops the pipeline mid-decode: nothing it read reaches
       the queue or the screen. */
    render_show(window_render(win), b);
    Media* item = render_media(window_render(win));
    expect(item != NULL, "navigating produced no item for seed8.png: %s", util_last_error());
    expect(test_media_wait_loaded(item, 2000), "seed8.png never finished loading");
    expect(test_loader_pending_stages(media_loader(item)) == 1, "the loaded item queued %d stages",
           test_loader_pending_stages(media_loader(item)));

    ui_invalidate(window_render(win));
    Frame* f = test_frame_capture(win, window_render(win));
    int w = 0, h = 0;
    test_media_image_size(render_media(window_render(win)), &w, &h);
    expect(w == 8 && h == 8, "the screen shows %dx%d; the file is 8x8", w, h);
    expect(strcmp(shown_path(win), b) == 0, "the screen shows %s", shown_path(win));
    expect_screen_matches(win, f, 1, 0, 0, 1);
    expect(test_image_live_buffers() == buffers + 1,
           "%d pixel buffers are live; the abandoned 48 MB decode produced none",
           (int)test_image_live_buffers());
    test_frame_free(f);

    test_close_scene(win, scene);
    free(a);
    free(b);
}

static void t5_10_no_stage_from_abandoned_pipeline(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t5_10_no_stage_from_abandoned_pipeline_body(win);
    window_destroy(win);
}

/* T5.11 overlay_by_nudge: only the loader's message makes the UI
   composite. The test never repaints after posting the request; the
   "Loading..." text appears and disappears through the loader's nudge. */
static void t5_11_overlay_comes_and_goes_by_nudge_body(Window* win)
{
    char* path = fixture_path("huge.ppm");        /* 8000x2000: far past 10 ms */
    Frame* scene = empty_scene(win, 800, 600);

    render_show(window_render(win), path);
    LoaderThread* loader = media_loader(render_media(window_render(win)));
    expect(loader != NULL, "no pipeline for huge.ppm: %s", util_last_error());

    Frame* before = test_frame_capture(win, window_render(win));               /* nothing but the background */
    expect(test_loader_wait_overlay(loader, 2000),
           "the 8000x2000 decode never passed the %d ms mark", LOADER_OVERLAY_MS);
    expect(test_loader_status(loader) == LOADER_RUNNING,
           "the decode is %s, so nothing is in flight to overlay",
           loader_state(loader));

    test_input_pump(win);                                  /* no ui_invalidate() at all */

    /* The media area is measured at the moment of the composite: while nothing
       is loaded the control bar is the window's shell. */
    int area = media_area_bottom(win);
    Frame* f = test_frame_capture(win, window_render(win));

    int left, top, right, bottom, ink, bright;
    expect(changed_box(before, f, area, &left, &top, &right, &bottom, &ink),
           "the two captures cannot be compared");
    expect(ink > 0, "the nudge repainted nothing: the media area is still empty");

    int tx, ty, tw, th;
    expect(overlay_text_box(win, f->w, area, &tx, &ty, &tw, &th),
           "the overlay text cannot be measured");
    expect(left >= tx - 1 && right <= tx + tw + 1 &&
           top >= ty - 1 && bottom <= ty + th + 1,
           "the ink spans columns %d..%d rows %d..%d; the centred \"Loading...\" cell "
           "is %d..%d, %d..%d", left, right, top, bottom, tx, tx + tw - 1, ty, ty + th - 1);

    ink_box(f, area, &left, &top, &right, &bottom, &bright);
    const Config* c = config();
    expect(bright * 5 >= 3 * (c->text_fg[0] + c->text_fg[1] + c->text_fg[2]),
           "the overlay ink peaks at %d, not near the text colour %d,%d,%d",
           bright, c->text_fg[0], c->text_fg[1], c->text_fg[2]);

    /* The frame the nudge painted is the frame the app composites. */
    ui_invalidate(window_render(win));
    Frame* forced = test_frame_capture(win, window_render(win));
    expect(frames_equal(f, forced), "the nudged frame differs from a forced composite");
    test_frame_free(forced);
    test_frame_free(f);

    /* The media arrives: the same nudge takes the overlay off. */
    expect(test_loader_wait_terminal(loader, 4000), "the 8000x2000 decode never finished");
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
    test_close_scene(win, scene);
    free(path);
}

static void t5_11_overlay_comes_and_goes_by_nudge(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t5_11_overlay_comes_and_goes_by_nudge_body(win);
    window_destroy(win);
}

/* T5.12 overlay_over_previous_media: the real GUI case - an item is already on
   screen, a slow decode comes up beside it, and only the loader's nudge can
   paint the overlay over it. Navigating on abandons that decode, and the
   overlay has to go away again without any further input. */
static void t5_12_overlay_over_previous_media_body(Window* win)
{
    char* shown  = fixture_path("seed64.png");
    char* slow   = fixture_path("huge.ppm");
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

    /* Navigation brings up the slow item: its decode runs and the overlay arms. */
    test_ui_send_key(win, VK_RIGHT);
    LoaderThread* second = media_loader(split_side_a(render_split(window_render(win))));
    expect(second != NULL, "navigation produced no pipeline for huge.ppm: %s", util_last_error());
    expect(test_loader_wait_overlay(second, 2000),
           "the 8000x2000 decode never passed the %d ms mark", LOADER_OVERLAY_MS);

    test_input_pump(win);                                  /* nothing but the nudge repaints */
    ui_invalidate(window_render(win));                                    /* the composite caught up with the pipeline */
    Frame* f = test_frame_capture(win, window_render(win));
    int area = media_area_bottom(win);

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
    test_ui_send_key(win, VK_RIGHT);
    Media* next = split_side_a(render_split(window_render(win)));
    expect(next != NULL, "the second navigation produced no item: %s", util_last_error());
    expect(test_media_wait_loaded(next, 2000), "seed8.png never finished loading");
    expect(!loader_overlay_armed(media_loader(next)), "a decode is still in flight for the item on screen");

    test_input_pump(win);
    ui_invalidate(window_render(win));                                    /* the composite caught up with the pipeline */
    Frame* g = test_frame_capture(win, window_render(win));
    area = media_area_bottom(win);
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
    test_close_scene(win, scene);
    free(shown);
    free(slow);
    free(tiny);
}

static void t5_12_overlay_over_previous_media(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t5_12_overlay_over_previous_media_body(win);
    window_destroy(win);
}

/* T5.13 pipelines_do_not_accumulate: a pipeline a navigation abandoned is gone -
   its decode stopped, its pixel buffers released, its worker back in the pool. */
static void t5_13_abandoned_pipelines_are_freed_body(Window* win)
{
    char* a = fixture_path("huge.ppm");
    char* b = fixture_path("seed64.png");
    const char* order[2] = { a, b };
    Frame* scene = empty_scene(win, 800, 600);

    vo_seed(window_view_order(win), order, 2, a);

    render_show(window_render(win), a);
    expect(test_loader_wait_running(media_loader(render_media(window_render(win))), 2000), "huge.ppm never started decoding");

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

    test_close_scene(win, scene);
    free(a);
    free(b);
}

static void t5_13_abandoned_pipelines_are_freed(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t5_13_abandoned_pipelines_are_freed_body(win);
    window_destroy(win);
}

/* T5.14 overlay_shadow: the overlay's glyphs carry a shadow whose ink stands
   away from the text colour. Setting the display background to the text colour
   makes the glyphs themselves invisible, so the only ink in the area is the
   shadow - one pixel down and right of the text box. */
static void t5_14_overlay_shadow_body(Window* win)
{
    test_config_set_colour("text-color", 120, 120, 120);
    test_config_set_colour("display-background", 120, 120, 120);

    const Config* c = config();
    int sr, sg, sb;
    media_overlay_shadow_rgb(&sr, &sg, &sb);
    int text_lum   = (c->text_fg[0] * 299 + c->text_fg[1] * 587 + c->text_fg[2] * 114) / 1000;
    int shadow_lum = (sr * 299 + sg * 587 + sb * 114) / 1000;
    expect(abs(text_lum - shadow_lum) >= 128,
           "the shadow ink %d,%d,%d does not contrast the text colour %d,%d,%d",
           sr, sg, sb, c->text_fg[0], c->text_fg[1], c->text_fg[2]);

    char* path = fixture_path("huge.ppm");        /* 8000x2000: far past 10 ms */
    Frame* scene = empty_scene(win, 800, 600);
    render_show(window_render(win), path);
    LoaderThread* loader = media_loader(render_media(window_render(win)));

    expect(loader != NULL, "no pipeline for huge.ppm: %s", util_last_error());
    expect(test_loader_wait_overlay(loader, 2000),
           "the 8000x2000 decode never passed the %d ms mark", LOADER_OVERLAY_MS);

    ui_invalidate(window_render(win));
    Frame* f = test_frame_capture(win, window_render(win));
    int area = media_area_bottom(win);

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
    expect(bright >= (sr + sg + sb) * 3 / 4,
           "the shadow ink peaks at %d, not near %d,%d,%d", bright, sr, sg, sb);

    test_frame_free(f);
    expect(test_loader_wait_terminal(loader, 4000), "the 8000x2000 decode never finished");
    expect(!loader_overlay_armed(loader), "the overlay is still armed once the media is loaded");
    ui_invalidate(window_render(win));
    f = test_frame_capture(win, window_render(win));
    int cl, ct, cr, cb, lum;
    ink = ink_box(f, area, &cl, &ct, &cr, &cb, &lum);
    expect(ink > 0 && cl <= left - 1 && ct <= top - 1,
           "the media did not replace the overlay: ink still spans %d..%d, %d..%d",
           left, right, top, bottom);
    test_frame_free(f);

    test_close_scene(win, scene);
    free(path);
}

static void t5_14_overlay_shadow(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t5_14_overlay_shadow_body(win);
    window_destroy(win);
}

/* T5.15 title_names_the_item: the title bar names the file whose decode has just
   started, long before its pixels reach the screen. */
static void t5_15_title_names_the_item_body(Window* win)
{
    char* shown  = fixture_path("seed64.png");
    char* coming = fixture_path("huge.ppm");
    Frame* scene = empty_scene(win, 800, 600);
    char* title;

    render_show(window_render(win), shown);
    expect(test_media_wait_loaded(render_media(window_render(win)), 2000), "seed64.png never finished loading");
    ui_invalidate(window_render(win));                       /* seed64.png lands on the screen */
    title = test_window_title(win);
    expect(strcmp(title, "seed64.png") == 0,
           "the title reads \"%s\" for the item on screen", title);
    free(title);

    render_show(window_render(win), coming);
    LoaderThread* loader = media_loader(split_side_a(render_split(window_render(win))));
    expect(loader != NULL, "no pipeline for huge.ppm: %s", util_last_error());
    expect(test_loader_wait_running(loader, 2000), "the loader thread never picked up huge.ppm");
    expect(test_loader_status(loader) == LOADER_RUNNING,
           "huge.ppm is %s when the title is checked", loader_state(loader));

    title = test_window_title(win);
    expect(strcmp(title, "huge.ppm") == 0,
           "the title reads \"%s\" while huge.ppm is being decoded", title);
    free(title);

    /* The media on screen is still the previous one. */
    ui_invalidate(window_render(win));
    int w = 0, h = 0;
    test_media_image_size(render_media(window_render(win)), &w, &h);
    expect(w == 64 && h == 64, "the screen switched to %dx%d before huge.ppm decoded", w, h);

    expect(test_loader_wait_terminal(loader, 4000), "huge.ppm never finished");
    title = test_window_title(win);
    expect(strcmp(title, "huge.ppm") == 0,
           "the title reads \"%s\" once the decode is over", title);
    free(title);

    /* The media object is emptied, the pipeline is not: the title keeps naming
       the item. Only an empty pipeline shows the message the media area carries. */
    test_media_clear(render_media(window_render(win)));
    title = test_window_title(win);
    expect(strcmp(title, "huge.ppm") == 0,
           "the title reads \"%s\" while the pipeline holds huge.ppm", title);
    free(title);

    render_clear_display(window_render(win));
    title = test_window_title(win);
    expect(strcmp(title, "no media loaded") == 0,
           "the title reads \"%s\" with no pipeline at all", title);
    free(title);

    test_close_scene(win, scene);
    free(shown);
    free(coming);
}

static void t5_15_title_names_the_item(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t5_15_title_names_the_item_body(win);
    window_destroy(win);
}

/* T5.16 two_media_objects: a Media owns its decode thread, its queue and its
   stages. Two of them run side by side and know nothing about each other. */
static void t5_16_two_loader_objects_are_independent_body(Window* win)
{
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

    expect(test_loader_status(l1) == LOADER_LOADED, "seed64.png ended %s on the first item",
           loader_state(l1));
    expect(test_loader_status(l2) == LOADER_LOADED, "seed8.png ended %s on the second item",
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
    expect(test_loader_status(l2) == LOADER_LOADED, "the second item became %s", loader_state(l2));
    expect(media_has_pixels(second), "the second item lost its pixels");

    media_destroy(second);

    free(a_path);
    free(b_path);
}

static void t5_16_two_loader_objects_are_independent(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t5_16_two_loader_objects_are_independent_body(win);
    window_destroy(win);
}

const Test phase5_tests[] = {
    { "T5.1", "thumbnail_first", t5_1_thumbnail_first },
    { "T5.2", "loading_overlay", t5_2_loading_overlay },
    { "T5.3", "no_overlay_for_fast", t5_3_no_overlay_for_fast },
    { "T5.4", "previous_stays", t5_4_previous_stays },
    { "T5.5", "cancel_on_navigate", t5_5_cancel_on_navigate },
    { "T5.6", "zoom_survives_promotion", t5_6_zoom_survives_promotion },
    { "T5.7", "main_thread_never_blocks", t5_7_main_thread_never_blocks },
    { "T5.8", "loader_is_reentrant", t5_8_loader_is_reentrant },
    { "T5.9", "psd_preview_first", t5_9_psd_preview_first },
    { "T5.10", "no_stage_from_abandoned_pipeline", t5_10_no_stage_from_abandoned_pipeline },
    { "T5.11", "overlay_by_nudge", t5_11_overlay_comes_and_goes_by_nudge },
    { "T5.12", "overlay_over_previous_media", t5_12_overlay_over_previous_media },
    { "T5.13", "abandoned_pipelines_are_freed", t5_13_abandoned_pipelines_are_freed },
    { "T5.14", "overlay_shadow", t5_14_overlay_shadow },
    { "T5.15", "title_names_the_item", t5_15_title_names_the_item },
    { "T5.16", "loader_objects_are_independent", t5_16_two_loader_objects_are_independent },
    { NULL, NULL, NULL },   /* end of table */
};
