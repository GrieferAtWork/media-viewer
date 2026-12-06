#include "../definc.h"
//

#include "test_phase9_svg.h"
#include "test_core.h"
#include "fixtures.h"
#include "fixtures_svg.h"

#include <stdio.h>
#include <string.h>

#include "../loader.h"
#include "../dec_svg.h"
#include "../mediatype.h"
#include "../stream.h"
#include "../image.h"
#include "../util.h"
#include "../config.h"
#include "../media.h"
#include "../transform.h"
#include "../input.h"
#include "../ui_bar.h"
#include "../window.h"

/* Phase 9 (svg): nanosvg parses the file in open and every paint rasterizes the
   region it shows. The tests read the geometry the handler produces and the
   buffers that geometry keeps out of memory. */

/* ---------------------------------------------------------------- helpers */

static const Loader* svg_handler(void)
{
    const Loader* l = loader_find_format(FMT_SVG);
    expect(l != NULL, "no handler is registered for svg");
    expect(l && loader_decoder_ready(l), "the svg handler has no decoder");
    expect(l && l->first == NULL, "the svg handler declares a frame path");
    expect(l && l->raster != NULL, "the svg handler has no raster entry");
    return l;
}

static LoadStatus svg_open(const char* fixture, LoaderCtx** ctx, LoaderInfo* info)
{
    const Loader* l = svg_handler();
    if (!l) return LOAD_ERROR;

    char* path = fixture_path(fixture);
    MediaProbe probe;
    memset(info, 0, sizeof(*info));
    *ctx = NULL;

    if (!mediatype_probe_file(path, &probe)) {
        expect(false, "the probe of %s failed: %s", fixture, mediatype_error_text(&probe));
        free(path);
        return LOAD_ERROR;
    }

    ByteSource src;
    if (!source_open(&probe, &src)) {
        expect(false, "the stream of %s could not be opened: %s", fixture, util_last_error());
        free(path);
        return LOAD_ERROR;
    }

    LoaderOptions opts;
    opts.stream_frames = false;
    LoadStatus st = l->open(&src, &opts, NULL, NULL, ctx, info);

    mediatype_probe_free(&probe);
    free(path);
    return st;
}

/* Rasterize the region [sub_x, sub_x + dst_w/zoom) x [sub_y, sub_y + dst_h/zoom)
   into a dst_w x dst_h buffer. */
static bool raster_region(const Loader* l, LoaderCtx* ctx, Image* out,
                          double zoom, int dst_w, int dst_h,
                          double sub_x, double sub_y)
{
    RasterRequest req;
    req.zoom  = zoom;
    req.dst_w = dst_w;
    req.dst_h = dst_h;
    req.sub_x = sub_x;
    req.sub_y = sub_y;

    if (l->raster(ctx, out, &req, NULL, NULL) != LOAD_OK) {
        expect(false, "the raster at zoom %g failed: %s", zoom, util_last_error());
        return false;
    }
    return true;
}

enum { PIX_NONE, PIX_FULL, PIX_PART };

/* How the fixture's drawing covers raster pixel [x, x+1) x [y, y+1): entirely
   inside a shape (PIX_FULL), outside both (PIX_NONE), or across an edge
   (PIX_PART). */
static int pixel_coverage(int zoom_num, int zoom_den, int x, int y,
                          double sub_x, double sub_y,
                          int* er, int* eg, int* eb)
{
    int rx, ry, rw, rh, cx, cy, cr;
    fixture_svg_shape(NULL, NULL, &rx, &ry, &rw, &rh, &cx, &cy, &cr);

    double z  = (double)zoom_num / (double)zoom_den;
    double x0 = sub_x + (double)x / z;
    double x1 = sub_x + (double)(x + 1) / z;
    double y0 = sub_y + (double)y / z;
    double y1 = sub_y + (double)(y + 1) / z;
    double r  = (double)cr;

    /* The rect's edges fall on raster pixel edges. */
    if (x1 > rx && x0 < rx + rw && y1 > ry && y0 < ry + rh) {
        *er = 255; *eg = 0; *eb = 0;
        return PIX_FULL;
    }

    double nearest_x = cx < x0 ? cx - x0 : (cx > x1 ? cx - x1 : 0.0);
    double nearest_y = cy < y0 ? cy - y0 : (cy > y1 ? cy - y1 : 0.0);
    if (nearest_x * nearest_x + nearest_y * nearest_y > r * r) return PIX_NONE;

    double corner_x = cx < x0 ? x1 - cx : cx - x0;
    double corner_y = cy < y0 ? y1 - cy : cy - y0;
    *er = 0; *eg = 0; *eb = 255;
    /* A pixel that reaches 0.05 units past the circle's edge is covered by the
       rasterizer's 16 samples per row; one that does not is partly covered. */
    if (corner_x * corner_x + corner_y * corner_y <= (r - 0.05) * (r - 0.05))
        return PIX_FULL;
    return PIX_PART;
}

/* --------------------------------------------------- T9.1 the golden raster */

static void t9_1_the_raster_matches_the_shapes(void)
{
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    const Loader* l = svg_handler();
    if (!l) return;
    if (svg_open("shapes100.svg", &ctx, &info) != LOAD_OK) return;

    int w, h;
    fixture_svg_shape(&w, &h, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    expect(info.width == w && info.height == h,
           "the svg reports %dx%d, the fixture draws %dx%d", info.width, info.height, w, h);
    expect(info.frames == 1, "an svg reports %d frames", info.frames);

    Image raster;
    image_init(&raster);
    if (raster_region(l, ctx, &raster, 1.0, w, h, 0.0, 0.0)) {
        expect(raster.w == w && raster.h == h, "the zoom-1 raster is %dx%d", raster.w, raster.h);

        int checked = 0;
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                int er, eg, eb, r, g, b, a;
                int want = pixel_coverage(1, 1, x, y, 0.0, 0.0, &er, &eg, &eb);
                if (!test_image_px(&raster, x, y, &r, &g, &b, &a)) {
                    expect(false, "the raster has no pixel (%d,%d)", x, y);
                    continue;
                }
                if (want == PIX_NONE) {
                    expect(a == 0, "pixel (%d,%d) is outside every shape but has alpha %d", x, y, a);
                } else if (want == PIX_FULL) {
                    expect(a == 255 && r == er && g == eg && b == eb,
                           "pixel (%d,%d) reads %d,%d,%d,%d; the shape there is %d,%d,%d",
                           x, y, r, g, b, a, er, eg, eb);
                } else {
                    expect(a <= 255 && (a == 0 || (r == er && g == eg && b == eb)),
                           "pixel (%d,%d) straddles an edge and reads %d,%d,%d,%d",
                           x, y, r, g, b, a);
                }
                ++checked;
            }
        }
        expect(checked == w * h, "only %d of the %d raster pixels were checked", checked, w * h);
    }
    image_free(&raster);
    l->close(ctx);
}

/* -------------------------------------------------- T9.2 zoom geometry */

static void t9_2_the_shape_moves_exactly_with_the_zoom(void)
{
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    const Loader* l = svg_handler();
    if (!l) return;
    if (svg_open("shapes100.svg", &ctx, &info) != LOAD_OK) return;

    int rx, ry, rw, rh, w, h;
    fixture_svg_shape(&w, &h, &rx, &ry, &rw, &rh, NULL, NULL, NULL);
    int rect_right = rx + rw, rect_bottom = ry + rh;

    Image raster;
    image_init(&raster);

    /* Zoom 1: the rect ends at raster column 70, row 50. */
    if (raster_region(l, ctx, &raster, 1.0, w, h, 0.0, 0.0)) {
        int r, g, b, a;
        expect(test_image_px(&raster, rect_right - 1, 30, &r, &g, &b, &a) && a == 255,
               "at zoom 1 the rect does not reach column %d", rect_right - 1);
        expect(test_image_px(&raster, rect_right, 30, &r, &g, &b, &a) && a == 0,
               "at zoom 1 the rect reaches column %d", rect_right);
    }

    /* Zoom 4: every boundary sits at 4x its zoom-1 position. */
    image_free(&raster);
    if (raster_region(l, ctx, &raster, 4.0, 4 * w, 4 * h, 0.0, 0.0)) {
        int r, g, b, a;
        expect(raster.w == 4 * w && raster.h == 4 * h,
               "the zoom-4 raster is %dx%d, the rect needs %dx%d",
               raster.w, raster.h, 4 * w, 4 * h);

        expect(test_image_px(&raster, 4 * rect_right - 1, 4 * 30, &r, &g, &b, &a) && a == 255,
               "at zoom 4 the rect stops before column %d", 4 * rect_right - 1);
        expect(test_image_px(&raster, 4 * rect_right, 4 * 30, &r, &g, &b, &a) && a == 0,
               "at zoom 4 the rect boundary is at column %d, not %d",
               4 * rect_right, 4 * rect_right);

        expect(test_image_px(&raster, 4 * 30, 4 * rect_bottom - 1, &r, &g, &b, &a) && a == 255,
               "at zoom 4 the rect stops before row %d", 4 * rect_bottom - 1);
        expect(test_image_px(&raster, 4 * 30, 4 * rect_bottom, &r, &g, &b, &a) && a == 0,
               "at zoom 4 the rect boundary is at row %d, not %d",
               4 * rect_bottom, 4 * rect_bottom);

        expect(test_image_px(&raster, 4 * 80, 4 * 80, &r, &g, &b, &a) && a == 255 && b == 255,
               "at zoom 4 the circle centre is not at (320,320)");
    }

    /* A raster that starts inside the drawing: its first pixel is the vector
       point (sub_x, sub_y). */
    image_free(&raster);
    if (raster_region(l, ctx, &raster, 2.0, 100, 100, 30.0, 30.0)) {
        int r, g, b, a;
        expect(test_image_px(&raster, 79, 10, &r, &g, &b, &a) && a == 255,
               "the sub-region raster does not reach column 79");
        expect(test_image_px(&raster, 80, 10, &r, &g, &b, &a) && a == 0,
               "the sub-region raster covers past its region at column 80");
    }

    /* The same buffer rasterized again holds only the new region. */
    long long reused_before = test_svg_raster_alloc_count();
    if (raster_region(l, ctx, &raster, 1.0, w, h, 20.0, 20.0)) {
        int r, g, b, a;
        expect(test_image_px(&raster, rect_right - 21, 10, &r, &g, &b, &a) && a == 255,
               "the shifted raster does not reach column %d", rect_right - 21);
        expect(test_image_px(&raster, rect_right - 20, 10, &r, &g, &b, &a) && a == 0,
               "the shifted raster still carries the previous one at column %d",
               rect_right - 20);
        expect(test_svg_raster_alloc_count() == reused_before,
               "re-rasterizing the same region size allocated a new buffer");
    }

    image_free(&raster);
    l->close(ctx);
}

/* --------------------------------------------------- T9.3 one raster buffer */

static void t9_3_fifty_zoom_changes_allocate_one_buffer_body(Window* win)
{
    const Loader* l = svg_handler();
    if (!l) return;

    long long before = test_svg_raster_alloc_count();

    Frame* f = test_scene(win, "shapes100.svg", 400, 300);
    if (!f) return;

    int rw = 0, rh = 0;
    test_svg_last_raster_size(&rw, &rh);
    expect(rw == f->w, "the raster is %d wide, the client area is %d", rw, f->w);
    expect(rh > 0 && rh <= f->h, "the raster is %d rows tall in a %d row window", rh, f->h);

    for (int i = 0; i < 50; ++i)
        test_press(win, (i & 1) ? CMD_ZOOM_IN : CMD_ZOOM_OUT, 1);

    long long allocated = test_svg_raster_alloc_count() - before;
    expect(allocated == 1, "51 zoom repaints allocated %lld raster buffer(s)", allocated);
    expect(test_image_live_buffers() == 1,
           "an svg on screen holds %lld pixel buffer(s)", test_image_live_buffers());
    expect(!media_has_pixels(render_media(window_render(win))), "the svg item keeps a decoded bitmap");

    /* 25 zoom-ins and 25 zoom-outs land exactly back at 100%, so the screen
       still shows the drawing where the transform says it is. */
    config_set("media-background-mode", "solid");
    test_config_set_colour("media-background", 250, 100, 20);
    ui_invalidate(window_render(win));
    test_input_pump(win);

    MediaRect r = test_display_rect(win);
    expect(r.dw == 100 && r.dh == 100,
           "after the zoom presses the drawing occupies %d x %d", r.dw, r.dh);

    Frame* after = test_frame_capture(win, window_render(win));
    if (after) {
        expect_region_is(after, r.x0 + 40, r.y0 + 20, r.x0 + 40, r.y0 + 20,
                         255, 0, 0, 255, "the rect after 50 zoom presses");
        expect_region_is(after, r.x0 + 80, r.y0 + 80, r.x0 + 80, r.y0 + 80,
                         0, 0, 255, 255, "the circle after 50 zoom presses");
        expect_region_is(after, r.x0 + 75, r.y0 + 20, r.x0 + 75, r.y0 + 20,
                         250, 100, 20, 255, "the gap between the shapes after 50 zoom presses");
        test_frame_free(after);
    }

    test_close_scene(win, f);
}

static void t9_3_fifty_zoom_changes_allocate_one_buffer(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t9_3_fifty_zoom_changes_allocate_one_buffer_body(win);
    window_destroy(win);
}

/* -------------------------------------------------- T9.4 a viewBox-only file */

static void t9_4_a_viewbox_only_svg_fits_the_window_body(Window* win)
{
    config_set("default-zoom", "fit");

    Frame* f = test_scene(win, "viewbox64x32.svg", 300, 200);
    if (!f) return;

    int w = 0, h = 0;
    test_media_image_size(render_media(window_render(win)), &w, &h);
    expect(w == 64 && h == 32, "the viewBox-only svg reports %dx%d", w, h);

    MediaRect r = test_display_rect(win);
    expect(r.x0 <= 0 && r.x1 >= f->w,
           "fit zoom leaves the media at columns %d..%d of a %d wide window",
           r.x0, r.x1, f->w);
    expect(r.x1 - r.x0 == f->w, "the media spans %d columns, the window has %d",
           r.x1 - r.x0, f->w);

    int x0 = r.x0 > 0 ? r.x0 : 0;
    int y0 = r.y0 > 0 ? r.y0 : 0;
    int x1 = (r.x1 < f->w ? r.x1 : f->w) - 1;
    int y1 = (r.y1 < f->h ? r.y1 : f->h) - 1;
    expect_region_is(f, x0, y0, x1, y1, 0, 170, 0, 255, "the viewBox drawing");

    test_close_scene(win, f);
}

static void t9_4_a_viewbox_only_svg_fits_the_window(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t9_4_a_viewbox_only_svg_fits_the_window_body(win);
    window_destroy(win);
}

/* ---------------------------------------------------- T9.5 a malformed file */

static void t9_5_an_unterminated_tag_reports_the_parse_error_body(Window* win)
{
    char* path = fixture_path("broken.svg");
    expect(!render_load(window_render(win), path), "an svg whose tag never closes loaded anyway");
    expect(strstr(media_error_text(render_media(window_render(win))), "unterminated tag") != NULL,
           "the error text is \"%s\"", media_error_text(render_media(window_render(win))));
    expect(!media_is_vector(render_media(window_render(win))), "a failed svg still holds a vector context");
    expect(!media_has_pixels(render_media(window_render(win))), "a failed svg produced pixels");
    free(path);
}

static void t9_5_an_unterminated_tag_reports_the_parse_error(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t9_5_an_unterminated_tag_reports_the_parse_error_body(win);
    window_destroy(win);
}

/* ------------------------------------------------- T9.6 no resident bitmap */

static void t9_6_an_svg_keeps_no_full_resolution_pixels_body(Window* win)
{
    char* path = fixture_path("shapes100.svg");
    expect(render_load(window_render(win), path), "shapes100.svg did not load: %s", media_error_text(render_media(window_render(win))));
    free(path);

    Frame* f = test_open_scene(win, 400, 300);
    if (!f) return;

    transform_zoom_ratio(media_view(render_media(window_render(win))), 20, 1);          /* the drawing is 2000 x 2000 on screen */
    ui_invalidate(window_render(win));
    test_input_pump(win);

    MediaRect r = test_display_rect(win);
    size_t shown = (size_t)r.dw * (size_t)r.dh * 4;
    size_t resident = test_image_live_bytes();

    expect(!media_has_pixels(render_media(window_render(win))), "the svg item holds a decoded bitmap");
    expect(resident <= (size_t)f->w * (size_t)f->h * 4,
           "%zu bytes of pixels are resident in a %d x %d window", resident, f->w, f->h);
    expect(shown > resident, "the media is displayed as %d x %d but only %zu bytes are held",
           r.dw, r.dh, resident);

    test_close_scene(win, f);
}

static void t9_6_an_svg_keeps_no_full_resolution_pixels(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t9_6_an_svg_keeps_no_full_resolution_pixels_body(win);
    window_destroy(win);
}

/* ------------------------------------------------- T9.7 the wheel zooms it */

static void t9_7_the_wheel_zooms_an_svg_body(Window* win)
{
    config_set("zoom-step", "1");            /* every notch doubles the zoom */
    config_set("media-background-mode", "solid");
    test_config_set_colour("media-background", 250, 100, 20);

    Frame* f = test_scene(win, "shapes100.svg", 400, 300);
    if (!f) return;

    MediaRect r = test_display_rect(win);
    expect(r.dw == 100 && r.dh == 100, "the drawing starts at %d x %d", r.dw, r.dh);

    /* The cursor sits inside the red rect. */
    int cx = r.x0 + 40, cy = r.y0 + 20;
    input_handle_mouse_wheel(win, cx, cy, WHEEL_DELTA);

    long long zn = 0, zd = 0;
    transform_zoom_rational(media_view(render_media(window_render(win))), &zn, &zd);
    expect(zn == 2 && zd == 1, "the wheel left the zoom at %lld/%lld", zn, zd);

    ui_invalidate(window_render(win));
    test_input_pump(win);
    Frame* g = test_frame_capture(win, window_render(win));
    if (g) {
        MediaRect r2 = test_display_rect(win);
        expect(r2.dw == 200 && r2.dh == 200,
               "after the wheel the drawing is %d x %d", r2.dw, r2.dh);

        /* The rect's right edge is 70 vector units from its left edge, so at
           zoom 2 it is 140 screen pixels from it. */
        expect_region_is(g, r2.x0 + 139, r2.y0 + 40, r2.x0 + 139, r2.y0 + 40,
                         255, 0, 0, 255, "the rect boundary after wheel zoom");
        expect_region_is(g, r2.x0 + 140, r2.y0 + 40, r2.x0 + 140, r2.y0 + 40,
                         250, 100, 20, 255, "past the rect boundary after wheel zoom");

        /* The zoom is anchored at the cursor: the drawing under it stays there. */
        expect_region_is(g, cx, cy, cx, cy, 255, 0, 0, 255,
                         "the drawing under the cursor stays under it");

        int rw = 0, rh = 0;
        test_svg_last_raster_size(&rw, &rh);
        expect(rw == g->w, "the raster is %d wide for a %d wide client area", rw, g->w);
        test_frame_free(g);
    }

    test_close_scene(win, f);
}

static void t9_7_the_wheel_zooms_an_svg(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t9_7_the_wheel_zooms_an_svg_body(win);
    window_destroy(win);
}

/* --------------------------------- T9.8 the band fills the window */

/* A window no taller than the band has no media area. Nothing is rasterized,
   the band still covers the client area, and no error is left behind: the zoom
   controls stay live. */
static void t9_8_an_svg_with_no_media_area_paints_no_error_body(Window* win)
{
    config_set("control-bar-visibility", "always");
    test_config_set_colour("bar-background", 0xF0, 0xAB, 0x11);

    int band_px = dpi_scale(config()->bar_height, window_dpi(win));
    if (band_px < 1) return;

    Frame* f = test_scene(win, "shapes100.svg", 400, band_px);
    if (!f) return;

    expect(ui_bar_band_top(window_bar(win), f->h) == 0,
           "the band starts at row %d of a %d row client area",
           ui_bar_band_top(window_bar(win), f->h), f->h);
    expect(media_is_vector(render_media(window_render(win))), "the svg is not on screen: %s", media_error_text(render_media(window_render(win))));
    expect(media_error_text(render_media(window_render(win)))[0] == 0,
           "an svg with no media area reports \"%s\"", media_error_text(render_media(window_render(win))));
    expect(media_can_display(render_media(window_render(win))), "an svg with no media area is treated as undisplayable");
    expect(test_ui_bar_control_enabled(window_bar(win), SLOT_ZOOMIN), "the zoom-in control is disabled");

    expect_region_is(f, 0, 0, f->w - 1, f->h - 1,
                     config()->bar_bg[0], config()->bar_bg[1], config()->bar_bg[2], 255,
                     "the client area the band fills");

    test_close_scene(win, f);
}

static void t9_8_an_svg_with_no_media_area_paints_no_error(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t9_8_an_svg_with_no_media_area_paints_no_error_body(win);
    window_destroy(win);
}

/* -------------------------------- T9.9 the zoom stops at the rasterizer range */

/* nanosvg addresses 2^20 device pixels. The zoom of a vector is capped by that
   range, so the raster always matches the media rect instead of being squeezed
   into a smaller scale. */
static void t9_9_the_zoom_stops_where_the_rasterizer_does_body(Window* win)
{
    Frame* f = test_scene(win, "viewbox64x32.svg", 400, 300);
    if (!f) return;

    transform_zoom_ratio(media_view(render_media(window_render(win))), 1LL << 24, 1);          /* 16777216% of a 64 x 32 drawing */
    long long n = 0, d = 0;
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 16384 && d == 1, "the zoom reached %lld/%lld of a 64 x 32 drawing", n, d);

    MediaRect r = test_display_rect(win);
    expect(r.dw == SVG_RASTERIZER_RANGE && r.dh == SVG_RASTERIZER_RANGE / 2,
           "the drawing is displayed as %d x %d", r.dw, r.dh);
    expect(r.x0 <= 0 && r.x1 >= f->w && r.y0 <= 0 && r.y1 >= f->h,
           "the media covers columns %d..%d rows %d..%d of a %d x %d window",
           r.x0, r.x1, r.y0, r.y1, f->w, f->h);

    ui_invalidate(window_render(win));
    test_input_pump(win);
    Frame* g = test_frame_capture(win, window_render(win));
    if (g) {
        /* Every pixel of the window lies inside the drawing: the raster reaches
           the edges of the media rect rather than falling short of them. */
        expect_region_is(g, 0, 0, g->w - 1, g->h - 1, 0, 170, 0, 255,
                         "the drawing at the rasterizer's limit");
        test_frame_free(g);
    }

    test_close_scene(win, f);
}

static void t9_9_the_zoom_stops_where_the_rasterizer_does(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t9_9_the_zoom_stops_where_the_rasterizer_does_body(win);
    window_destroy(win);
}

const Test phase9_svg_tests[] = {
    { "T9.1", "the raster reproduces the drawing",              t9_1_the_raster_matches_the_shapes },
    { "T9.2", "the drawing scales exactly with the zoom",       t9_2_the_shape_moves_exactly_with_the_zoom },
    { "T9.3", "fifty zoom changes allocate one raster buffer",  t9_3_fifty_zoom_changes_allocate_one_buffer },
    { "T9.4", "a viewBox-only svg fills the window",            t9_4_a_viewbox_only_svg_fits_the_window },
    { "T9.5", "a malformed svg reports the parse error",        t9_5_an_unterminated_tag_reports_the_parse_error },
    { "T9.6", "an svg keeps no full-resolution bitmap",         t9_6_an_svg_keeps_no_full_resolution_pixels },
    { "T9.7", "the mouse wheel zooms an svg at the cursor",     t9_7_the_wheel_zooms_an_svg },
    { "T9.8", "an svg with no media area reports no error",     t9_8_an_svg_with_no_media_area_paints_no_error },
    { "T9.9", "the zoom stops where the rasterizer stops",       t9_9_the_zoom_stops_where_the_rasterizer_does },
    { NULL, NULL, NULL }
};
