#include "../definc.h"
//

#include "test_phase4.h"
#include "test_core.h"
#include "fixtures.h"

#include <stdio.h>
#include <string.h>

#include "../media.h"
#include "../media_overlay.h"
#include "../image.h"
#include "../window.h"
#include "../loader.h"
#include "../mediatype.h"
#include "../input.h"
#include "../config.h"
#include "../stubs.h"
#include "../ui_bar.h"
#include "../util.h"

/* Phase 4 asserts the decoded pixels and the composite that puts them on
   screen: every fixture's expected colour comes from fixture_expected_pixel,
   so a format is golden only when the decoder reproduces it exactly. */

/* 20 probe coordinates in a 0..7 grid, scaled to the image being checked. */
static const int kProbe[20][2] = {
    { 0, 0 }, { 7, 7 }, { 3, 5 }, { 6, 1 }, { 5, 6 },
    { 1, 3 }, { 7, 0 }, { 0, 7 }, { 2, 4 }, { 4, 2 },
    { 6, 6 }, { 1, 5 }, { 3, 0 }, { 7, 3 }, { 5, 7 },
    { 2, 2 }, { 0, 4 }, { 4, 6 }, { 6, 3 }, { 3, 1 }
};

static void expect_decoded(Window* win, const char* fixture)
{
    expect(media_has_pixels(render_media(window_render(win))), "%s did not decode: %s", fixture, media_error_text(render_media(window_render(win))));
}

/* Golden check: size, RGBA shape and 20 exact probe pixels. `block` > 0 means
   the fixture's colour is a function of the block coordinate (JPEG).
   `tolerance` is 0 for lossless formats; a lossy format carries a per-channel
   bound. */
static void expect_golden_pixels(Window* win, const char* fixture, unsigned int seed,
                                 int w, int h, int block, int tolerance)
{
    const Image* im = test_media_image(render_media(window_render(win)));
    expect_decoded(win, fixture);
    if (!media_has_pixels(render_media(window_render(win)))) return;

    expect(im->w == w && im->h == h, "decoded %dx%d, the fixture is %dx%d",
           im->w, im->h, w, h);
    expect(image_byte_count(im) == (size_t)w * (size_t)h * 4,
           "a %dx%d decode carries %zu bytes, not %d", w, h, image_byte_count(im),
           w * h * 4);
    expect(im->bgra != NULL, "the decoded image has no pixel buffer");
    if (!im->bgra) return;

    for (int i = 0; i < 20; ++i) {
        int x = kProbe[i][0] * (w - 1) / 7;
        int y = kProbe[i][1] * (h - 1) / 7;

        int ex, ey;
        if (block > 1) { ex = x / block; ey = y / block; }
        else           { ex = x;       ey = y;       }

        int er, eg, eb, ea;
        fixture_expected_pixel(seed, ex, ey, &er, &eg, &eb, &ea);

        int r, g, b, a;
        test_image_px(im, x, y, &r, &g, &b, &a);
        expect(abs(r - er) <= tolerance && abs(g - eg) <= tolerance &&
               abs(b - eb) <= tolerance && a == ea,
               "pixel (%d,%d) is %d,%d,%d,%d; the fixture has %d,%d,%d,%d",
               x, y, r, g, b, a, er, eg, eb, ea);
    }
}

/* Every 8x8 macroblock of the JPEG fixture carries one colour, so the decoded
   block has to come back flat as well. */
static void expect_flat_blocks(const Image* im, int block)
{
    for (int by = 0; by + block <= im->h; by += block) {
        for (int bx = 0; bx + block <= im->w; bx += block) {
            int br, bg, bb, ba;
            test_image_px(im, bx, by, &br, &bg, &bb, &ba);
            for (int y = by; y < by + block; ++y) {
                for (int x = bx; x < bx + block; ++x) {
                    int r, g, b, a;
                    test_image_px(im, x, y, &r, &g, &b, &a);
                    expect(r == br && g == bg && b == bb && a == ba,
                           "block at (%d,%d) is not flat: pixel (%d,%d) is %d,%d,%d while "
                           "the block starts at %d,%d,%d", bx, by, x, y, r, g, b, br, bg, bb);
                }
            }
        }
    }
}

/* The pixels inside the display rectangle are the image, composited opaquely.
   The rectangle is the image clipped to the media area, so the clipped-away
   part is the difference between the image size and the visible size. */
static void expect_screen_matches_image(Window* win, const Frame* f, const Image* im)
{
    int x0, y0, x1, y1;
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    expect(x1 > x0 && y1 > y0, "no part of the %dx%d image is visible", im->w, im->h);
    if (x1 <= x0 || y1 <= y0) return;

    int origin_x = x0 - (im->w - (x1 - x0)) / 2;
    int origin_y = y0 - (im->h - (y1 - y0)) / 2;

    for (int i = 0; i < 8; ++i) {
        int sx = x0 + (x1 - x0 - 1) * i / 7;
        int sy = y0 + (y1 - y0 - 1) * i / 7;
        int ix = sx - origin_x;
        int iy = sy - origin_y;

        int er, eg, eb, ea;
        test_image_px(im, ix, iy, &er, &eg, &eb, &ea);

        int r, g, b, a;
        expect(test_frame_px(f, sx, sy, &r, &g, &b, &a), "screen pixel (%d,%d) is outside the capture", sx, sy);
        expect(r == er && g == eg && b == eb,
               "screen pixel (%d,%d) is %d,%d,%d; image pixel (%d,%d) is %d,%d,%d",
               sx, sy, r, g, b, ix, iy, er, eg, eb);
        expect(a == 255, "screen pixel (%d,%d) is not opaque", sx, sy);
    }
}

static void expect_display_background(const Frame* f, int x0, int y0, int x1, int y1)
{
    const Config* c = config();
    expect_region_is(f, x0, y0, x1, y1, c->display_bg[0], c->display_bg[1], c->display_bg[2], 255,
                     "area outside the image keeps the display background");
}

/* ---------------------------------------------------- T4.1 bmp decodes exactly */

static void t4_1_bmp_decodes_pixel_exact_body(Window* win)
{
    Frame* f = test_scene(win, "seed8.bmp", 640, 480);
    const Image* im = test_media_image(render_media(window_render(win)));

    expect(test_media_format(render_media(window_render(win))) == FMT_BMP, "the bmp fixture was identified as %s",
           mediatype_format_name(test_media_format(render_media(window_render(win)))));
    expect_golden_pixels(win, "seed8.bmp", 1, 8, 8, 0, 0);
    expect_screen_matches_image(win, f, im);

    /* A still image is not video or animation, so the default bar rule hides
       the control bar and the whole client area is media area. */
    expect(!ui_bar_is_visible(window_bar(win)), "the control bar is shown for a still image");
    expect_display_background(f, 0, 0, 31, 31);

    test_close_scene(win, f);
}

static void t4_1_bmp_decodes_pixel_exact(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t4_1_bmp_decodes_pixel_exact_body(win);
    window_destroy(win);
}

static void t4_2_jpeg_macroblocks_survive_body(Window* win)
{
    Frame* f = test_scene(win, "blocks32.jpg", 640, 480);
    const Image* im = test_media_image(render_media(window_render(win)));

    expect(test_media_format(render_media(window_render(win))) == FMT_JPG, "the jpg fixture was identified as %s",
           mediatype_format_name(test_media_format(render_media(window_render(win)))));
    /* Quality 100 leaves a flat block at most one LSB off its source colour;
       the macroblock structure is still exact. */
    expect_golden_pixels(win, "blocks32.jpg", 2, 32, 32, 8, 1);
    expect_flat_blocks(im, 8);
    expect_screen_matches_image(win, f, im);

    test_close_scene(win, f);
}

static void t4_2_jpeg_macroblocks_survive(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t4_2_jpeg_macroblocks_survive_body(win);
    window_destroy(win);
}

static void t4_3_png_decodes_pixel_exact_body(Window* win)
{
    Frame* f = test_scene(win, "seed64.png", 640, 480);
    const Image* im = test_media_image(render_media(window_render(win)));

    expect(test_media_format(render_media(window_render(win))) == FMT_PNG, "the png fixture was identified as %s",
           mediatype_format_name(test_media_format(render_media(window_render(win)))));
    expect_golden_pixels(win, "seed64.png", 7, 64, 64, 0, 0);
    expect_screen_matches_image(win, f, im);

    test_close_scene(win, f);
}

static void t4_3_png_decodes_pixel_exact(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t4_3_png_decodes_pixel_exact_body(win);
    window_destroy(win);
}

static void t4_4_tga_decodes_pixel_exact_body(Window* win)
{
    Frame* f = test_scene(win, "seed8.tga", 640, 480);
    const Image* im = test_media_image(render_media(window_render(win)));

    expect(test_media_format(render_media(window_render(win))) == FMT_TGA, "the tga fixture was identified as %s",
           mediatype_format_name(test_media_format(render_media(window_render(win)))));
    expect_golden_pixels(win, "seed8.tga", 1, 8, 8, 0, 0);
    expect_screen_matches_image(win, f, im);

    test_close_scene(win, f);
}

static void t4_4_tga_decodes_pixel_exact(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t4_4_tga_decodes_pixel_exact_body(win);
    window_destroy(win);
}

static void t4_5_ppm_decodes_pixel_exact_body(Window* win)
{
    Frame* f = test_scene(win, "seed8.ppm", 640, 480);
    const Image* im = test_media_image(render_media(window_render(win)));

    expect(test_media_format(render_media(window_render(win))) == FMT_PPM, "the ppm fixture was identified as %s",
           mediatype_format_name(test_media_format(render_media(window_render(win)))));
    expect_golden_pixels(win, "seed8.ppm", 1, 8, 8, 0, 0);
    expect_screen_matches_image(win, f, im);

    test_close_scene(win, f);
}

static void t4_5_ppm_decodes_pixel_exact(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t4_5_ppm_decodes_pixel_exact_body(win);
    window_destroy(win);
}

/* PGM carries one channel; the decoder turns it into R=G=B. */
static void t4_6_pgm_decodes_as_gray_body(Window* win)
{
    Frame* f = test_scene(win, "seed8.pgm", 640, 480);
    const Image* im = test_media_image(render_media(window_render(win)));

    expect(test_media_format(render_media(window_render(win))) == FMT_PGM, "the pgm fixture was identified as %s",
           mediatype_format_name(test_media_format(render_media(window_render(win)))));
    expect_decoded(win, "seed8.pgm");
    if (!media_has_pixels(render_media(window_render(win)))) { test_close_scene(win, f); return; }

    expect(im->w == 8 && im->h == 8, "decoded %dx%d, the fixture is 8x8", im->w, im->h);
    expect(image_byte_count(im) == 8 * 8 * 4,
           "the pgm decode holds %zu bytes, not an 8x8 RGBA buffer",
           image_byte_count(im));

    for (int i = 0; i < 20; ++i) {
        int x = kProbe[i][0];
        int y = kProbe[i][1];

        int gray = (int)fixture_gray_at(1, x, y);

        int r, g, b, a;
        test_image_px(im, x, y, &r, &g, &b, &a);
        expect(r == gray && g == gray && b == gray && a == 255,
               "pixel (%d,%d) is %d,%d,%d,%d; the fixture's gray value is %d",
               x, y, r, g, b, a, gray);
    }

    expect_screen_matches_image(win, f, im);

    test_close_scene(win, f);
}

static void t4_6_pgm_decodes_as_gray(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t4_6_pgm_decodes_as_gray_body(win);
    window_destroy(win);
}

/* ------------------------------------------------- T4.7 grayscale png expands */

static void t4_7_grayscale_png_expands_body(Window* win)
{
    /* libpng's grayscale PNG: the expand + gray-to-rgb transforms must produce
       three identical channels with a full alpha. */
    Frame* f = test_scene(win, "gray8.png", 640, 480);
    const Image* im = test_media_image(render_media(window_render(win)));
    expect_decoded(win, "gray8.png");

    if (media_has_pixels(render_media(window_render(win)))) {
        expect(image_byte_count(im) == 8 * 8 * 4,
               "the grayscale png came back with %zu bytes, not an 8x8 RGBA buffer",
               image_byte_count(im));
        for (int i = 0; i < 20; ++i) {
            int x = kProbe[i][0] * 7 / 7;
            int y = kProbe[i][1] * 7 / 7;

            int gray = (int)fixture_gray_at(1, x, y);

            int r, g, b, a;
            test_image_px(im, x, y, &r, &g, &b, &a);
            expect(r == g && g == b, "pixel (%d,%d) is %d,%d,%d: grayscale is not R=G=B", x, y, r, g, b);
            expect(r == gray && a == 255, "pixel (%d,%d) is %d,%d,%d,%d, expected gray %d",
                   x, y, r, g, b, a, gray);
        }
        expect_screen_matches_image(win, f, im);
    }

    test_close_scene(win, f);
}

static void t4_7_grayscale_png_expands(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t4_7_grayscale_png_expands_body(win);
    window_destroy(win);
}

/* ------------------------------------------------ T4.8 the alpha channel lives */

static void t4_8_alpha_survives_decode_body(Window* win)
{
    Frame* f = test_scene(win, "alpha8.png", 640, 480);
    const Image* im = test_media_image(render_media(window_render(win)));
    expect_decoded(win, "alpha8.png");

    if (media_has_pixels(render_media(window_render(win)))) {
        int opaque = 0;
        for (int i = 0; i < 20; ++i) {
            int x = kProbe[i][0] * 7 / 7;
            int y = kProbe[i][1] * 7 / 7;

            int er, eg, eb, ea;
            fixture_expected_pixel(4, x, y, &er, &eg, &eb, &ea);
            unsigned int want_a = fixture_alpha_at(4, x, y);

            int r, g, b, a;
            test_image_px(im, x, y, &r, &g, &b, &a);
            expect((unsigned int)a == want_a, "pixel (%d,%d) has alpha %d, the fixture has %u",
                   x, y, a, want_a);
            expect(r == er && g == eg && b == eb, "pixel (%d,%d) is %d,%d,%d, the fixture has %d,%d,%d",
                   x, y, r, g, b, er, eg, eb);
            if (a == 255) ++opaque;
        }
        expect(opaque < 20, "every alpha sample is 255: the alpha channel was not read");

        /* Alpha-aware compositing: over a solid media background a pixel with
           alpha a shows (rgb*a + bg*(255-a) + 127)/255. */
        config_set("media-background-mode", "solid");
        test_config_set_colour("media-background", 200, 100, 50);
        ui_invalidate(window_render(win));
        test_frame_free(f);
        f = test_frame_capture(win, window_render(win));

        for (int i = 0; i < 8; ++i) {
            int x = kProbe[i][0];
            int y = kProbe[i][1];

            int er, eg, eb, ea;
            test_image_px(im, x, y, &er, &eg, &eb, &ea);

            const Config* c = config();
            int br = c->media_bg[0], bg = c->media_bg[1], bb = c->media_bg[2];
            int inv = 255 - ea;
            int sr = (er * ea + br * inv + 127) / 255;
            int sg = (eg * ea + bg * inv + 127) / 255;
            int sb = (eb * ea + bb * inv + 127) / 255;

            int origin_x, origin_y, unused;
            test_media_display_rect(render_media(window_render(win)), &origin_x, &origin_y, &unused, &unused);

            int r, g, b, a;
            expect(test_frame_px(f, origin_x + x, origin_y + y, &r, &g, &b, &a),
                   "screen pixel (%d,%d) is outside the capture", origin_x + x, origin_y + y);
            expect(r == sr && g == sg && b == sb,
                   "screen pixel (%d,%d) is %d,%d,%d; media pixel (%d,%d) with alpha %d "
                   "blends to %d,%d,%d over %d,%d,%d",
                   origin_x + x, origin_y + y, r, g, b, x, y, ea, sr, sg, sb, br, bg, bb);
            expect(a == 255, "the composite is never transparent");
        }
    }

    test_close_scene(win, f);
}

static void t4_8_alpha_survives_decode(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t4_8_alpha_survives_decode_body(win);
    window_destroy(win);
}

/* --------------------------------------------------- T4.9 16-bit samples round */

static void t4_9_16bit_samples_round_body(Window* win)
{
    Frame* f = test_scene(win, "sample16.png", 640, 480);
    const Image* im = test_media_image(render_media(window_render(win)));
    expect_decoded(win, "sample16.png");

    if (media_has_pixels(render_media(window_render(win)))) {
        expect(im->w == 8 && im->h == 8, "decoded %dx%d, the fixture is 8x8", im->w, im->h);

        int truncation_matches = 0;
        for (int i = 0; i < 20; ++i) {
            int x = kProbe[i][0] * 7 / 7;
            int y = kProbe[i][1] * 7 / 7;

            int r, g, b, a;
            test_image_px(im, x, y, &r, &g, &b, &a);

            for (int ch = 0; ch < 3; ++ch) {
                unsigned int sample = fixture_png16_sample(5, x, y, ch);
                unsigned int rounded = (sample + 128u) / 256u;
                unsigned int got = (unsigned int)(ch == 0 ? r : (ch == 1 ? g : b));

                expect(got == rounded, "16-bit sample %u at (%d,%d,%d) decoded to %u, not the rounded %u",
                       sample, x, y, ch, got, rounded);
                if (got == (sample >> 8)) ++truncation_matches;
            }
            expect(a == 255, "pixel (%d,%d) has alpha %d; a 16-bit RGB png is opaque", x, y, a);
        }

        /* Every sample in this fixture ends in 0xFF, so rounding always differs
           from taking the high byte: no probe can pass on truncation. */
        expect(truncation_matches == 0, "%d probe channels decoded by truncation", truncation_matches);

        expect_screen_matches_image(win, f, im);
    }

    test_close_scene(win, f);
}

static void t4_9_16bit_samples_round(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t4_9_16bit_samples_round_body(win);
    window_destroy(win);
}

/* ----------------------------------------------- T4.10 the three-plane psd */

static void t4_10_psd_three_planes_body(Window* win)
{
    /* doc/media-fixtures.md describes this fixture: 12x9, three uncompressed
       8-bit planes (R, G, B), no alpha channel. */
    Frame* f = test_scene(win, "sample.psd", 640, 480);
    const Image* im = test_media_image(render_media(window_render(win)));
    expect_decoded(win, "sample.psd");

    if (media_has_pixels(render_media(window_render(win)))) {
        expect(test_media_format(render_media(window_render(win))) == FMT_PSD, "the psd fixture was identified as %s",
               mediatype_format_name(test_media_format(render_media(window_render(win)))));
        expect_golden_pixels(win, "sample.psd", 6, 12, 9, 0, 0);

        for (int i = 0; i < 20; ++i) {
            int x = kProbe[i][0] * 11 / 7;
            int y = kProbe[i][1] * 8 / 7;
            int r, g, b, a;
            test_image_px(im, x, y, &r, &g, &b, &a);
            expect(a == 255, "pixel (%d,%d) has alpha %d; a three-plane psd is opaque", x, y, a);
        }
        expect_screen_matches_image(win, f, im);
    }

    test_close_scene(win, f);
}

static void t4_10_psd_three_planes(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t4_10_psd_three_planes_body(win);
    window_destroy(win);
}

/* ---------------------------------------------- T4.11 a corrupt file reports */

static void t4_11_corrupt_file_reports_library_message_body(Window* win)
{
    Frame* f = test_scene(win, "truncated.png", 640, 480);
    const char* err = media_error_text(render_media(window_render(win)));

    expect(!media_has_pixels(render_media(window_render(win))), "a truncated png decoded into pixels");
    expect(err && err[0], "the error view has no technical message");
    expect(test_media_format(render_media(window_render(win))) == FMT_PNG, "a truncated png is reported as %s",
           mediatype_format_name(test_media_format(render_media(window_render(win)))));

    /* The message is the library's own: libpng reads the header, then fails in
       the image data with "Read Error". */
    expect(err && strstr(err, "libpng") != NULL, "the message does not name the library: \"%s\"", err ? err : "(empty)");
    expect(err && strstr(err, "Read Error") != NULL, "the message does not carry libpng's text: \"%s\"", err ? err : "(empty)");
    /* The file is named by its name only, never by the directory it lives in. */
    expect(err && strstr(err, "truncated.png") != NULL,
           "the message does not name the file: \"%s\"", err ? err : "(empty)");
    expect(err && strstr(err, selftest_media_dir()) == NULL,
           "the message names the whole path: \"%s\"", err ? err : "(empty)");

    int left, right;
    int rows = test_ink_extent(f, 0, f->h, &left, &right);
    expect(rows >= 0 && right > left, "the error text is not drawn (ink columns %d..%d)", left, right);

    expect(test_media_open_button(media_overlay(render_media(window_render(win)))) != NULL, "the error view has no Open Externally control");
    expect(test_ui_control_is_shown(test_media_open_button(media_overlay(render_media(window_render(win))))), "the Open Externally control is hidden for a failed load");

    test_close_scene(win, f);

    /* The same path carries stb's reason for a file it cannot parse. */
    {
        char* p = fixture_path("truncated_bmp.bmp");
        render_load(window_render(win), p);
        free(p);
        err = media_error_text(render_media(window_render(win)));
        expect(!media_has_pixels(render_media(window_render(win))), "a 3-byte bmp decoded into pixels");
        expect(err && strstr(err, "stb") != NULL,
               "the bmp error does not name the library: \"%s\"", err ? err : "(empty)");
        expect(err && strstr(err, "unknown image type") != NULL,
               "the bmp error does not carry stb's reason: \"%s\"", err ? err : "(empty)");
    }

    {
        char* p = fixture_path("truncated.jpg");
        render_load(window_render(win), p);
        free(p);
        err = media_error_text(render_media(window_render(win)));
        expect(!media_has_pixels(render_media(window_render(win))), "a truncated jpeg decoded into pixels");
        expect(test_media_format(render_media(window_render(win))) == FMT_JPG, "a truncated jpeg is reported as %s",
               mediatype_format_name(test_media_format(render_media(window_render(win)))));
        /* libjpeg reads the header, runs out of scan data, and names itself. */
        expect(err && strstr(err, "libjpeg") != NULL,
               "the jpeg error does not name the library: \"%s\"", err ? err : "(empty)");
        expect(err && strstr(err, "scanlines") != NULL,
               "the jpeg error does not carry libjpeg's reason: \"%s\"", err ? err : "(empty)");
    }

    {
        char* p = fixture_path("header_only.jpg");
        render_load(window_render(win), p);
        free(p);
        err = media_error_text(render_media(window_render(win)));
        expect(!media_has_pixels(render_media(window_render(win))), "a header-only jpeg decoded into pixels");
        expect(err && strstr(err, "libjpeg could not read the header") != NULL,
               "the header-only jpeg is not reported as a header failure: \"%s\"",
               err ? err : "(empty)");
    }

    {
        char* p = fixture_path("empty.png");
        render_load(window_render(win), p);
        free(p);
        err = media_error_text(render_media(window_render(win)));
        expect(!media_has_pixels(render_media(window_render(win))), "a 0-byte png decoded into pixels");
        expect(err && err[0], "an empty file produces no error text");
    }
}

static void t4_11_corrupt_file_reports_library_message(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t4_11_corrupt_file_reports_library_message_body(win);
    window_destroy(win);
}

/* --------------------------------------------- T4.12 1x1 and 8000x2000 work */

static void t4_12_extreme_sizes_decode_body(Window* win)
{
    Frame* f = test_scene(win, "dot.png", 640, 480);
    const Image* im = test_media_image(render_media(window_render(win)));
    expect_decoded(win, "dot.png");

    if (media_has_pixels(render_media(window_render(win)))) {
        expect(im->w == 1 && im->h == 1, "the 1x1 fixture decoded as %dx%d", im->w, im->h);
        expect(image_byte_count(im) == 4, "a 1x1 image holds %zu bytes, not 4",
               image_byte_count(im));

        int er, eg, eb, ea;
        fixture_expected_pixel(3, 0, 0, &er, &eg, &eb, &ea);
        int r, g, b, a;
        test_image_px(im, 0, 0, &r, &g, &b, &a);
        expect(r == er && g == eg && b == eb && a == ea,
               "the single pixel is %d,%d,%d,%d; the fixture has %d,%d,%d,%d",
               r, g, b, a, er, eg, eb, ea);
        expect_screen_matches_image(win, f, im);
    }
    test_close_scene(win, f);

    /* 8000x2000 is not a limit anywhere: the buffer is w*h*4 bytes on the heap,
       and only the part that fits on screen is composited. */
    f = test_scene(win, "huge.ppm", 640, 480);
    const Image* big = test_media_image(render_media(window_render(win)));
    expect_decoded(win, "huge.ppm");

    if (media_has_pixels(render_media(window_render(win)))) {
        expect(big->w == 8000 && big->h == 2000, "the 8000x2000 fixture decoded as %dx%d",
               big->w, big->h);
        expect(image_byte_count(big) == (size_t)8000 * 2000 * 4,
               "the 8000x2000 image holds %zu bytes, not %zu",
               image_byte_count(big), (size_t)8000 * 2000 * 4);

        int x0, y0, x1, y1;
        test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
        expect(x1 - x0 == f->w && y1 - y0 == f->h,
               "only %dx%d of the client area shows the oversized image", x1 - x0, y1 - y0);

        /* The centre of the media area is the centre of the image. */
        int ix = big->w / 2, iy = big->h / 2;
        int er, eg, eb, ea;
        fixture_expected_pixel(9, ix, iy, &er, &eg, &eb, &ea);

        int sx = f->w / 2, sy = f->h / 2;
        int r, g, b, a;
        expect(test_frame_px(f, sx, sy, &r, &g, &b, &a), "the centre of the client is outside the capture");
        expect(r == er && g == eg && b == eb,
               "screen pixel (%d,%d) is %d,%d,%d; image centre (%d,%d) is %d,%d,%d",
               sx, sy, r, g, b, ix, iy, er, eg, eb);
    }

    test_close_scene(win, f);
}

static void t4_12_extreme_sizes_decode(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t4_12_extreme_sizes_decode_body(win);
    window_destroy(win);
}

/* ----------------------------------------------- T4.13 the Open Externally */

static void t4_13_open_externally_control_body(Window* win)
{
    Frame* f = test_scene(win, "truncated.png", 640, 480);
    char* path = fixture_path("truncated.png");

    expect(test_ui_click_button(win, test_media_open_button(media_overlay(render_media(window_render(win))))), "the Open Externally control could not be clicked");

    const char* opened = test_last_open();
    expect(opened && strcmp(opened, path) == 0,
           "Open Externally opened \"%s\", expected \"%s\"", opened ? opened : "(nothing)", path);
    expect(test_input_command_exec_count(CMD_OPEN_EXTERNALLY) >= 1,
           "clicking the control ran no command");

    /* A decoded image has nothing to open: the control is not shown, and a
       hidden control cannot be clicked. */
    test_media_clear(render_media(window_render(win)));
    Frame* good = test_scene(win, "seed8.png", 640, 480);
    expect(!test_ui_control_is_shown(test_media_open_button(media_overlay(render_media(window_render(win))))),
           "the Open Externally control is shown for a media item that decoded");
    expect(!test_ui_click_button(win, test_media_open_button(media_overlay(render_media(window_render(win))))), "a hidden control can still be clicked");
    expect(strcmp(test_last_open(), path) == 0, "clicking a hidden control opened something");

    free(path);
    test_close_scene(win, f);
    test_close_scene(win, good);
}

static void t4_13_open_externally_control(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t4_13_open_externally_control_body(win);
    window_destroy(win);
}

/* --------------------------------------------- T4.14 stills need no DLLs */

static void t4_14_stills_decode_without_a_dll_body(Window* win)
{
    /* Every still format decodes from code linked into the exe, so nothing has
       been loaded from a DLL: FFmpeg is only pulled in when a video is opened. */
    static const char* stills[] = { "seed8.bmp", "blocks32.jpg", "seed64.png",
                                    "seed8.tga", "sample.psd", "seed8.ppm", "seed8.pgm" };

    for (int i = 0; i < (int)(sizeof(stills) / sizeof(stills[0])); ++i) {
        char* path = fixture_path(stills[i]);
        expect(render_load(window_render(win), path), "%s failed to decode: %s", stills[i],
               media_error_text(render_media(window_render(win))));
        free(path);
    }
    test_media_clear(render_media(window_render(win)));

    expect(GetModuleHandleW(L"avcodec-63.dll") == NULL, "avcodec was loaded while decoding still images");
    expect(GetModuleHandleW(L"avformat-63.dll") == NULL, "avformat was loaded while decoding still images");
    expect(GetModuleHandleW(L"avutil-61.dll") == NULL, "avutil was loaded while decoding still images");
    expect(GetModuleHandleW(L"swresample-7.dll") == NULL, "swresample was loaded while decoding still images");
    expect(GetModuleHandleW(L"swscale-10.dll") == NULL, "swscale was loaded while decoding still images");
}

static void t4_14_stills_decode_without_a_dll(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t4_14_stills_decode_without_a_dll_body(win);
    window_destroy(win);
}

/* --------------------------------- T4.15 wrapped error text stays inside the
   media area: each line is measured with the font that draws it, so no glyph
   can cross the padding into the display background. */

static void t4_15_error_text_stays_inside_the_media_area_body(Window* win)
{
    /* Narrow frames force both wrapping and a cut inside a long path token. */
    static const int widths[] = { 200, 120 };
    const int overhang = 2;      /* ink may run a pixel or two past a glyph's advance */

    for (int i = 0; i < (int)(sizeof(widths) / sizeof(widths[0])); ++i) {
        Frame* f = test_scene(win, "truncated.png", widths[i], 160);
        int pad  = dpi_scale(config()->bar_pad, (int)window_dpi(win));

        int left, right;
        int ink = test_ink_extent(f, 0, f->h, &left, &right);

        expect(ink > 0, "the error view drew nothing in a %dx%d frame", f->w, f->h);
        expect(left >= pad - overhang, "error text starts at column %d in a %d px frame with %d px padding",
               left, f->w, pad);
        expect(right <= f->w - pad - 1 + overhang, "error text ends at column %d in a %d px frame with %d px padding",
               right, f->w, pad);

        test_close_scene(win, f);
    }
}

static void t4_15_error_text_stays_inside_the_media_area(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t4_15_error_text_stays_inside_the_media_area_body(win);
    window_destroy(win);
}

/* ------------------------------- T4.25 one channel: a grayscale JPEG is a
   gray triple, and the 8x8 blocks stay flat. */

static void t4_25_grayscale_jpeg_expands_to_gray_body(Window* win)
{
    char* path = fixture_path("gray_blocks32.jpg");
    render_load(window_render(win), path);
    free(path);

    expect_decoded(win, "gray_blocks32.jpg");
    if (!media_has_pixels(render_media(window_render(win)))) return;

    const Image* im = test_media_image(render_media(window_render(win)));
    expect(im->w == 32 && im->h == 32, "the grayscale JPEG decoded as %dx%d",
           im->w, im->h);

    for (int i = 0; i < 20; ++i) {
        int x = kProbe[i][0] * 31 / 7;
        int y = kProbe[i][1] * 31 / 7;
        unsigned int want = fixture_gray_at(2u, x / 8, y / 8);

        int r, g, b, a;
        test_image_px(im, x, y, &r, &g, &b, &a);

        expect(r == g && g == b, "a grayscale pixel is %d,%d,%d", r, g, b);
        expect(abs(r - (int)want) <= 1, "pixel (%d,%d) is %d; its block's gray is %u",
               x, y, r, want);
        expect(a == 255, "a grayscale pixel carries alpha %d", a);
    }

    expect_flat_blocks(im, 8);
}

static void t4_25_grayscale_jpeg_expands_to_gray(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t4_25_grayscale_jpeg_expands_to_gray_body(win);
    window_destroy(win);
}

/* ------------------------------- T4.26 four channels: a CMYK JPEG's key
   sample scales every primary down, and the blocks stay flat. */

static void t4_26_cmyk_jpeg_applies_its_key_body(Window* win)
{
    char* path = fixture_path("cmyk_blocks32.jpg");
    render_load(window_render(win), path);
    free(path);

    expect_decoded(win, "cmyk_blocks32.jpg");
    if (!media_has_pixels(render_media(window_render(win)))) return;

    const Image* im = test_media_image(render_media(window_render(win)));
    expect(im->w == 32 && im->h == 32, "the CMYK JPEG decoded as %dx%d", im->w, im->h);

    for (int i = 0; i < 20; ++i) {
        int x = kProbe[i][0] * 31 / 7;
        int y = kProbe[i][1] * 31 / 7;

        int er, eg, eb;
        fixture_cmyk_pixel(2u, x, y, &er, &eg, &eb);

        int r, g, b, a;
        test_image_px(im, x, y, &r, &g, &b, &a);

        /* Each sample comes back within one unit of what was written, and the
           key multiplies it, so a channel can be off by two. Ignoring the key
           would put the channels off by more than a hundred. */
        expect(abs(r - er) <= 2 && abs(g - eg) <= 2 && abs(b - eb) <= 2,
               "pixel (%d,%d) is %d,%d,%d; the stored CMYK samples give %d,%d,%d",
               x, y, r, g, b, er, eg, eb);
        expect(a == 255, "a CMYK pixel carries alpha %d", a);
    }

    expect_flat_blocks(im, 8);
}

static void t4_26_cmyk_jpeg_applies_its_key(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t4_26_cmyk_jpeg_applies_its_key_body(win);
    window_destroy(win);
}

/* ---------------- T4.29 a file name with non-ASCII characters decodes */

static void t4_29_non_ascii_name_decodes_body(Window* win)
{

    char*  name  = heap_dup_w(L"\u30AA\u30F3\u25CB.png");   /* unicode name */
    char*  path  = fixture_path(name);
    char*  seed  = fixture_path("seed8.png");
    size_t len   = 0;
    char*  bytes = heap_read_file(seed, &len);
    expect(bytes != NULL && len > 0, "the seed fixture could not be read: %s",
           util_last_error());
    expect(heap_write_file(path, bytes, len),
           "could not write the unicode-named fixture: %s", util_last_error());
    free(bytes); free(seed);

    expect(render_load(window_render(win), path), "the unicode-named PNG did not decode: %s",
           media_error_text(render_media(window_render(win))));
    const Image* im = test_media_image(render_media(window_render(win)));
    expect(im != NULL && im->w == 8 && im->h == 8, "the unicode-named PNG decoded as %dx%d",
           im ? im->w : 0, im ? im->h : 0);
    if (im) {
        for (int y = 0; y < 8; ++y) {
            for (int x = 0; x < 8; ++x) {
                int er, eg, eb, ea, r, g, b, a;
                fixture_expected_pixel(1, x, y, &er, &eg, &eb, &ea);
                test_image_px(im, x, y, &r, &g, &b, &a);
                expect(r == er && g == eg && b == eb && a == ea,
                       "pixel (%d,%d) is %d,%d,%d,%d; the fixture has %d,%d,%d,%d",
                       x, y, r, g, b, a, er, eg, eb, ea);
            }
        }
    }
    free(path);
    free(name);
}

static void t4_29_non_ascii_name_decodes(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t4_29_non_ascii_name_decodes_body(win);
    window_destroy(win);
}

/* --------------------------------------- T4.30 an overlay owns its own button */

static void t4_30_two_overlays_own_their_own_buttons_body(Window* win)
{
    expect(window_handle(win) != NULL, "no window to attach an overlay to");

    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bmp = CreateCompatibleBitmap(dc, 200, 120);
    SelectObject(dc, bmp);

    MediaOverlay a, b;
    media_overlay_init(&a);
    media_overlay_init(&b);

    media_overlay_draw_error(&a, win, dc, 200, 120, 0, 0, "the first item failed");
    media_overlay_draw_error(&b, win, dc, 200, 120, 0, 0, "the second item failed");

    HWND btn_a = test_media_open_button(&a);
    HWND btn_b = test_media_open_button(&b);
    expect(btn_a && btn_b, "a drawn error view has no Open Externally control");
    expect(btn_a != btn_b, "two overlays share one control");
    expect(test_ui_control_is_shown(btn_a) && test_ui_control_is_shown(btn_b),
           "a drawn error view left its control hidden");

    media_overlay_hide_open_button(&a);
    expect(!test_ui_control_is_shown(btn_a), "hiding an overlay left its control shown");
    expect(test_ui_control_is_shown(btn_b), "hiding one overlay hid the other's control");

    media_overlay_fini(&a);
    media_overlay_fini(&b);
    expect(!IsWindow(btn_a) && !IsWindow(btn_b), "a finished overlay left its control alive");

    DeleteObject(bmp);
    DeleteDC(dc);
}

static void t4_30_two_overlays_own_their_own_buttons(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t4_30_two_overlays_own_their_own_buttons_body(win);
    window_destroy(win);
}
const Test phase4_tests[] = {
    { "T4.1", "the bmp fixture decodes pixel-for-pixel", t4_1_bmp_decodes_pixel_exact },
    { "T4.2", "jpeg macroblocks survive the round trip", t4_2_jpeg_macroblocks_survive },
    { "T4.3", "the libpng fixture decodes pixel-for-pixel", t4_3_png_decodes_pixel_exact },
    { "T4.4", "the tga fixture decodes pixel-for-pixel", t4_4_tga_decodes_pixel_exact },
    { "T4.5", "the ppm fixture decodes pixel-for-pixel", t4_5_ppm_decodes_pixel_exact },
    { "T4.6", "a pgm decodes to a gray R=G=B triple", t4_6_pgm_decodes_as_gray },
    { "T4.7", "a grayscale png expands to R=G=B", t4_7_grayscale_png_expands },
    { "T4.8", "the alpha channel survives the decode", t4_8_alpha_survives_decode },
    { "T4.9", "16-bit samples round, never truncate", t4_9_16bit_samples_round },
    { "T4.10", "the uncompressed three-plane psd decodes", t4_10_psd_three_planes },
    { "T4.11", "a corrupt file reports the library's own message", t4_11_corrupt_file_reports_library_message },
    { "T4.12", "1x1 and 8000x2000 decode with no limits", t4_12_extreme_sizes_decode },
    { "T4.13", "the Open Externally control opens the failed file", t4_13_open_externally_control },
    { "T4.14", "decoding stills loads no DLL", t4_14_stills_decode_without_a_dll },
    { "T4.15", "wrapped error text stays inside the media area", t4_15_error_text_stays_inside_the_media_area },
    { "T4.25", "a grayscale JPEG expands to a gray triple", t4_25_grayscale_jpeg_expands_to_gray },
    { "T4.26", "a CMYK JPEG scales its primaries by the key", t4_26_cmyk_jpeg_applies_its_key },
    { "T4.29", "a file name with non-ASCII characters decodes", t4_29_non_ascii_name_decodes },
    { "T4.30", "each overlay owns its own Open Externally control", t4_30_two_overlays_own_their_own_buttons },
    { NULL, NULL, NULL },   /* end of table */
};
