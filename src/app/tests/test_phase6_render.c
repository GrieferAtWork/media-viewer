#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "test_phase6_zoompan.h"

#include "../media.h"
#include "../config.h"
#include "../input.h"
#include "../transform.h"
#include "../scale.h"
#include "../window.h"
#include "../render.h"
#include "../ui_bar.h"
#include "../image.h"
#include "../anim.h"
#include "../util.h"

#include <stdlib.h>

/* --------------------------------------------------------------------------
   Phase 6, the resampling kernels and compositing: the kernels are checked
   pixel by pixel, media and background meet in a single composite pass, and a
   pan inside the world margin reuses the scene already painted.
   -------------------------------------------------------------------------- */

/* --------------------------------------------------------- T6.8 nearest upscale */

static void t6_8_upscale_nearest(void)
{
    const pixel_bgra src[2] = { pixel_bgra_of(30, 20, 10, 255),
                                pixel_bgra_of(60, 40, 20, 128) };   /* 2x1 */
    pixel_bgra dst[4];

    expect(test_scale_nearest(src, 2, 1, dst, 4, 1), "test_scale_nearest could not run");

    const int want[4] = { 10, 10, 20, 20 };
    for (int x = 0; x < 4; ++x)
        expect(pixel_bgra_getr(dst[x]) == want[x],
               "nearest upscale of [10,20] gives %d at x=%d, expected %d",
               pixel_bgra_getr(dst[x]), x, want[x]);
    expect(pixel_bgra_geta(dst[0]) == 255 && pixel_bgra_geta(dst[2]) == 128,
           "nearest carries the alpha of the source pixel");
    expect(pixel_bgra_getr(dst[2]) == 20 && pixel_bgra_getg(dst[2]) == 40 &&
           pixel_bgra_getb(dst[2]) == 60, "nearest copies all three channels");
}

/* --------------------------------------------------------- T6.9 linear upscale */

static void t6_9_upscale_linear(void)
{
    const pixel_bgra src[2] = { pixel_bgra_of(30, 20, 10, 255),
                                pixel_bgra_of(60, 40, 20, 255) };   /* 2x1 */
    pixel_bgra dst[4];

    expect(test_scale_linear(src, 2, 1, dst, 4, 1), "test_scale_linear could not run");

    const int want[4] = { 10, 15, 20, 20 };
    for (int x = 0; x < 4; ++x)
        expect(pixel_bgra_getr(dst[x]) == want[x],
               "linear upscale of [10,20] gives %d at x=%d, expected %d",
               pixel_bgra_getr(dst[x]), x, want[x]);

    /* A 2x2 to 4x4 upsample is the same rule on both axes. */
    const pixel_bgra sq[4] = { pixel_bgra_of(0, 0, 0, 255),   pixel_bgra_of(0, 0, 100, 255),
                               pixel_bgra_of(0, 100, 0, 255), pixel_bgra_of(0, 100, 100, 255) };
    pixel_bgra out[16];
    expect(test_scale_linear(sq, 2, 2, out, 4, 4), "test_scale_linear could not run on a 2x2");

    /* Dest (1,1) overlaps the source span [0.5,1) on both axes, so it is the
       average of the four corners with equal weight. */
    int r = pixel_bgra_getr(out[(size_t)1 * 4 + 1]);
    int g = pixel_bgra_getg(out[(size_t)1 * 4 + 1]);
    expect(r == 50 && g == 50, "linear (1,1) is %d,%d; the weighted corners give 50,50", r, g);
}

/* -------------------------------------------------------- T6.10 area downsample */

static void t6_10_downsample_area(void)
{
    const pixel_bgra src[4] = { pixel_bgra_of(0, 0, 10, 255), pixel_bgra_of(0, 0, 20, 255),
                                pixel_bgra_of(0, 0, 30, 255), pixel_bgra_of(0, 0, 40, 255) };  /* 4x1 */
    pixel_bgra dst[2];

    /* "linear" is the config's name for the area kernel on a shrinking axis. */
    expect(test_scale_linear(src, 4, 1, dst, 2, 1), "area downsample could not run");
    expect(pixel_bgra_getr(dst[0]) == 15 && pixel_bgra_getr(dst[1]) == 35,
           "area average of [10,20,30,40] to 2 pixels is %d,%d, expected 15,35",
           pixel_bgra_getr(dst[0]), pixel_bgra_getr(dst[1]));

    const pixel_bgra sq[4] = { pixel_bgra_of(0, 0, 1, 255), pixel_bgra_of(0, 0, 2, 255),
                               pixel_bgra_of(0, 0, 3, 255), pixel_bgra_of(0, 0, 4, 255) };
    pixel_bgra one[1];
    expect(test_scale_area(sq, 2, 2, one, 1, 1), "test_scale_area could not run");
    expect(pixel_bgra_getr(one[0]) == 3, "the area average of 1,2,3,4 is %d, expected 3 (2.5 rounded)",
           pixel_bgra_getr(one[0]));
    expect(pixel_bgra_geta(one[0]) == 255, "the alpha is averaged too, not dropped");

    /* Nearest on a shrinking axis reads the source pixel at the centre of the
       cell: [10,20] and [30,40] for the two destination pixels. */
    pixel_bgra nearest_dst[2];
    expect(test_scale_nearest(src, 4, 1, nearest_dst, 2, 1), "nearest downsample could not run");
    expect(pixel_bgra_getr(nearest_dst[0]) == 20 && pixel_bgra_getr(nearest_dst[1]) == 40,
           "nearest downsample of [10,20,30,40] is %d,%d, expected 20,40",
           pixel_bgra_getr(nearest_dst[0]), pixel_bgra_getr(nearest_dst[1]));
}

/* ------------------------------------------------ T6.11 the scale mode configs */

static void t6_11_scale_mode_configs(void)
{
    Config* cfg = app_config(test_app());

    config_set(cfg, "upscale-image",     "linear");
    config_set(cfg, "downscale-image",   "nearest");
    config_set(cfg, "upscale-animation", "nearest");
    config_set(cfg, "downscale-animation","linear");
    config_set(cfg, "upscale-video",     "nearest");
    config_set(cfg, "downscale-video",   "linear");

    expect(scale_method_for(cfg, SCALE_IMAGE, 10, 10, 20, 20) == KERNEL_LINEAR,
           "an image that grows must use upscale-image (linear)");
    expect(scale_method_for(cfg, SCALE_IMAGE, 20, 20, 10, 10) == KERNEL_NEAREST,
           "an image that shrinks must use downscale-image (nearest)");
    expect(scale_method_for(cfg, SCALE_ANIMATION, 10, 10, 20, 20) == KERNEL_NEAREST,
           "an animation that grows must use upscale-animation (nearest)");
    expect(scale_method_for(cfg, SCALE_ANIMATION, 20, 20, 10, 10) == KERNEL_LINEAR,
           "an animation that shrinks must use downscale-animation (linear)");
    expect(scale_method_for(cfg, SCALE_VIDEO, 10, 10, 20, 20) == KERNEL_NEAREST,
           "a video that grows must use upscale-video (nearest)");
    expect(scale_method_for(cfg, SCALE_VIDEO, 20, 20, 10, 10) == KERNEL_LINEAR,
           "a video that shrinks must use downscale-video (linear)");

    /* One axis grows while the other shrinks: the kernel of the axis that
       moves is the one that matters. */
    expect(scale_method_for(cfg, SCALE_IMAGE, 10, 20, 20, 10) == KERNEL_LINEAR,
           "a mixed image pair follows the growing axis (upscale-image)");
    expect(scale_method_for(cfg, SCALE_IMAGE, 10, 10, 10, 10) == KERNEL_NEAREST,
           "an unchanged size is copied pixel for pixel");
    expect(scale_method_for(cfg, SCALE_IMAGE, 10, 10, 10, 11) == KERNEL_LINEAR,
           "one axis unchanged and one growing is an upscale (upscale-image), "
           "not a downsample");

    config_set(cfg, "upscale-image",    "nearest");
    config_set(cfg, "downscale-image",  "linear");
    expect(scale_method_for(cfg, SCALE_IMAGE, 10, 10, 20, 20) == KERNEL_NEAREST,
           "the config is read live, not at load time");
}

/* ------------------------- T6.41 a scene samples with its own configs */

/* Count the pixels of the media rect where two captures disagree. */
static int rect_pixel_differences(const Frame* a, const Frame* b, const MediaRect* r)
{
    int n = 0;
    for (int y = r->y0; y < r->y1; ++y) {
        for (int x = r->x0; x < r->x1; ++x) {
            pixel_bgra pa = test_frame_px(a, x, y);
            pixel_bgra pb = test_frame_px(b, x, y);
            if (pixel_bgra_getr(pa) != pixel_bgra_getr(pb) ||
                pixel_bgra_getg(pa) != pixel_bgra_getg(pb) ||
                pixel_bgra_getb(pa) != pixel_bgra_getb(pb)) ++n;
        }
    }
    return n;
}

static Frame* recapture(Window* win)
{
    ui_invalidate(window_render(win));
    return test_frame_capture(win, window_render(win));
}

static void t6_41_each_kind_uses_its_own_configs(Window* win)
{
    require_fixture_media100x50_ppm();
    require_fixture_noisy_gif();
    Config* cfg = window_config(win);
    /* A half-size view of a 100x100 media: every screen cell covers more than
       one source pixel, so nearest and area-average disagree. */
    Frame* f = test_scene(win, "noisy.gif", 200, 200);
    test_anim_wait_quiet(media_anim(render_media(window_render(win))), 2000);
    anim_set_playing(media_anim(render_media(window_render(win))), false);
    transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    transform_zoom_ratio(media_view(render_media(window_render(win))), 1, 2);
    MediaRect r = test_display_rect(win);
    expect(r.dw < 100 && r.dw > 0, "the animation is displayed at %dx%d, "
                                   "which is not a downsample", r.dw, r.dh);

    config_set(cfg, "downscale-image",     "linear");
    config_set(cfg, "downscale-animation", "nearest");
    Frame* nearest = recapture(win);

    config_set(cfg, "downscale-animation", "linear");
    Frame* averaged = recapture(win);
    expect(rect_pixel_differences(nearest, averaged, &r) > 0,
           "downscale-animation has no effect on the animation's pixels");

    /* The image configs do not touch an animation. */
    config_set(cfg, "downscale-image", "nearest");
    Frame* same = recapture(win);
    expect(rect_pixel_differences(averaged, same, &r) == 0,
           "downscale-image changed the pixels of an animation");
    test_frame_free(nearest);
    test_frame_free(averaged);
    test_frame_free(same);
    test_frame_free(f);

    /* A still image: the other way round. */
    f = test_scene(win, "media100x50.ppm", 200, 200);
    transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    transform_zoom_ratio(media_view(render_media(window_render(win))), 1, 2);
    r = test_display_rect(win);

    config_set(cfg, "downscale-image",     "nearest");
    config_set(cfg, "downscale-animation", "linear");
    Frame* still_nearest = recapture(win);

    config_set(cfg, "downscale-image", "linear");
    Frame* still_averaged = recapture(win);
    expect(rect_pixel_differences(still_nearest, still_averaged, &r) > 0,
           "downscale-image has no effect on a still image's pixels");
    test_frame_free(still_nearest);

    config_set(cfg, "downscale-animation", "nearest");
    Frame* still_same = recapture(win);
    expect(rect_pixel_differences(still_averaged, still_same, &r) == 0,
           "downscale-animation changed the pixels of a still image");
    test_frame_free(still_averaged);
    test_frame_free(still_same);
    test_frame_free(f);
}

/* ------------- T6.35 the composite blends media over background in one pass */

/* The blend, spelled out from the rules: media and background meet in the
   screen pixel, nothing is painted underneath it first. */
static int blend_ref(int c, int a, int back)
{
    return (c * a + back * (255 - a) + 127) / 255;
}

static color_bgr ref_bg(const MediaBg* bg, int x, int y)
{
    if (bg->mode == MEDIA_BG_SOLID || bg->tile <= 0) return bg->rgb;

    int tx = x / bg->tile, ty = y / bg->tile;
    if (((tx + ty) & 1) == 0) return bg->rgb;

    int b = color_bgr_getb(bg->rgb) + 64 <= 255 ? color_bgr_getb(bg->rgb) + 64
                                               : color_bgr_getb(bg->rgb) - 64;
    int g = color_bgr_getg(bg->rgb) + 64 <= 255 ? color_bgr_getg(bg->rgb) + 64
                                               : color_bgr_getg(bg->rgb) - 64;
    int r = color_bgr_getr(bg->rgb) + 64 <= 255 ? color_bgr_getr(bg->rgb) + 64
                                               : color_bgr_getr(bg->rgb) - 64;
    return color_bgr_of(b, g, r);
}

static void t6_35_composite_blend_matches_the_formula(void)
{
    int w = 17;                                  /* 8-pixel chunks plus a tail */
    pixel_bgra* src = (pixel_bgra*)heap_alloc((size_t)w * sizeof(pixel_bgra));
    expect(src != NULL, "could not allocate the test row");

    for (int x = 0; x < w; ++x)
        src[x] = pixel_bgra_of(30 + x * 11, 200 - x * 7, x * 15, x * 15);

    Image im;
    image_init(&im, test_app());
    expect(image_set(&im, w, 1, src, ALPHA_YES), "the test row could not become an image");

    MediaBg bg;
    bg.mode = MEDIA_BG_CHECKERBOARD;
    bg.rgb = color_bgr_of(140, 90, 40);
    bg.tile = 3;

    pixel_bgra* dst = (pixel_bgra*)heap_alloc_zero((size_t)w * sizeof(pixel_bgra));
    expect(dst != NULL, "could not allocate the composite row");

    /* Nearest at 1:1, starting mid-tile: every column is the source pixel over
       the checkerboard. */
    scale_composite_row(&im, w, 1, KERNEL_NEAREST, dst, w, 0, 0, 0, 1, w, &bg);

    for (int x = 1; x < w; ++x) {
        color_bgr back = ref_bg(&bg, x, 0);

        int r = blend_ref(pixel_bgra_getr(src[x]), pixel_bgra_geta(src[x]), color_bgr_getr(back));
        int g = blend_ref(pixel_bgra_getg(src[x]), pixel_bgra_geta(src[x]), color_bgr_getg(back));
        int b = blend_ref(pixel_bgra_getb(src[x]), pixel_bgra_geta(src[x]), color_bgr_getb(back));

        expect(pixel_bgra_getr(dst[x]) == r && pixel_bgra_getg(dst[x]) == g &&
               pixel_bgra_getb(dst[x]) == b,
               "column %d blends to (%d,%d,%d), the composite gives (%d,%d,%d)",
               x, r, g, b, pixel_bgra_getr(dst[x]), pixel_bgra_getg(dst[x]),
               pixel_bgra_getb(dst[x]));
        expect(pixel_bgra_geta(dst[x]) == 255, "column %d keeps an alpha of %d",
               x, pixel_bgra_geta(dst[x]));
    }

    /* An opaque run ignores the background entirely. */
    Image solid;
    image_init(&solid, test_app());
    {
        pixel_bgra* opaque = (pixel_bgra*)heap_alloc((size_t)w * sizeof(pixel_bgra));
        expect(opaque != NULL, "could not allocate the opaque row");
        for (int x = 0; x < w; ++x)
            opaque[x] = pixel_bgra_witha(src[x], 255);
        expect(image_set(&solid, w, 1, opaque, ALPHA_NO), "the opaque row could not become an image");
    }

    memset(dst, 0, (size_t)w * sizeof(pixel_bgra));
    scale_composite_row(&solid, w, 1, KERNEL_NEAREST, dst, w, 0, 0, 0, 0, w, &bg);
    for (int x = 0; x < w; ++x)
        expect(pixel_bgra_getr(dst[x]) == pixel_bgra_getr(src[x]) &&
               pixel_bgra_getg(dst[x]) == pixel_bgra_getg(src[x]) &&
               pixel_bgra_getb(dst[x]) == pixel_bgra_getb(src[x]) &&
               pixel_bgra_geta(dst[x]) == 255,
               "opaque column %d shows (%d,%d,%d), expected (%d,%d,%d)",
               x, pixel_bgra_getr(dst[x]), pixel_bgra_getg(dst[x]), pixel_bgra_getb(dst[x]),
               pixel_bgra_getr(src[x]), pixel_bgra_getg(src[x]), pixel_bgra_getb(src[x]));

    /* Nearest 2x upscale: two screen columns share one source pixel, so runs of
       two are written before the checkerboard blend runs over the whole row. */
    int doubled = 2 * w;
    pixel_bgra* twice = (pixel_bgra*)heap_alloc_zero((size_t)doubled * sizeof(pixel_bgra));
    expect(twice != NULL, "could not allocate the doubled composite row");

    scale_composite_row(&im, doubled, 1, KERNEL_NEAREST, twice, doubled,
                        0, 0, 0, 0, doubled, &bg);

    for (int x = 0; x < doubled; ++x) {
        pixel_bgra p = src[x / 2];
        color_bgr back = ref_bg(&bg, x, 0);

        int r = blend_ref(pixel_bgra_getr(p), pixel_bgra_geta(p), color_bgr_getr(back));
        int g = blend_ref(pixel_bgra_getg(p), pixel_bgra_geta(p), color_bgr_getg(back));
        int b = blend_ref(pixel_bgra_getb(p), pixel_bgra_geta(p), color_bgr_getb(back));

        expect(pixel_bgra_getr(twice[x]) == r && pixel_bgra_getg(twice[x]) == g &&
               pixel_bgra_getb(twice[x]) == b,
               "doubled column %d blends to (%d,%d,%d), the composite gives (%d,%d,%d)",
               x, r, g, b, pixel_bgra_getr(twice[x]), pixel_bgra_getg(twice[x]),
               pixel_bgra_getb(twice[x]));
    }
    free(twice);

    /* Just above one-to-one: some columns get their own source pixel, some
       share one, and four consecutive columns can be copied as a vector. */
    int over = w + 3;
    pixel_bgra* near_dst = (pixel_bgra*)heap_alloc_zero((size_t)over * sizeof(pixel_bgra));
    expect(near_dst != NULL, "could not allocate the near-one-to-one row");

    scale_composite_row(&im, over, 1, KERNEL_NEAREST, near_dst, over, 0, 0, 0, 0, over, &bg);

    for (int x = 0; x < over; ++x) {
        pixel_bgra p = src[(size_t)(((2LL * x + 1) * w) / (2 * over))];
        color_bgr back = ref_bg(&bg, x, 0);

        int r = blend_ref(pixel_bgra_getr(p), pixel_bgra_geta(p), color_bgr_getr(back));
        int g = blend_ref(pixel_bgra_getg(p), pixel_bgra_geta(p), color_bgr_getg(back));
        int b = blend_ref(pixel_bgra_getb(p), pixel_bgra_geta(p), color_bgr_getb(back));

        expect(pixel_bgra_getr(near_dst[x]) == r && pixel_bgra_getg(near_dst[x]) == g &&
               pixel_bgra_getb(near_dst[x]) == b,
               "near-one-to-one column %d blends to (%d,%d,%d), the composite gives "
               "(%d,%d,%d)", x, r, g, b, pixel_bgra_getr(near_dst[x]),
               pixel_bgra_getg(near_dst[x]), pixel_bgra_getb(near_dst[x]));
    }

    /* Just below one-to-one: source pixels are dropped, never duplicated. */
    int less = w - 3;
    memset(near_dst, 0, (size_t)less * sizeof(pixel_bgra));
    scale_composite_row(&im, less, 1, KERNEL_NEAREST, near_dst, less, 0, 0, 0, 0, less, &bg);

    for (int x = 0; x < less; ++x) {
        pixel_bgra p = src[(size_t)(((2LL * x + 1) * w) / (2 * less))];
        color_bgr back = ref_bg(&bg, x, 0);

        int r = blend_ref(pixel_bgra_getr(p), pixel_bgra_geta(p), color_bgr_getr(back));
        int g = blend_ref(pixel_bgra_getg(p), pixel_bgra_geta(p), color_bgr_getg(back));
        int b = blend_ref(pixel_bgra_getb(p), pixel_bgra_geta(p), color_bgr_getb(back));

        expect(pixel_bgra_getr(near_dst[x]) == r && pixel_bgra_getg(near_dst[x]) == g &&
               pixel_bgra_getb(near_dst[x]) == b,
               "near-one-to-one column %d of the reduced row blends to (%d,%d,%d), "
               "the composite gives (%d,%d,%d)",
               x, r, g, b, pixel_bgra_getr(near_dst[x]), pixel_bgra_getg(near_dst[x]),
               pixel_bgra_getb(near_dst[x]));
    }
    free(near_dst);

    /* Linear upscale: the blend runs over interpolated pixels, so the runs are
       shorter than the eight-pixel chunks. */
    int up = 3 * w;
    pixel_bgra* upsrc = (pixel_bgra*)heap_alloc((size_t)up * sizeof(pixel_bgra));
    expect(upsrc != NULL, "could not allocate the upscaled row");
    expect(test_scale_linear(src, w, 1, upsrc, up, 1), "the linear upscale could not run");

    Image up_im;
    image_init(&up_im, test_app());
    expect(image_set(&up_im, up, 1, upsrc, ALPHA_UNKNOWN), "the upscaled row could not become an image");

    pixel_bgra* wide = (pixel_bgra*)heap_alloc_zero((size_t)up * sizeof(pixel_bgra));
    expect(wide != NULL, "could not allocate the wide composite row");

    scale_composite_row(&up_im, up, 1, KERNEL_LINEAR, wide, up, 0, 0, 0, 0, up, &bg);

    for (int x = 0; x < up; ++x) {
        color_bgr back = ref_bg(&bg, x, 0);

        int r = blend_ref(pixel_bgra_getr(upsrc[x]), pixel_bgra_geta(upsrc[x]), color_bgr_getr(back));
        int g = blend_ref(pixel_bgra_getg(upsrc[x]), pixel_bgra_geta(upsrc[x]), color_bgr_getg(back));
        int b = blend_ref(pixel_bgra_getb(upsrc[x]), pixel_bgra_geta(upsrc[x]), color_bgr_getb(back));

        expect(pixel_bgra_getr(wide[x]) == r && pixel_bgra_getg(wide[x]) == g &&
               pixel_bgra_getb(wide[x]) == b,
               "upscaled column %d blends to (%d,%d,%d), the composite gives (%d,%d,%d)",
               x, r, g, b, pixel_bgra_getr(wide[x]), pixel_bgra_getg(wide[x]),
               pixel_bgra_getb(wide[x]));
    }

    image_fini(&im);
    image_fini(&solid);
    image_fini(&up_im);
    free(dst);
    free(wide);
}

/* ---------------- T6.36 a pan inside the world margin reuses the scene */

/* Every pixel of two captures that should be the same picture. */
static int frame_diff(const Frame* a, const Frame* b)
{
    if (!a || !b || a->w != b->w || a->h != b->h) return -1;
    int n = 0;
    for (int y = 0; y < a->h; ++y) {
        for (int x = 0; x < a->w; ++x) {
            size_t i = (size_t)y * a->w + x;
            if (a->bgra[i] != b->bgra[i]) ++n;
        }
    }
    return n;
}

static void t6_36_pan_reuses_the_composited_scene(Window* win)
{
    require_fixture_media100x50_ppm();
    Config* cfg = window_config(win);
    config_set(cfg, "control-bar-visibility", "always");

    Frame* f = test_scene(win, "media100x50.ppm", 640, 480);
    transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));

    transform_pan(media_view(render_media(window_render(win))), 20, 12);                    /* inside the PAN_MARGIN world */
    ui_invalidate(window_render(win));
    Frame* slid = test_frame_capture(win, window_render(win));

    /* The same view built from scratch: identical picture, strip by strip. */
    media_scene_reset(render_media(window_render(win)));
    ui_invalidate(window_render(win));
    Frame* fresh = test_frame_capture(win, window_render(win));

    int diff = frame_diff(slid, fresh);
    expect(diff == 0, "the slid view differs from a full recomposite in %d pixels",
           diff);

    /* The area the media left is display background, the area it covers is media. */
    MediaRect view = test_display_rect(win);
    if (view.x0 > 0)
        expect_region_is(slid, 0, view.y0 + 10, view.x0 - 1, view.y0 + 20,
                         color_bgr_aspixel(cfg->display_bg, 255),
                         "the strip the media left shows the display background");

    pixel_bgra got  = test_frame_px(slid, view.x0 + 1, view.y0 + 1);
    expect(got != 0, "the media is not on screen after the pan");
    pixel_bgra want = fixture_expected_pixel(13, 1, 1);
    expect(pixel_bgra_getr(got) == pixel_bgra_getr(want) &&
           pixel_bgra_getg(got) == pixel_bgra_getg(want) &&
           pixel_bgra_getb(got) == pixel_bgra_getb(want),
           "the media corner is (%d,%d,%d), the source is (%d,%d,%d)",
          pixel_bgra_getr(got), pixel_bgra_getg(got), pixel_bgra_getb(got),
          pixel_bgra_getr(want), pixel_bgra_getg(want), pixel_bgra_getb(want));

    test_frame_free(slid);
    test_frame_free(fresh);

    /* Sliding back the other way moves the control band over rows the world
       buffer still holds as media. */
    transform_pan(media_view(render_media(window_render(win))), -40, -30);
    ui_invalidate(window_render(win));
    Frame* back = test_frame_capture(win, window_render(win));

    media_scene_reset(render_media(window_render(win)));
    ui_invalidate(window_render(win));
    Frame* fresh2 = test_frame_capture(win, window_render(win));

    int diff2 = frame_diff(back, fresh2);
    expect(diff2 == 0, "the slid-back view differs from a full recomposite in %d pixels",
           diff2);

    test_frame_free(back);
    test_frame_free(fresh2);
    config_set(cfg, "control-bar-visibility", "video+animation");
    test_frame_free(f);
}

/* -------------- T6.44 a side band keeps its colour while the view slides */

/* A left band travels with the viewport: the columns it leaves behind become
   media again, and the recomposite must match a scene painted from scratch. */
static void t6_44_a_side_band_survives_a_slide(Window* win)
{
    require_fixture_media100x50_ppm();
    Config* cfg = window_config(win);
    config_set(cfg, "control-bar-visibility", "always");
    config_set(cfg, "bar-position", "left");
    test_config_set_colour(cfg, "display-background", color_bgr_of(0x30, 0x20, 0x10));
    test_config_set_colour(cfg, "bar-background", color_bgr_of(0x11, 0xAB, 0xF0));

    Frame* f = test_scene(win, "media100x50.ppm", 640, 480);
    transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));

    BarAreas areas;
    test_client_areas(win, &areas);

    transform_pan(media_view(render_media(window_render(win))), 20, 0);
    ui_invalidate(window_render(win));
    Frame* slid = test_frame_capture(win, window_render(win));

    media_scene_reset(render_media(window_render(win)));
    ui_invalidate(window_render(win));
    Frame* fresh = test_frame_capture(win, window_render(win));

    int diff = frame_diff(slid, fresh);
    expect(diff == 0, "the slid side-band view differs from a full recomposite in %d pixels",
           diff);

    expect_region_is(slid, areas.band.left, areas.band.top,
                     areas.band.right - 1, areas.band.bottom - 1,
                     color_bgr_aspixel(cfg->bar_bg, 255),
                     "the side band is not the bar colour after the pan");

    /* The band did not travel into the display area beside it. */
    expect_region_is(slid, areas.display.left, areas.display.top,
                     areas.display.left, areas.display.bottom - 1,
                     color_bgr_aspixel(cfg->display_bg, 255),
                     "bar colour sits in the display area next to the side band");

    /* Sliding back the other way moves the band over columns the world buffer
        still holds as media. */
    transform_pan(media_view(render_media(window_render(win))), -40, 0);
    ui_invalidate(window_render(win));
    Frame* back = test_frame_capture(win, window_render(win));

    media_scene_reset(render_media(window_render(win)));
    ui_invalidate(window_render(win));
    Frame* fresh2 = test_frame_capture(win, window_render(win));

    int diff2 = frame_diff(back, fresh2);
    expect(diff2 == 0, "the slid-back side-band view differs from a full recomposite in %d pixels",
           diff2);
    expect_region_is(back, areas.band.left, areas.band.top,
                     areas.band.right - 1, areas.band.bottom - 1,
                     color_bgr_aspixel(cfg->bar_bg, 255),
                     "the side band is not the bar colour after sliding back");

    test_frame_free(slid);
    test_frame_free(fresh);
    test_frame_free(back);
    test_frame_free(fresh2);
    config_reset(cfg);
    config_set(cfg, "gpu-rendering", "false");   /* the pane is on by default */
    test_frame_free(f);
}

/* -------------- T6.37 a pan past the world margin recomposites the scene */

static void t6_37_pan_past_the_world_margin(Window* win)
{
    require_fixture_media100x50_ppm();
    Frame* f = test_scene(win, "media100x50.ppm", 640, 480);
    transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));

    /* Four steps of 100 px: the last viewport no longer fits inside the world,
       so that composite starts from scratch. */
    for (int i = 0; i < 4; ++i) {
        transform_pan(media_view(render_media(window_render(win))), 100, 0);
        ui_invalidate(window_render(win));
    }
    Frame* stepped = test_frame_capture(win, window_render(win));

    media_scene_reset(render_media(window_render(win)));
    ui_invalidate(window_render(win));
    Frame* fresh = test_frame_capture(win, window_render(win));

    int diff = frame_diff(stepped, fresh);
    expect(diff == 0, "after panning past the margin the picture differs in %d pixels",
           diff);

    test_frame_free(stepped);
    test_frame_free(fresh);
    test_frame_free(f);
}

/* -------------- T6.38 an alpha media keeps the tiles client-anchored */

static void t6_38_alpha_pan_keeps_the_tiles_anchored(Window* win)
{
    require_fixture_alpha8_png();
    const Config* cfg = window_config(win);
    Frame* f = test_scene(win, "alpha8.png", 640, 480);   /* per-pixel alpha, checkerboard bg */
    transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));

    transform_pan(media_view(render_media(window_render(win))), 13, 9);
    ui_invalidate(window_render(win));
    Frame* slid = test_frame_capture(win, window_render(win));

    media_scene_reset(render_media(window_render(win)));
    ui_invalidate(window_render(win));
    Frame* fresh = test_frame_capture(win, window_render(win));

    int diff = frame_diff(slid, fresh);
    expect(diff == 0, "the panned alpha view differs from a full recomposite in %d pixels",
           diff);

    /* The tiles are anchored to the client origin, so a pixel of the media rect
       still sits on the tile its screen position belongs to. */
    MediaBg bg;
    bg.mode = MEDIA_BG_CHECKERBOARD;
    bg.rgb = cfg->media_bg;
    bg.tile = dpi_scale(cfg->checker_tile, window_dpi(win));

    MediaRect view = test_display_rect(win);
    int x = view.x0 + 3, y = view.y0 + 3;   /* inside the media rect */
    color_bgr back = ref_bg(&bg, x, y);

    pixel_bgra got = test_frame_px(slid, x, y);
    int er, eg, eb;
    {
        pixel_bgra src = fixture_expected_pixel(4, x - view.x0, y - view.y0);
        int sa = (int)fixture_alpha_at(4, x - view.x0, y - view.y0);
        er = blend_ref(pixel_bgra_getr(src), sa, color_bgr_getr(back));
        eg = blend_ref(pixel_bgra_getg(src), sa, color_bgr_getg(back));
        eb = blend_ref(pixel_bgra_getb(src), sa, color_bgr_getb(back));
    }
    expect(pixel_bgra_getr(got) == er && pixel_bgra_getg(got) == eg &&
           pixel_bgra_getb(got) == eb,
           "the tile at (%d,%d) blends to (%d,%d,%d), the composite gives (%d,%d,%d)",
           x, y, er, eg, eb,
           pixel_bgra_getr(got), pixel_bgra_getg(got), pixel_bgra_getb(got));

    test_frame_free(slid);
    test_frame_free(fresh);
    test_frame_free(f);
}

/* ------------ T6.39 the composite row equals the plain kernel */

static void t6_39_row_composite_matches_the_kernel(void)
{
    require_fixture_media100x50_ppm();
    int sw = 0, sh = 0;
    char* path = fixture_path("media100x50.ppm");
    pixel_bgra* px = (pixel_bgra*)fixture_decode_rgba(path, &sw, &sh);
    free(path);
    expect(px != NULL && sw > 0 && sh > 0, "the comparison fixture is unusable");
    pixels_to_bgra(px, (size_t)sw * (size_t)sh);

    Image im;
    image_init(&im, test_app());
    expect(image_set(&im, sw, sh, px, ALPHA_UNKNOWN), "the comparison image could not be built");

    MediaBg bg = { MEDIA_BG_SOLID, color_bgr_of(0, 0, 0), 0 };
    const int sizes[][2] = { { 137, 91 }, { 47, 120 }, { 100, 100 }, { 99, 51 } };
    const ScaleKernel kernels[] = { KERNEL_LINEAR, KERNEL_AREA };

    for (int k = 0; k < 4; ++k) {
        int dw = sizes[k][0], dh = sizes[k][1];
        size_t n = (size_t)dw * (size_t)dh;
        pixel_bgra* a = (pixel_bgra*)heap_alloc_zero(n * sizeof(pixel_bgra));
        pixel_bgra* b = (pixel_bgra*)heap_alloc_zero(n * sizeof(pixel_bgra));
        expect(a && b, "the comparison buffers could not be allocated");

        for (int j = 0; j < 2; ++j) {
            ScaleKernel kernel = kernels[j];
            scale_composite(&im, dw, dh, kernel, a, dw, 0, 0, 0, 0, dw, dh, &bg);
            if (kernel == KERNEL_LINEAR) test_scale_linear(px, sw, sh, b, dw, dh);
            else                         test_scale_area  (px, sw, sh, b, dw, dh);

            int bad = 0;
            for (size_t i = 0; i < n; ++i) if (a[i] != b[i]) ++bad;
            expect(bad == 0, "the composite of %dx%d over the %s kernel differs "
                             "in %d pixels", dw, dh,
                   kernel == KERNEL_LINEAR ? "linear" : "area", bad);
        }

        free(a); free(b);
    }

    image_fini(&im);
}

/* ------------- T6.43 nearest samples the cell the average covers */

/* A linear downsample is painted with the nearest source pixel and later
   replaced by the exact average of each cell. Both have to describe the same
   point of the source, or the picture jumps when the refinement lands. */
static void t6_43_nearest_samples_the_cell_centre(void)
{
    const int S = 100, D = 60;                    /* cells cover 5/3 source pixels */
    const int edge = 49;                          /* columns/rows 49 and up are dark */

    pixel_bgra* src  = (pixel_bgra*)heap_alloc((size_t)S * S * sizeof(pixel_bgra));
    pixel_bgra* fast = (pixel_bgra*)heap_alloc((size_t)D * D * sizeof(pixel_bgra));
    pixel_bgra* avg  = (pixel_bgra*)heap_alloc((size_t)D * D * sizeof(pixel_bgra));
    expect(src && fast && avg, "the sampling buffers could not be allocated");

    for (int y = 0; y < S; ++y)
        for (int x = 0; x < S; ++x)
            src[(size_t)y * S + x] = pixel_bgra_of(0,
                                                   (unsigned char)(x < edge ? 240 : 16),
                                                   (unsigned char)(y < edge ? 240 : 16),
                                                   255);

    expect(test_scale_nearest(src, S, S, fast, D, D), "the nearest pass could not run");
    expect(test_scale_linear(src, S, S, avg, D, D),   "the average pass could not run");

    /* Every cell reads the source pixel containing its centre. */
    for (int y = 0; y < D; ++y) {
        for (int x = 0; x < D; ++x) {
            int sx = (2 * x + 1) * S / (2 * D);
            int sy = (2 * y + 1) * S / (2 * D);
            pixel_bgra want = src[(size_t)sy * S + sx];
            pixel_bgra got  = fast[(size_t)y * D + x];
            expect(pixel_bgra_getr(got) == pixel_bgra_getr(want) &&
                   pixel_bgra_getg(got) == pixel_bgra_getg(want),
                   "cell (%d,%d) shows (%d,%d); the pixel at its centre is (%d,%d) "
                   "with value (%d,%d)", x, y,
                   pixel_bgra_getr(got), pixel_bgra_getg(got), sx, sy,
                   pixel_bgra_getr(want), pixel_bgra_getg(want));
        }
    }

    /* The step crosses from bright to dark in the same column and the same row. */
    int fast_col = -1, avg_col = -1, fast_row = -1, avg_row = -1;
    for (int x = 0; x < D; ++x)
        if (pixel_bgra_getg(fast[(size_t)x]) < 128) { fast_col = x; break; }
    for (int x = 0; x < D; ++x)
        if (pixel_bgra_getg(avg[(size_t)x]) < 128) { avg_col = x; break; }
    for (int y = 0; y < D; ++y)
        if (pixel_bgra_getr(fast[(size_t)y * D]) < 128) { fast_row = y; break; }
    for (int y = 0; y < D; ++y)
        if (pixel_bgra_getr(avg[(size_t)y * D]) < 128) { avg_row = y; break; }

    expect(fast_col == avg_col, "the nearest paint crosses the step in column %d, "
                                "the average in column %d", fast_col, avg_col);
    expect(fast_row == avg_row, "the nearest paint crosses the step in row %d, "
                                "the average in row %d", fast_row, avg_row);

    free(src); free(fast); free(avg);
}

/* -------------------------- T6.42 a view is an object the caller owns */

static void t6_42_view_objects_are_independent(Window* win)
{
    require_fixture_seed64_png();
    Config* cfg = window_config(win);
    /* Two views the test allocates and initializes itself. Both see the same
       media and the same area, and each keeps its own zoom and pan. */
    Transform a, b;
    transform_init(&a, cfg);
    transform_init(&b, cfg);

    transform_note_media(&a, 100, 50, DISPLAY_LIMIT);
    transform_note_media(&b, 100, 50, DISPLAY_LIMIT);
    transform_note_area(&a, 200, 200);
    transform_note_area(&b, 200, 200);
    transform_set_mode(&a, ZOOM_FIT);
    transform_set_mode(&b, ZOOM_HUNDRED);

    long long an, ad, bn, bd;
    transform_zoom_rational(&a, &an, &ad);
    transform_zoom_rational(&b, &bn, &bd);
    expect(an == 2 && ad == 1, "the fitted view zooms to %lld/%lld", an, ad);
    expect(bn == 1 && bd == 1, "the second view is untouched at %lld/%lld", bn, bd);

    transform_zoom_in(&b);
    transform_pan(&a, 10, 0);

    MediaRect ra, rb;
    transform_rect(&a, &ra);
    transform_rect(&b, &rb);
    expect(ra.x0 == 10 && ra.y0 == 50 && ra.dw == 200 && ra.dh == 100,
           "the panned view sits at [%d,%d)-[%d,%d)", ra.x0, ra.y0, ra.x1, ra.y1);
    expect(rb.dw == 110 && rb.dh == 55, "the zoomed view displays %dx%d", rb.dw, rb.dh);
    expect(transform_mode(&a) == ZOOM_FIT && transform_mode(&b) == ZOOM_CUSTOM,
           "zooming one view changed the other's mode (%d, %d)",
           (int)transform_mode(&a), (int)transform_mode(&b));

    int adx, ady, bdx, bdy;
    transform_pan_delta(&a, &adx, &ady);
    transform_pan_delta(&b, &bdx, &bdy);
    expect(adx == 20 && ady == 10, "the fitted view pans by %d x %d", adx, ady);
    expect(bdx == 11 && bdy == 6, "the zoomed view pans by %d x %d", bdx, bdy);

    /* The view the media module owns is not touched by either of them. */
    char* path = fixture_path("seed64.png");
    expect(test_render_load(window_render(win), path), "seed64.png did not come up: %s", util_last_error());
    Media* item = render_media(window_render(win));
    transform_zoom_rational(media_view(item), &bn, &bd);
    expect(transform_mode(media_view(item)) == ZOOM_HUNDRED && bn == 1 && bd == 1,
          "the module's own view reads %d at %lld/%lld", (int)transform_mode(media_view(item)), bn, bd);
    free(path);
}

const Test phase6_render_tests[] = {
    UNIT_TEST("T6.8", "nearest upscale duplicates the source pixels", t6_8_upscale_nearest),
    UNIT_TEST("T6.9", "linear upscale interpolates exactly", t6_9_upscale_linear),
    UNIT_TEST("T6.10", "downsampling averages the overlapped area", t6_10_downsample_area),
    UNIT_TEST("T6.11", "the six scale configs select the right kernel", t6_11_scale_mode_configs),
    INTEGRATION_TEST("T6.41", "each media kind samples with its own scale configs", t6_41_each_kind_uses_its_own_configs),
    UNIT_TEST("T6.35", "the composite blends media and background in one pass", t6_35_composite_blend_matches_the_formula),
    INTEGRATION_TEST("T6.36", "a pan inside the world margin reuses the composited scene",
      t6_36_pan_reuses_the_composited_scene),
    INTEGRATION_TEST("T6.37", "a pan past the world margin recomposites the scene",
      t6_37_pan_past_the_world_margin),
    INTEGRATION_TEST("T6.44", "a side band keeps its colour while the view slides",
      t6_44_a_side_band_survives_a_slide),
    INTEGRATION_TEST("T6.38", "a panned alpha media keeps the tiles anchored to the client",
      t6_38_alpha_pan_keeps_the_tiles_anchored),
    UNIT_TEST("T6.39", "a composite row matches the linear and area kernels",
      t6_39_row_composite_matches_the_kernel),
    UNIT_TEST("T6.43", "nearest samples the source pixel at the cell centre",
      t6_43_nearest_samples_the_cell_centre),
    INTEGRATION_TEST("T6.42", "each view is an object the caller allocates and owns",
      t6_42_view_objects_are_independent),
    TEST_TABLE_END,
};
