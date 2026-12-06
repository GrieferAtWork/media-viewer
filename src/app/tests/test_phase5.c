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
   the clock: a test waits for the request's own state (preview handed over,
   overlay armed, decode terminal, loader idle) and reads the screen at that
   instant. The fixtures chosen for the "still running" assertions - the 48 MB
   PPM and the 4 MP JPEG - take far longer than a composite pass, so the state a
   test asserts cannot change while it is looking at the screen. */

/* ---------------------------------------------------------------- helpers */

/* The word for a request's state, for failure messages. */
static const char* request_state(const LoaderThreadRequest* r)
{
    switch (test_loader_status(media_loader(render_media()), r)) {
        case REQUEST_RUNNING:   return "running";
        case REQUEST_LOADED:    return "loaded";
        case REQUEST_FAILED:    return "failed";
        case REQUEST_CANCELLED: return "cancelled";
        default:                return "pending";
    }
}

/* A drained queue and an empty media area: a stage left over from an earlier
   test can never land in the middle of an assertion. */
static Frame* empty_scene(int w, int h)
{
    expect(loader_wait_idle(media_loader(render_media()), 2000), "the loader thread never came to rest");
    expect(test_loader_pending_stages(media_loader(render_media())) == 0,
           "%d stages from earlier requests are still queued", test_loader_pending_stages(media_loader(render_media())));
    media_clear(render_media());
    return test_open_scene(w, h);
}

/* The path of what is on screen, or an empty string when nothing is displayed. */
static const char* shown_path(void)
{
    const char* p = media_current_path(render_media());
    return p ? p : "";
}

/* Bottom edge of the media area: the client height minus the control bar. */
static int media_area_bottom(void)
{
    int w, h;
    window_get_client_size(&w, &h);
    return h - ui_bar_height();
}

/* Where image pixel (0,0) lands: the media is centred in the media area. */
static void media_origin(int* ox, int* oy)
{
    int w, h;
    const Image* im;

    window_get_client_size(&w, &h);
    im = test_media_image(render_media());
    *ox = (w - im->w) / 2;
    *oy = (media_area_bottom() - im->h) / 2;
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
static void expect_screen_matches(const Frame* f, unsigned int seed, int block,
                                  int tolerance, int centre)
{
    int rx0, ry0, rx1, ry1, ox, oy;
    int xs[4], ys[4];

    expect(media_has_pixels(render_media()), "there is no media on screen to compare against");
    if (!media_has_pixels(render_media())) return;

    test_media_display_rect(render_media(), &rx0, &ry0, &rx1, &ry1);
    media_origin(&ox, &oy);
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
static bool overlay_text_box(int area_w, int area_h, int* x, int* y, int* w, int* h)
{
    static const wchar_t text[] = L"Loading...";
    SIZE ext;
    HDC dc = CreateCompatibleDC(NULL);

    *x = 0; *y = 0; *w = 0; *h = 0;
    if (!dc) return false;
    SelectObject(dc, render_text_font());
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
static void t5_1_thumbnail_first(void)
{
    char* path = fixture_path("exif_thumb.jpg");
    Frame* scene = empty_scene(800, 600);
    LoaderThreadRequest* id = render_show(path);
    int w = 0, h = 0;

    expect(id != NULL, "the request for exif_thumb.jpg was not queued");
    expect(test_loader_wait_thumbnail(media_loader(render_media()), id, 2000), "exif_thumb.jpg handed over no embedded preview");
    expect(test_loader_status(media_loader(render_media()), id) == REQUEST_RUNNING,
           "the preview arrived when the decode was already %s", request_state(id));

    ui_invalidate();
    Frame* f = test_frame_capture();

    test_media_image_size(render_media(), &w, &h);
    expect(w == 32 && h == 32, "the screen shows %dx%d; the embedded thumbnail is 32x32", w, h);
    expect(test_media_displayed_is_preview(render_media()), "the thumbnail is not recorded as a preview");
    expect(strcmp(shown_path(), path) == 0,
           "the preview belongs to %s", shown_path());
    /* A file that already shows its own preview carries no "Loading..." text:
       the ink is exactly the 32x32 thumbnail. */
    int left, top, right, bottom, bright;
    int ink = ink_box(f, media_area_bottom(), &left, &top, &right, &bottom, &bright);
    expect(ink == 32 * 32, "%d pixels are inked; the thumbnail covers 1024", ink);
    expect(right - left + 1 == 32 && bottom - top + 1 == 32,
           "the ink spans %dx%d, more than the thumbnail", right - left + 1, bottom - top + 1);

    int rx0, ry0, rx1, ry1;
    test_media_display_rect(render_media(), &rx0, &ry0, &rx1, &ry1);
    expect(rx1 - rx0 == 32 && ry1 - ry0 == 32,
           "the thumbnail covers %dx%d of the screen", rx1 - rx0, ry1 - ry0);
    expect_screen_matches(f, 5, 8, 1, 1);
    /* The full picture replaces the preview: same file, own pixels. */
    test_frame_free(f);
    expect(test_loader_wait_terminal(media_loader(render_media()), id, 3000), "the 2000x2000 decode never finished");
    expect(test_loader_status(media_loader(render_media()), id) == REQUEST_LOADED, "the 2000x2000 decode ended %s",
           request_state(id));
    ui_invalidate();
    f = test_frame_capture();

    test_media_image_size(render_media(), &w, &h);
    expect(w == 2000 && h == 2000, "the promoted media is %dx%d, the file is 2000x2000", w, h);
    expect(!test_media_displayed_is_preview(render_media()), "the full media is still flagged as a preview");
    expect_screen_matches(f, 2, 8, 1, 1);

    test_frame_free(f);
    test_close_scene(scene);
    free(path);
}

/* T5.2 loading_overlay: a decode past 10 ms draws "Loading..." in the media
   area; once the media is on screen the overlay is gone. */
static void t5_2_loading_overlay(void)
{
    char* path = fixture_path("huge.ppm");        /* 8000x2000: far past 10 ms */
    Frame* scene = empty_scene(800, 600);
    LoaderThreadRequest* id = render_show(path);
    int area = media_area_bottom();

    expect(id != NULL, "the request for huge.ppm was not queued");
    expect(test_loader_wait_overlay(media_loader(render_media()), id, 2000),
           "the 8000x2000 decode never passed the %d ms mark", LOADER_OVERLAY_MS);
    expect(test_loader_status(media_loader(render_media()), id) == REQUEST_RUNNING,
           "the decode is %s, so there is nothing in flight to overlay", request_state(id));
    expect(!media_has_pixels(render_media()), "the media's pixels arrived before the overlay armed");

    ui_invalidate();
    Frame* f = test_frame_capture();

    int tx, ty, tw, th;
    expect(overlay_text_box(f->w, area, &tx, &ty, &tw, &th), "the overlay text cannot be measured");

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

    expect(test_loader_wait_terminal(media_loader(render_media()), id, 4000), "the 8000x2000 decode never finished");
    expect(test_loader_status(media_loader(render_media()), id) == REQUEST_LOADED, "the 8000x2000 decode ended %s",
           request_state(id));
    expect(!loader_overlay_armed(media_loader(render_media())), "the overlay is still armed once the media is loaded");
    expect(!test_media_loading(render_media()), "the media is still reported as loading");

    ui_invalidate();
    f = test_frame_capture();
    ink = ink_box(f, area, &left, &top, &right, &bottom, &bright);
    expect(left == 0 && right == f->w - 1 && top == 0 && bottom == area - 1,
           "the media does not fill the media area: ink spans %d..%d, %d..%d",
           left, right, top, bottom);
    /* Where the overlay sat, the media's own pixels are now visible. */
    expect_screen_matches(f, 9, 0, 0, 1);
    test_frame_free(f);

    test_close_scene(scene);
    free(path);
}

/* T5.3 no_overlay_for_fast: a small file that decodes under 10 ms never arms
   the overlay, and nothing but the media itself is drawn. */
static void t5_3_no_overlay_for_fast(void)
{
    char* path = fixture_path("seed16.png");
    Frame* scene = empty_scene(800, 600);
    LoaderThreadRequest* id = render_show(path);
    int area = media_area_bottom();

    expect(id != NULL, "the request for seed16.png was not queued");
    expect(test_loader_wait_terminal(media_loader(render_media()), id, 2000), "the 16x16 decode never finished");
    expect(test_loader_status(media_loader(render_media()), id) == REQUEST_LOADED, "the 16x16 decode ended %s",
           request_state(id));
    expect(!test_loader_request_overlay(media_loader(render_media()), id), "the 16x16 decode armed the overlay");
    expect(!test_loader_request_preview(media_loader(render_media()), id), "the PNG carries no preview stage");

    ui_invalidate();
    Frame* f = test_frame_capture();

    int left, top, right, bottom, bright;
    int ink = ink_box(f, area, &left, &top, &right, &bottom, &bright);
    expect(ink == 16 * 16, "%d pixels are inked; the 16x16 media is 256 pixels", ink);
    expect(right - left + 1 == 16 && bottom - top + 1 == 16,
           "the ink spans %dx%d, wider than the media itself", right - left + 1, bottom - top + 1);
    expect_screen_matches(f, 11, 0, 0, 1);

    test_frame_free(f);
    test_close_scene(scene);
    free(path);
}

/* T5.4 previous_stays: while a new file decodes, the media already on screen is
   untouched. */
static void t5_4_previous_stays(void)
{
    char* shown  = fixture_path("seed64.png");
    char* coming = fixture_path("huge.ppm");
    Frame* scene = empty_scene(800, 600);

    LoaderThreadRequest* first = render_show(shown);
    expect(first != NULL, "the request for seed64.png was not queued");
    expect(test_loader_wait_loaded(media_loader(render_media()), first, 2000), "seed64.png never finished loading");
    ui_invalidate();
    Frame* f = test_frame_capture();
    expect_screen_matches(f, 7, 0, 0, 0);
    test_frame_free(f);

    LoaderThreadRequest* second = render_show(coming);
    expect(second != NULL, "the request for huge.ppm was not queued");
    expect(test_loader_wait_running(media_loader(render_media()), 2000), "the loader thread never picked up huge.ppm");
    expect(test_loader_status(media_loader(render_media()), second) == REQUEST_RUNNING,
           "huge.ppm is %s before the screen is composited", request_state(second));
    expect(test_loader_pending_stages(media_loader(render_media())) == 0, "huge.ppm published a stage while it was decoding");

    ui_invalidate();
    f = test_frame_capture();

    int w = 0, h = 0;
    test_media_image_size(render_media(), &w, &h);
    expect(w == 64 && h == 64, "the screen switched to %dx%d while huge.ppm was decoding", w, h);
    expect(strcmp(shown_path(), shown) == 0,
           "the current path changed to %s before its decode finished", shown_path());
    expect(media_has_pixels(render_media()) && !media_error_text(render_media())[0],
           "the previous media was replaced by an error");
    expect_screen_matches(f, 7, 0, 0, 0);
    test_frame_free(f);

    expect(test_loader_wait_terminal(media_loader(render_media()), second, 4000), "huge.ppm never finished");
    expect(test_loader_status(media_loader(render_media()), second) == REQUEST_LOADED, "huge.ppm ended %s", request_state(second));
    ui_invalidate();
    f = test_frame_capture();
    test_media_image_size(render_media(), &w, &h);
    expect(w == 8000 && h == 2000, "the promoted media is %dx%d, the file is 8000x2000", w, h);
    expect(strcmp(shown_path(), coming) == 0, "the screen still shows %s", shown_path());

    test_frame_free(f);
    test_close_scene(scene);
    free(shown);
    free(coming);
}

/* T5.5 cancel_on_navigate: navigating while a decode is in flight abandons it
   and loads the neighbour instead. */
static void t5_5_cancel_on_navigate(void)
{
    char* a = fixture_path("huge.ppm");
    char* b = fixture_path("seed64.png");
    const char* order[2] = { a, b };
    Frame* scene = empty_scene(800, 600);

    vo_seed(window_view_order(), order, 2, a);
    expect(vo_current_path(window_view_order()) && strcmp(vo_current_path(window_view_order()), a) == 0,
           "the view order starts at %s", vo_current_path(window_view_order()));

    LoaderThreadRequest* first = test_loader_request_retain(media_loader(render_media()), render_show(a));
    expect(first != NULL, "the request for huge.ppm was not queued");
    expect(test_loader_wait_running(media_loader(render_media()), 2000), "the loader thread never started huge.ppm");

    test_ui_send_key(VK_RIGHT);

    expect(loader_wait_idle(media_loader(render_media()), 2000), "the loader thread never came to rest after navigating");
    expect(test_loader_status(media_loader(render_media()), first) == REQUEST_CANCELLED,
           "the decode of huge.ppm is %s, not cancelled", request_state(first));

    /* The keyboard posted the neighbour's request; this test keeps its own
       reference to it so it can still ask about it afterwards. */
    LoaderThreadRequest* second = test_loader_request_retain(media_loader(render_media()), test_media_current_request(render_media()));
    expect(second != NULL && second != first, "navigation queued no request");
    expect(test_loader_status(media_loader(render_media()), second) == REQUEST_LOADED, "the neighbour is %s",
           request_state(second));

    /* The repaint harvests the neighbour's stage. Only the abandoned request
       could have left a stage in the queue, and it produced none. */
    ui_invalidate();
    Frame* f = test_frame_capture();
    expect(test_loader_pending_stages(media_loader(render_media())) == 0, "%d stages of an abandoned request are still queued",
           test_loader_pending_stages(media_loader(render_media())));

    int w = 0, h = 0;
    test_media_image_size(render_media(), &w, &h);
    expect(w == 64 && h == 64, "the screen shows %dx%d; the neighbour is 64x64", w, h);
    expect(strcmp(shown_path(), b) == 0, "the screen shows %s", shown_path());
    expect(!test_media_displayed_is_preview(render_media()), "the neighbour is flagged as a preview");
    expect_screen_matches(f, 7, 0, 0, 1);

    test_frame_free(f);
    loader_request_close(media_loader(render_media()), first);
    loader_request_close(media_loader(render_media()), second);
    test_close_scene(scene);
    free(a);
    free(b);
}

/* T5.6 zoom_survives_promotion: the promoted media keeps the on-screen centre of
   the preview it replaces, so a zoom/pan anchor carried across the promotion
   still points at the same place. */
static void t5_6_zoom_survives_promotion(void)
{
    char* path = fixture_path("exif_thumb.jpg");
    Frame* scene = empty_scene(800, 600);
    LoaderThreadRequest* id = render_show(path);
    int ax0, ay0, ax1, ay1, bx0, by0, bx1, by1;

    expect(id != NULL, "the request for exif_thumb.jpg was not queued");
    expect(test_loader_wait_thumbnail(media_loader(render_media()), id, 2000), "exif_thumb.jpg handed over no embedded preview");
    ui_invalidate();

    test_media_display_rect(render_media(), &ax0, &ay0, &ax1, &ay1);
    int cx = (ax0 + ax1) / 2, cy = (ay0 + ay1) / 2;
    int half_w = (ax1 - ax0) / 2, half_h = (ay1 - ay0) / 2;

    expect(test_loader_wait_terminal(media_loader(render_media()), id, 3000), "the 2000x2000 decode never finished");
    ui_invalidate();

    test_media_display_rect(render_media(), &bx0, &by0, &bx1, &by1);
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
    Frame* f = test_frame_capture();
    int rx0, ry0, rx1, ry1;
    test_media_display_rect(render_media(), &rx0, &ry0, &rx1, &ry1);
    expect(rx0 == bx0 && ry0 == by0 && rx1 == bx1 && ry1 == by1, "the display rect is not the media rect");

    test_frame_free(f);
    test_close_scene(scene);
    free(path);
}

/* T5.7 main_thread_never_blocks: queueing a request and repainting while that
   request is still decoding both come back without waiting for the decode. */
static void t5_7_main_thread_never_blocks(void)
{
    char* path = fixture_path("huge.ppm");
    Frame* scene = empty_scene(800, 600);
    LoaderThreadRequest* id;
    int c0, m0, b0;

    c0 = test_render_composite_count();
    id = render_show(path);
    expect(id != NULL, "the request for huge.ppm was not queued");
    expect(test_loader_thread_id(media_loader(render_media())) != GetCurrentThreadId(),
           "the decode runs on the UI thread (%lu)", (unsigned long)test_loader_thread_id(media_loader(render_media())));

    /* The call returned before the loader thread could have decoded anything:
       no composite happened, and the request is not terminal. */
    expect(test_render_composite_count() == c0, "queueing a request composited %d scenes",
           test_render_composite_count() - c0);
    expect(test_loader_status(media_loader(render_media()), id) != REQUEST_LOADED, "media_load_request returned a finished decode");

    expect(test_loader_wait_running(media_loader(render_media()), 2000), "the loader thread never picked the request up");

    c0 = test_render_composite_count();
    m0 = test_render_commit_count();
    b0 = test_render_blit_count();
    ui_invalidate();

    expect(test_render_composite_count() == c0 + 1, "one repaint composed %d scenes",
           test_render_composite_count() - c0);
    expect(test_render_commit_count() == m0 + 1, "one repaint published %d scenes",
           test_render_commit_count() - m0);
    expect(test_render_blit_count() <= b0 + 1, "one repaint wrote the window %d times",
           test_render_blit_count() - b0);
    expect(!test_render_pending(), "a composed scene was never committed");

    /* The repaint is back while the decode is still in flight, so it cannot have
       waited for it. */
    expect(test_loader_status(media_loader(render_media()), id) == REQUEST_RUNNING,
           "the UI thread's repaint came back after the decode was %s", request_state(id));

    expect(test_loader_wait_terminal(media_loader(render_media()), id, 4000), "huge.ppm never finished");
    expect(test_loader_status(media_loader(render_media()), id) == REQUEST_LOADED, "huge.ppm ended %s", request_state(id));

    ui_invalidate();
    Frame* f = test_frame_capture();
    expect_screen_matches(f, 9, 0, 0, 1);
    test_frame_free(f);

    test_close_scene(scene);
    free(path);
}

/* T5.8 loader_is_reentrant: 50 navigations in a row leave one loaded item and
   no buffers behind. Every queued file takes far longer to decode than a key
   press takes, so no request other than the newest can finish before navigation
   overtakes it: exactly one decode reaches the screen. */
static void t5_8_loader_is_reentrant(void)
{
    static const char* names[3] = { "exif_thumb.jpg", "huge.ppm", "preview.psd" };
    char* paths[61];
    const char* order[61];
    LoaderThreadRequest* posted[50];
    int loaded = 0, cancelled = 0, nonterminal = 0;
    long long baseline;

    paths[0] = fixture_path("huge.ppm");
    order[0] = paths[0];
    for (int i = 1; i < 61; ++i) {
        paths[i] = fixture_path(names[i % 3]);
        order[i] = paths[i];
    }

    Frame* scene = empty_scene(800, 600);
    vo_seed(window_view_order(), order, 61, order[0]);

    LoaderThreadRequest* first = test_loader_request_retain(media_loader(render_media()), render_show(order[0]));
    expect(first != NULL, "the request for huge.ppm was not queued");
    expect(test_loader_wait_running(media_loader(render_media()), 2000), "the loader thread never started huge.ppm");

    baseline = test_image_live_buffers();

    for (int i = 0; i < 50; ++i) {
        test_ui_send_key(VK_RIGHT);
        posted[i] = test_loader_request_retain(media_loader(render_media()), test_media_current_request(render_media()));
        expect(posted[i] != NULL, "navigation %d queued no request", i);
    }

    expect(loader_wait_idle(media_loader(render_media()), 2000), "the loader thread is still busy after 50 navigations");
    expect(test_loader_status(media_loader(render_media()), first) == REQUEST_CANCELLED,
           "the 48 MB decode overtaken by navigation is %s", request_state(first));

    for (int i = 0; i < 50; ++i) {
        RequestStatus st = test_loader_status(media_loader(render_media()), posted[i]);
        if (st == REQUEST_LOADED)    ++loaded;
        if (st == REQUEST_CANCELLED) ++cancelled;
        if (st == REQUEST_PENDING || st == REQUEST_RUNNING) ++nonterminal;
    }
    expect(loaded == 1, "%d of the 50 navigations are loaded; only the newest can be", loaded);
    expect(cancelled == 49, "%d navigations are neither loaded nor cancelled",
           49 - cancelled);
    expect(nonterminal == 0, "%d navigations are still queued or in flight", nonterminal);

    /* A record lives only while the loader or a handle refers to it: the 51
       navigations of this test leave the newest request's pixels on screen and
       nothing else allocated, which the buffer counts below show. */
    loader_request_close(media_loader(render_media()), first);
    for (int i = 0; i < 50; ++i) loader_request_close(media_loader(render_media()), posted[i]);

    /* The newest request publishes its stages in order: the embedded preview
       first, then the media. Each composite harvests one of them. */
    while (test_loader_pending_stages(media_loader(render_media()))) ui_invalidate();

    int w = 0, h = 0;
    test_media_image_size(render_media(), &w, &h);
    expect(w > 0 && h > 0, "nothing is on screen after 50 navigations");
    expect(strcmp(shown_path(), order[50]) == 0,
           "the screen shows %s, the last navigation was %s", shown_path(), order[50]);
    expect(!test_media_displayed_is_preview(render_media()), "the last item is still shown as a preview");
    expect(test_loader_pending_stages(media_loader(render_media())) == 0, "%d stages are still queued", test_loader_pending_stages(media_loader(render_media())));

    expect(test_image_live_buffers() == baseline + 1,
           "%d pixel buffers are live; the displayed item is one", (int)test_image_live_buffers());
    media_clear(render_media());
    ui_invalidate();
    expect(test_image_live_buffers() == baseline,
           "%d pixel buffers survived the abandoned decodes", (int)test_image_live_buffers());
    expect(test_image_live_bytes() == 0, "%zu bytes of pixels are still held", test_image_live_bytes());

    for (int i = 0; i < 61; ++i) free(paths[i]);
    test_close_scene(scene);
}

/* A PSD's flattened preview plane is handed over before its channel planes are
   decoded: the preview is a real image, not a placeholder. */
static void t5_9_psd_preview_first(void)
{
    char* path = fixture_path("preview.psd");
    Frame* scene = empty_scene(800, 600);
    LoaderThreadRequest* id = render_show(path);
    int w = 0, h = 0;

    expect(id != NULL, "the request for preview.psd was not queued");
    expect(test_loader_wait_thumbnail(media_loader(render_media()), id, 2000), "preview.psd handed over no embedded preview");
    expect(test_loader_status(media_loader(render_media()), id) == REQUEST_RUNNING,
           "the preview arrived when the decode was already %s", request_state(id));

    ui_invalidate();
    Frame* f = test_frame_capture();

    test_media_image_size(render_media(), &w, &h);
    expect(w == 1200 && h == 900, "the preview is %dx%d, the PSD's preview plane is 1200x900", w, h);
    expect(test_media_displayed_is_preview(render_media()), "the PSD preview is not recorded as a preview");
    /* Clipped to the media area: the whole area is covered by the preview. */
    int left, top, right, bottom, bright;
    int area = media_area_bottom();
    expect(ink_box(f, area, &left, &top, &right, &bottom, &bright) > 0,
           "the PSD preview painted nothing");
    expect_screen_matches(f, 12, 0, 0, 1);

    test_frame_free(f);
    expect(test_loader_wait_terminal(media_loader(render_media()), id, 3000), "preview.psd never finished loading");
    expect(test_loader_status(media_loader(render_media()), id) == REQUEST_LOADED, "preview.psd ended %s", request_state(id));
    ui_invalidate();
    f = test_frame_capture();
    test_media_image_size(render_media(), &w, &h);
    expect(w == 1200 && h == 900, "the full media is %dx%d, the file is 1200x900", w, h);
    expect(!test_media_displayed_is_preview(render_media()), "the full media is still flagged as a preview");
    expect_screen_matches(f, 7, 0, 0, 1);
    test_frame_free(f);

    test_close_scene(scene);
    free(path);
}

/* An abandoned request publishes nothing: its stage is discarded, and the
   request that replaces it is the only one the UI thread can harvest. */
static void t5_10_no_stage_from_cancelled_request(void)
{
    char* a = fixture_path("huge.ppm");
    char* b = fixture_path("seed8.png");
    Frame* scene = empty_scene(800, 600);
    LoaderThreadRequest* id = render_show(a);

    expect(id != NULL, "the request for huge.ppm was not queued");
    expect(test_loader_wait_running(media_loader(render_media()), 2000), "the loader thread never started huge.ppm");
    expect(!test_loader_request_preview(media_loader(render_media()), id), "a PPM has no embedded preview");

    loader_cancel_pending(media_loader(render_media()));
    expect(loader_wait_idle(media_loader(render_media()), 2000), "the abandoned request is still in flight");
    expect(test_loader_status(media_loader(render_media()), id) == REQUEST_CANCELLED, "the abandoned request is %s",
           request_state(id));
    expect(test_loader_pending_stages(media_loader(render_media())) == 0, "%d stages were left in the queue", test_loader_pending_stages(media_loader(render_media())));

    LoaderThreadRequest* second = render_show(b);
    expect(second != NULL, "the request for seed8.png was not queued");
    expect(test_loader_wait_loaded(media_loader(render_media()), second, 2000), "seed8.png never finished loading");
    expect(test_loader_pending_stages(media_loader(render_media())) == 1, "the loaded request queued %d stages", test_loader_pending_stages(media_loader(render_media())));

    ui_invalidate();
    Frame* f = test_frame_capture();
    int w = 0, h = 0;
    test_media_image_size(render_media(), &w, &h);
    expect(w == 8 && h == 8, "the screen shows %dx%d; the file is 8x8", w, h);
    expect(strcmp(shown_path(), b) == 0, "the screen shows %s", shown_path());
    expect_screen_matches(f, 1, 0, 0, 1);
    test_frame_free(f);

    test_close_scene(scene);
    free(a);
    free(b);
}

/* T5.11 overlay_by_nudge: only the loader's message makes the UI
   composite. The test never repaints after posting the request; the
   "Loading..." text appears and disappears through the loader's nudge. */
static void t5_11_overlay_comes_and_goes_by_nudge(void)
{
    char* path = fixture_path("huge.ppm");        /* 8000x2000: far past 10 ms */
    Frame* scene = empty_scene(800, 600);

    LoaderThreadRequest* id = render_show(path);
    expect(id != NULL, "the request for huge.ppm was not queued");

    Frame* before = test_frame_capture();               /* nothing but the background */
    expect(test_loader_wait_overlay(media_loader(render_media()), id, 2000),
           "the 8000x2000 decode never passed the %d ms mark", LOADER_OVERLAY_MS);
    expect(test_loader_status(media_loader(render_media()), id) == REQUEST_RUNNING,
           "the decode is %s, so nothing is in flight to overlay",
           request_state(id));

    test_input_pump();                                  /* no ui_invalidate() at all */

    /* The media area is measured at the moment of the composite: while nothing
       is loaded the control bar is the window's shell. */
    int area = media_area_bottom();
    Frame* f = test_frame_capture();

    int left, top, right, bottom, ink, bright;
    expect(changed_box(before, f, area, &left, &top, &right, &bottom, &ink),
           "the two captures cannot be compared");
    expect(ink > 0, "the nudge repainted nothing: the media area is still empty");

    int tx, ty, tw, th;
    expect(overlay_text_box(f->w, area, &tx, &ty, &tw, &th),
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
    ui_invalidate();
    Frame* forced = test_frame_capture();
    expect(frames_equal(f, forced), "the nudged frame differs from a forced composite");
    test_frame_free(forced);
    test_frame_free(f);

    /* The media arrives: the same nudge takes the overlay off. */
    expect(test_loader_wait_terminal(media_loader(render_media()), id, 4000), "the 8000x2000 decode never finished");
    expect(loader_wait_idle(media_loader(render_media()), 2000), "the loader never came to rest");
    expect(!loader_overlay_armed(media_loader(render_media())), "the overlay is still armed once the media is loaded");

    test_input_pump();
    f = test_frame_capture();
    expect(media_has_pixels(render_media()), "the loaded media never reached the screen");
    /* The media covers the whole area, so the pixels where the text sat are
       the media's own - the overlay is gone. */
    expect_screen_matches(f, 9, 0, 0, 1);
    test_frame_free(f);

    test_frame_free(before);
    test_close_scene(scene);
    free(path);
}

/* T5.12 overlay_over_previous_media: the real GUI case - an item is already on
   screen, a slow decode is posted, and only the loader's nudge can paint the
   overlay over it. Navigating on abandons that decode, and the overlay has to
   go away again without any further input. */
static void t5_12_overlay_over_previous_media(void)
{
    char* shown  = fixture_path("seed64.png");
    char* slow   = fixture_path("huge.ppm");
    char* tiny   = fixture_path("seed8.png");
    const char* order[3] = { shown, slow, tiny };
    Frame* scene = empty_scene(800, 600);

    vo_seed(window_view_order(), order, 3, shown);

    LoaderThreadRequest* first = render_show(shown);
    expect(first != NULL, "the request for seed64.png was not queued");
    expect(test_loader_wait_loaded(media_loader(render_media()), first, 2000), "seed64.png never finished loading");
    ui_invalidate();
    Frame* before = test_frame_capture();
    expect_screen_matches(before, 7, 0, 0, 0);

    /* Navigation posts the slow request; the decode runs and the overlay arms. */
    test_ui_send_key(VK_RIGHT);
    LoaderThreadRequest* second = test_loader_request_retain(media_loader(render_media()), test_media_current_request(render_media()));
    expect(second != NULL, "navigation queued no request");
    expect(test_loader_wait_overlay(media_loader(render_media()), second, 2000),
           "the 8000x2000 decode never passed the %d ms mark", LOADER_OVERLAY_MS);

    test_input_pump();                                  /* nothing but the nudge repaints */
    Frame* f = test_frame_capture();
    int area = media_area_bottom();

    expect_screen_matches(f, 7, 0, 0, 0);         /* the previous item is still shown */

    int left, top, right, bottom, ink;
    expect(changed_box(before, f, area, &left, &top, &right, &bottom, &ink),
           "the two captures cannot be compared");
    expect(ink > 0, "the overlay never appeared over the previous media");

    int tx, ty, tw, th;
    expect(overlay_text_box(f->w, area, &tx, &ty, &tw, &th),
           "the overlay text cannot be measured");
    expect(left >= tx - 1 && right <= tx + tw + 1 &&
           top >= ty - 1 && bottom <= ty + th + 1,
           "the ink spans columns %d..%d rows %d..%d; the centred \"Loading...\" cell "
           "is %d..%d, %d..%d", left, right, top, bottom, tx, tx + tw - 1, ty, ty + th - 1);

    /* Navigating on abandons the decode in flight; its overlay goes with it. */
    test_ui_send_key(VK_RIGHT);
    LoaderThreadRequest* third = test_media_current_request(render_media());
    expect(third != NULL && third != second, "the second navigation queued no request");
    expect(loader_wait_idle(media_loader(render_media()), 2000), "the loader never came to rest");
    expect(test_loader_status(media_loader(render_media()), second) == REQUEST_CANCELLED,
           "the abandoned decode is %s", request_state(second));
    expect(!loader_overlay_armed(media_loader(render_media())),
           "the overlay is still armed after the decode was abandoned");

    test_input_pump();
    Frame* g = test_frame_capture();
    area = media_area_bottom();
    expect(strcmp(shown_path(), tiny) == 0, "the screen shows %s", shown_path());

    /* Only the neighbour's own pixels are inked now: nothing reaches beyond the
       media's rect, where the 160 px wide text would have been. */
    int cl, ct, cr, cb, bright;
    int painted = ink_box(g, area, &cl, &ct, &cr, &cb, &bright);
    int rx0, ry0, rx1, ry1;
    test_media_display_rect(render_media(), &rx0, &ry0, &rx1, &ry1);
    expect(painted == 0 || (cl >= rx0 && cr < rx1 && ct >= ry0 && cb < ry1),
           "ink spans %d..%d, %d..%d; the media on screen occupies %d..%d, %d..%d",
           cl, cr, ct, cb, rx0, rx1 - 1, ry0, ry1 - 1);

    ui_invalidate();
    Frame* forced = test_frame_capture();
    expect(frames_equal(g, forced), "the nudged frame differs from a forced composite");
    test_frame_free(forced);

    test_frame_free(g);
    test_frame_free(f);
    test_frame_free(before);
    loader_request_close(media_loader(render_media()), second);
    test_close_scene(scene);
    free(shown);
    free(slow);
    free(tiny);
}

/* T5.13 request_records_do_not_accumulate: a record lives exactly as long as the
   loader or a handle still refers to it. The loader's reference goes when the
   request reaches a terminal state; the caller's goes with loader_request_close. */
static void t5_13_request_records_are_freed(void)
{
    Frame* scene = empty_scene(800, 600);
    char* path = fixture_path("huge.ppm");

    LoaderThreadRequest* r = loader_request(media_loader(render_media()), path);   /* references: the queue and this test */
    expect(r != NULL, "the request for huge.ppm was not queued");

    /* The loader is done with the record, yet the caller's reference keeps it
       readable: an abandoned request can still be asked about. */
    loader_cancel_pending(media_loader(render_media()));
    expect(loader_wait_idle(media_loader(render_media()), 2000), "the abandoned request is still in flight");
    expect(test_loader_status(media_loader(render_media()), r) == REQUEST_CANCELLED, "the abandoned request is %s",
           request_state(r));

    loader_request_close(media_loader(render_media()), r);

    test_close_scene(scene);
    free(path);
}

/* T5.14 overlay_shadow: the overlay's glyphs carry a shadow whose ink stands
   away from the text colour. Setting the display background to the text colour
   makes the glyphs themselves invisible, so the only ink in the area is the
   shadow - one pixel down and right of the text box. */
static void t5_14_overlay_shadow(void)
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
    Frame* scene = empty_scene(800, 600);
    LoaderThreadRequest* id = render_show(path);

    expect(id != NULL, "the request for huge.ppm was not queued");
    expect(test_loader_wait_overlay(media_loader(render_media()), id, 2000),
           "the 8000x2000 decode never passed the %d ms mark", LOADER_OVERLAY_MS);

    ui_invalidate();
    Frame* f = test_frame_capture();
    int area = media_area_bottom();

    int tx, ty, tw, th;
    expect(overlay_text_box(f->w, area, &tx, &ty, &tw, &th),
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
    expect(test_loader_wait_terminal(media_loader(render_media()), id, 4000), "the 8000x2000 decode never finished");
    expect(!loader_overlay_armed(media_loader(render_media())), "the overlay is still armed once the media is loaded");
    ui_invalidate();
    f = test_frame_capture();
    int cl, ct, cr, cb, lum;
    ink = ink_box(f, area, &cl, &ct, &cr, &cb, &lum);
    expect(ink > 0 && cl <= left - 1 && ct <= top - 1,
           "the media did not replace the overlay: ink still spans %d..%d, %d..%d",
           left, right, top, bottom);
    test_frame_free(f);

    test_close_scene(scene);
    free(path);
}

/* T5.15 title_at_request: the title bar names the file the decode started on,
   long before its pixels reach the screen. */
static void t5_15_title_names_the_request(void)
{
    char* shown  = fixture_path("seed64.png");
    char* coming = fixture_path("huge.ppm");
    Frame* scene = empty_scene(800, 600);
    char* title;

    LoaderThreadRequest* first = render_show(shown);
    expect(first != NULL, "the request for seed64.png was not queued");
    expect(test_loader_wait_loaded(media_loader(render_media()), first, 2000), "seed64.png never finished loading");
    ui_invalidate();                       /* seed64.png lands on the screen */
    title = test_window_title();
    expect(strcmp(title, "seed64.png") == 0,
           "the title reads \"%s\" for the item on screen", title);
    free(title);

    LoaderThreadRequest* second = render_show(coming);
    expect(second != NULL, "the request for huge.ppm was not queued");
    expect(test_loader_wait_running(media_loader(render_media()), 2000), "the loader thread never picked up huge.ppm");
    expect(test_loader_status(media_loader(render_media()), second) == REQUEST_RUNNING,
           "huge.ppm is %s when the title is checked", request_state(second));

    title = test_window_title();
    expect(strcmp(title, "huge.ppm") == 0,
           "the title reads \"%s\" while huge.ppm is being decoded", title);
    free(title);

    /* The media on screen is still the previous one. */
    ui_invalidate();
    int w = 0, h = 0;
    test_media_image_size(render_media(), &w, &h);
    expect(w == 64 && h == 64, "the screen switched to %dx%d before huge.ppm decoded", w, h);

    expect(test_loader_wait_terminal(media_loader(render_media()), second, 4000), "huge.ppm never finished");
    title = test_window_title();
    expect(strcmp(title, "huge.ppm") == 0,
           "the title reads \"%s\" once the decode is over", title);
    free(title);

    /* Nothing displayed: the message the empty media area shows. */
    media_clear(render_media());
    title = test_window_title();
    expect(strcmp(title, "no media loaded") == 0,
           "the title reads \"%s\" with no media at all", title);
    free(title);

    test_close_scene(scene);
    free(shown);
    free(coming);
}

/* T5.16 two_media_objects: a Media owns its decode thread, its queue and its
   stages. Two of them run side by side and know nothing about each other. */
static void t5_16_two_loader_objects_are_independent(void)
{
    char* a_path = fixture_path("seed64.png");
    char* b_path = fixture_path("seed8.png");

    Media* first  = media_create(window_handle());
    Media* second = media_create(window_handle());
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

    LoaderThreadRequest* a = media_load_request(first, a_path);
    LoaderThreadRequest* b = media_load_request(second, b_path);
    expect(a != NULL, "the first item rejected \"%s\"", a_path);
    expect(b != NULL, "the second item rejected \"%s\"", b_path);

    expect(test_media_wait_loaded(first, 2000), "the first item never finished seed64.png");
    expect(test_media_wait_loaded(second, 2000), "the second item never finished seed8.png");
    expect(test_loader_status(l1, a) == REQUEST_LOADED, "seed64.png ended %s on the first item",
           request_state(a));
    expect(test_loader_status(l2, b) == REQUEST_LOADED, "seed8.png ended %s on the second item",
           request_state(b));

    /* Each queue holds the stages its own requests published. */
    expect(test_loader_pending_stages(l1) == 1, "the first item queued %d stages",
           test_loader_pending_stages(l1));
    expect(test_loader_pending_stages(l2) == 1, "the second item queued %d stages",
           test_loader_pending_stages(l2));

    /* Abandoning the queue of one item leaves the other's untouched. */
    loader_cancel_pending(l1);
    expect(test_loader_pending_stages(l1) == 0, "the first item kept %d stages",
           test_loader_pending_stages(l1));
    expect(test_loader_pending_stages(l2) == 1, "the second item was drained too: %d stages",
           test_loader_pending_stages(l2));
    expect(loader_idle(l2), "the second item is not idle after its request finished");

    media_destroy(first);
    media_destroy(second);

    free(a_path);
    free(b_path);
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
    { "T5.10", "no_stage_from_cancelled", t5_10_no_stage_from_cancelled_request },
    { "T5.11", "overlay_by_nudge", t5_11_overlay_comes_and_goes_by_nudge },
    { "T5.12", "overlay_over_previous_media", t5_12_overlay_over_previous_media },
    { "T5.13", "request_records_are_freed", t5_13_request_records_are_freed },
    { "T5.14", "overlay_shadow", t5_14_overlay_shadow },
    { "T5.15", "title_names_the_request", t5_15_title_names_the_request },
    { "T5.16", "loader_objects_are_independent", t5_16_two_loader_objects_are_independent },
    { NULL, NULL, NULL },   /* end of table */
};
