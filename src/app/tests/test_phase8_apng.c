#include "../definc.h"
//

#include "test_phase8.h"
#include "test_core.h"
#include "fixtures.h"
#include "fixtures_apng.h"

#include <stdio.h>
#include <string.h>

#include "../loader.h"
#include "../mediatype.h"
#include "../image.h"
#include "../util.h"

/* Phase 8 (APNG): what libpng learns from acTL/fcTL, how frames composite onto
   the canvas, how the loader interface's statuses, seeking and cancellation
   behave - and that a still PNG decodes exactly as before. */

/* ---------------------------------------------------------------- helpers */

static const Loader* png_handler(void)
{
    const Loader* l = loader_find_format(FMT_PNG);
    expect(l && loader_decoder_ready(l), "the libpng handler is not wired up");
    return l;
}

/* Open a fixture through the libpng handler. */
static LoadStatus png_open(const char* fixture, bool streaming,
                           CancelCheckFn cancel, void* cookie,
                           LoaderCtx** ctx, LoaderInfo* info)
{
    char* path = fixture_path(fixture);
    MediaProbe probe;
    const Loader* l = png_handler();

    memset(info, 0, sizeof(*info));
    *ctx = NULL;

    if (!l || !test_mediatype_probe_file(path, &probe)) {
        expect(false, "the probe of %s failed: %s", fixture, mediatype_error_text(&probe));
        free(path);
        return LOAD_ERROR;
    }

    LoaderOptions opts;
    opts.stream_frames = streaming;
    opts.app = test_app();

    ByteSource src;
    if (!source_open(&probe, &src)) {
        expect(false, "the stream of %s could not be opened: %s", fixture, util_last_error());
        free(path);
        return LOAD_ERROR;
    }
    LoadStatus st = l->open(&src, &opts, cancel, cookie, ctx, info);

    mediatype_probe_fini(&probe);
    free(path);
    return st;
}

/* Every pixel of `im` is the fixture colour of palette index `index`. */
static void expect_flat(const Image* im, int index, int alpha, const char* what)
{
    if (!image_is_valid(im)) { expect(false, "%s carries no pixels", what); return; }

    int er, eg, eb;
    fixture_apng_color(index, &er, &eg, &eb);
    for (int y = 0; y < im->h && test_failure_count() <= 8; ++y) {
        for (int x = 0; x < im->w; ++x) {
            int r, g, b, a;
            if (!test_image_px(im, x, y, &r, &g, &b, &a)) {
                expect(false, "%s has no pixel (%d,%d)", what, x, y);
                return;
            }
            expect(r == er && g == eg && b == eb && a == alpha,
                   "%s pixel (%d,%d) is %d,%d,%d,%d; the fixture has %d,%d,%d,%d",
                   what, x, y, r, g, b, a, er, eg, eb, alpha);
        }
    }
}

static void expect_color_at(const Image* im, int x, int y, int index, int alpha,
                            const char* what)
{
    int er, eg, eb, r, g, b, a;
    if (!test_image_px(im, x, y, &r, &g, &b, &a)) {
        expect(false, "%s has no pixel (%d,%d)", what, x, y);
        return;
    }
    fixture_apng_color(index, &er, &eg, &eb);
    expect(r == er && g == eg && b == eb && a == alpha,
           "%s pixel (%d,%d) is %d,%d,%d,%d; the fixture has %d,%d,%d,%d",
           what, x, y, r, g, b, a, er, eg, eb, alpha);
}

static void expect_blank_at(const Image* im, int x, int y, const char* what)
{
    int r, g, b, a;
    if (!test_image_px(im, x, y, &r, &g, &b, &a)) {
        expect(false, "%s has no pixel (%d,%d)", what, x, y);
        return;
    }
    expect(a == 0, "%s pixel (%d,%d) has alpha %d; nothing was painted there",
           what, x, y, a);
}

/* The canvas value of a blended frame, computed the same way the fixture was
   written. */
static void expect_composite_at(const Image* im, int x, int y,
                                int blend, int dst_index, int dst_alpha,
                                int src_index, int src_alpha, const char* what)
{
    int dr, dg, db, sr, sg, sb, er, eg, eb, ea;
    int r, g, b, a;
    if (!test_image_px(im, x, y, &r, &g, &b, &a)) {
        expect(false, "%s has no pixel (%d,%d)", what, x, y);
        return;
    }
    fixture_apng_color(dst_index, &dr, &dg, &db);
    fixture_apng_color(src_index, &sr, &sg, &sb);
    fixture_apng_composite(blend, dr, dg, db, dst_alpha, sr, sg, sb, src_alpha,
                           &er, &eg, &eb, &ea);
    expect(r == er && g == eg && b == eb && a == ea,
           "%s pixel (%d,%d) is %d,%d,%d,%d; compositing gives %d,%d,%d,%d",
           what, x, y, r, g, b, a, er, eg, eb, ea);
}

static bool pixels_equal(const Image* a, const Image* b)
{
    if (!image_is_valid(a) || !image_is_valid(b)) return false;
    if (a->w != b->w || a->h != b->h) return false;
    return memcmp(a->bgra, b->bgra, image_byte_count(a)) == 0;
}

/* Walk every frame with first() + next(). Returns the status that ended the run. */
static LoadStatus walk_frames(const Loader* l, LoaderCtx* ctx, Image* out,
                              FrameInfo* fi, int expected)
{
    LoadStatus st = l->first(ctx, out, false, fi, NULL, NULL);
    int seen = 0;
    while (st == LOAD_OK) {
        ++seen;
        if (seen > expected) return st;   /* the file has more frames than asked */
        st = l->next(ctx, out, fi, NULL, NULL);
    }
    if (seen != expected)
        expect(false, "walking the frames stopped after %d of %d", seen, expected);
    return st;
}

typedef struct CancelProbe { int calls; int stop_after; } CancelProbe;

static bool cancel_after(void* cookie)
{
    CancelProbe* p = (CancelProbe*)cookie;
    return p && ++p->calls >= p->stop_after;
}

/* --------------------------------------- T8.40 geometry, frames, loop counts */

static void t8_40_geometry_frames_and_plays(void)
{
    require_fixture_apng4_png();
    require_fixture_apng_hidden_png();
    require_fixture_apng_loop3_png();
    require_fixture_apng_once_png();
    require_fixture_apng_one_png();
    require_fixture_apng_partial_png();
    require_fixture_png_interlaced_png();
    static const struct { const char* name; int w, h, frames, loops; } cases[] = {
        { "apng4.png",         8,  8, 4, 0 },   /* num_plays 0: loop forever */
        { "apng_once.png",     6,  6, 2, 1 },
        { "apng_loop3.png",    6,  6, 3, 3 },
        { "apng_one.png",      6,  6, 1, 0 },   /* acTL with one frame */
        { "apng_hidden.png",   8,  8, 2, 0 },   /* the hidden background frame is not counted */
        { "apng_partial.png", 16, 12, 3, 0 },
        { "png_interlaced.png", 8, 8, 1, 1 },   /* no acTL at all */
    };

    const Loader* l = png_handler();
    for (size_t i = 0; i < countof(cases); ++i) {
        LoaderCtx* ctx;
        LoaderInfo info;
        LoadStatus st = png_open(cases[i].name, true, NULL, NULL, &ctx, &info);

        expect(st == LOAD_OK, "opening %s failed: %s", cases[i].name, util_last_error());
        if (st == LOAD_OK) {
            expect(info.width  == cases[i].w,     "%s reports a %d wide screen; the fixture is %d",
                   cases[i].name, info.width, cases[i].w);
            expect(info.height == cases[i].h,     "%s reports a %d high screen; the fixture is %d",
                   cases[i].name, info.height, cases[i].h);
            expect(info.frames == cases[i].frames, "%s reports %d frames; the fixture has %d",
                   cases[i].name, info.frames, cases[i].frames);
            expect(info.loops  == cases[i].loops,  "%s reports %d loops; the fixture has %d",
                   cases[i].name, info.loops, cases[i].loops);
            l->close(ctx);
        }
    }
}

/* -------------------------------------- T8.41 frame order, delays, LOAD_END */

static void t8_41_frame_order_and_delays(void)
{
    require_fixture_apng4_png();
    const Loader* l = png_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (png_open("apng4.png", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    static const int want_index[4] = { 0, 1, 2, 3 };
    static const int want_delay[4] = { 100, 200, 300, 400 };
    static const int want_color[4] = { 1, 17, 33, 51 };

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;
    memset(&fi, 0, sizeof(fi));

    LoadStatus st = l->first(ctx, &out, true, &fi, NULL, NULL);
    expect(st == LOAD_OK, "the first frame of apng4.png failed: %s", util_last_error());

    for (int i = 0; i < 4 && st == LOAD_OK; ++i) {
        expect(fi.index == want_index[i], "frame %d is reported as index %d", i, fi.index);
        expect(fi.delay_ms == want_delay[i], "frame %d has a %d ms delay; the fixture has %d",
               i, fi.delay_ms, want_delay[i]);
        expect_flat(&out, want_color[i], 255, "apng4.png frame");

        st = l->next(ctx, &out, &fi, NULL, NULL);
    }

    expect(st == LOAD_END, "after the last frame next() returned %d, not LOAD_END", (int)st);

    /* LOAD_END changes nothing: neither the pixels nor the frame info. */
    int before_index = fi.index, before_delay = fi.delay_ms;
    st = l->next(ctx, &out, &fi, NULL, NULL);
    expect(st == LOAD_END, "next() past the end returned %d", (int)st);
    expect(fi.index == before_index && fi.delay_ms == before_delay,
           "LOAD_END rewrote the frame info to index %d, %d ms", fi.index, fi.delay_ms);
    expect_flat(&out, want_color[3], 255, "apng4.png after LOAD_END");

    image_fini(&out);
    l->close(ctx);
}

/* ------------------------------------- T8.42 a still PNG stays a single frame */

static void t8_42_still_pngs_stay_single_frame(void)
{
    require_fixture_alpha8_png();
    require_fixture_clear8_png();
    require_fixture_gray8_png();
    require_fixture_png_interlaced_png();
    require_fixture_sample16_png();
    require_fixture_seed64_png();
    const Loader* l = png_handler();

    static const struct { const char* name; int w, h; } cases[] = {
        { "seed64.png",      64, 64 },
        { "gray8.png",       8,  8 },
        { "sample16.png",    8,  8 },
        { "alpha8.png",      8,  8 },
        { "clear8.png",      8,  8 },
        { "png_interlaced.png", 8, 8 }
    };

    for (size_t i = 0; i < countof(cases); ++i) {
        LoaderCtx* ctx;
        LoaderInfo info;
        if (png_open(cases[i].name, true, NULL, NULL, &ctx, &info) != LOAD_OK) continue;

        expect(info.frames == 1, "%s reports %d frames", cases[i].name, info.frames);

        Image out;
        image_init(&out, test_app());
        FrameInfo fi;

        LoadStatus st = l->first(ctx, &out, true, &fi, NULL, NULL);
        expect(st == LOAD_OK, "the first frame of %s failed: %s", cases[i].name, util_last_error());
        expect(out.w == cases[i].w && out.h == cases[i].h,
               "%s delivers %dx%d pixels", cases[i].name, out.w, out.h);

        /* A still image has nothing after frame 0. */
        st = l->next(ctx, &out, &fi, NULL, NULL);
        expect(st == LOAD_END, "next() on %s returned %d, not LOAD_END",
               cases[i].name, (int)st);

        /* Seeking frame 0 redelivers the same pixels. */
        Image again;
        image_init(&again, test_app());
        expect(l->seek(ctx, 0, &again, &fi, NULL, NULL) == LOAD_OK,
               "seeking frame 0 of %s failed: %s", cases[i].name, util_last_error());
        expect(pixels_equal(&out, &again), "seeking frame 0 of %s changes the pixels",
               cases[i].name);
        expect(l->seek(ctx, 1, &again, &fi, NULL, NULL) == LOAD_ERROR,
               "seeking frame 1 of a still %s is not an error", cases[i].name);

        image_fini(&again);
        image_fini(&out);
        l->close(ctx);
    }
}

/* --------------------------------------- T8.43 an interlaced still decodes */

static void t8_43_an_interlaced_still_is_complete(void)
{
    require_fixture_png_interlaced_png();
    const Loader* l = png_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (png_open("png_interlaced.png", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "the interlaced still failed: %s", util_last_error());

    /* Adam7 rows arrive in pass order 0,4,2,6,1,3,5,7; all seven passes land in
       the same buffer, so the picture is complete. */
    expect_flat(&out, 41, 255, "png_interlaced.png");

    image_fini(&out);
    l->close(ctx);
}

/* --------------------------------------- T8.44 partial frames composite */

static void t8_44_partial_frames_composite(void)
{
    require_fixture_apng_partial_png();
    const Loader* l = png_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (png_open("apng_partial.png", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    /* Frame 1: an 8x8 patch at (4,2) on top of the full frame 0. */
    expect(l->seek(ctx, 1, &out, &fi, NULL, NULL) == LOAD_OK,
           "seeking frame 1 failed: %s", util_last_error());
    expect_color_at(&out, 4, 2, 17, 255, "apng_partial.png frame 1 top-left");
    expect_color_at(&out, 11, 9, 17, 255, "apng_partial.png frame 1 bottom-right");
    expect_color_at(&out, 3, 2, 1, 255, "apng_partial.png left of the patch");
    expect_color_at(&out, 4, 1, 1, 255, "apng_partial.png above the patch");
    expect_color_at(&out, 15, 11, 1, 255, "apng_partial.png far corner");

    /* Frame 2: a 4x4 patch at (10,6); the 8x8 patch is still there. */
    expect(l->seek(ctx, 2, &out, &fi, NULL, NULL) == LOAD_OK,
           "seeking frame 2 failed: %s", util_last_error());
    expect_color_at(&out, 10, 6, 33, 255, "apng_partial.png frame 2");
    expect_color_at(&out, 13, 9, 33, 255, "apng_partial.png frame 2 far corner");
    expect_color_at(&out, 4, 2, 17, 255, "apng_partial.png frame 1's patch survives");
    expect_color_at(&out, 0, 0, 1, 255, "apng_partial.png frame 0 survives");

    /* Walking there in order gives the same canvas. */
    Image walk;
    image_init(&walk, test_app());
    expect(walk_frames(l, ctx, &walk, &fi, 3) == LOAD_END, "walking apng_partial.png did not end");
    expect(pixels_equal(&out, &walk), "walking to frame 2 gives a different canvas than seeking it");

    image_fini(&walk);
    image_fini(&out);
    l->close(ctx);
}

/* ----------------------------------------- T8.45 dispose 1 clears a frame */

static void t8_45_dispose_1_clears_the_frame(void)
{
    require_fixture_apng_dispose1_png();
    const Loader* l = png_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (png_open("apng_dispose1.png", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    /* Frame 1 paints an 8x8 patch at (4,2) and disposes it afterwards. */
    expect(l->seek(ctx, 1, &out, &fi, NULL, NULL) == LOAD_OK,
           "seeking frame 1 failed: %s", util_last_error());
    expect_color_at(&out, 4, 2, 17, 255, "apng_dispose1.png frame 1 inside its patch");
    expect_color_at(&out, 11, 9, 17, 255, "apng_dispose1.png frame 1 at its far corner");

    /* Frame 2 is a 4x4 patch at (10,6); the 8x8 patch is transparent again. */
    expect(l->seek(ctx, 2, &out, &fi, NULL, NULL) == LOAD_OK,
           "seeking frame 2 failed: %s", util_last_error());
    expect_blank_at(&out, 4, 2, "apng_dispose1.png after disposal 1");
    expect_blank_at(&out, 11, 3, "apng_dispose1.png after disposal 1");
    expect_color_at(&out, 10, 6, 33, 255, "apng_dispose1.png frame 2");
    expect_color_at(&out, 0, 0, 1, 255, "apng_dispose1.png untouched canvas");

    image_fini(&out);
    l->close(ctx);
}

/* ----------------------------------------- T8.46 dispose 2 restores canvas */

static void t8_46_dispose_2_restores_the_canvas(void)
{
    require_fixture_apng_dispose2_png();
    const Loader* l = png_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (png_open("apng_dispose2.png", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->seek(ctx, 1, &out, &fi, NULL, NULL) == LOAD_OK,
           "seeking frame 1 failed: %s", util_last_error());
    expect_color_at(&out, 4, 2, 17, 255, "apng_dispose2.png frame 1 inside its patch");
    expect_color_at(&out, 11, 9, 17, 255, "apng_dispose2.png frame 1 at its far corner");
    expect_color_at(&out, 3, 2, 1, 255, "apng_dispose2.png frame 1 outside its patch");

    /* Frame 2 is a 4x4 patch at (0,0); the 8x8 patch frame 1 painted is back. */
    expect(l->seek(ctx, 2, &out, &fi, NULL, NULL) == LOAD_OK,
           "seeking frame 2 failed: %s", util_last_error());
    expect_color_at(&out, 4, 2, 1, 255, "apng_dispose2.png after disposal 2");
    expect_color_at(&out, 11, 9, 1, 255, "apng_dispose2.png after disposal 2");
    expect_color_at(&out, 0, 0, 33, 255, "apng_dispose2.png frame 2");
    expect_color_at(&out, 3, 3, 33, 255, "apng_dispose2.png frame 2 far corner");
    expect_color_at(&out, 4, 4, 1, 255, "apng_dispose2.png outside frame 2");

    image_fini(&out);
    l->close(ctx);
}

/* ------------------------------------------- T8.47 blend "over" composites */

static void t8_47_blend_over_composites_alpha(void)
{
    require_fixture_apng_blend_png();
    const Loader* l = png_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (png_open("apng_blend.png", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->seek(ctx, 1, &out, &fi, NULL, NULL) == LOAD_OK,
           "seeking frame 1 failed: %s", util_last_error());
    expect(image_has_alpha(&out), "a frame blended with alpha 128 reports no alpha");

    /* The 4x4 patch at (2,2) is index 63 with alpha 128 over index 1 at alpha 200. */
    for (int y = 2; y < 6; ++y)
        for (int x = 2; x < 6; ++x)
            expect_composite_at(&out, x, y, 1 /* blend over */, 1, 200, 63, 128,
                                "apng_blend.png blended pixel");

    expect_color_at(&out, 1, 2, 1, 200, "apng_blend.png outside the patch");
    expect_color_at(&out, 2, 1, 1, 200, "apng_blend.png outside the patch");
    expect_color_at(&out, 6, 6, 1, 200, "apng_blend.png beside the patch");

    image_fini(&out);
    l->close(ctx);
}

/* ---------------------------------------- T8.48 blend "source" paints alpha */

static void t8_48_blend_source_paints_transparency(void)
{
    require_fixture_apng_hole_png();
    const Loader* l = png_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (png_open("apng_hole.png", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->seek(ctx, 1, &out, &fi, NULL, NULL) == LOAD_OK,
           "seeking frame 1 failed: %s", util_last_error());
    expect(image_has_alpha(&out), "a frame with a zero alpha reports no alpha");

    /* Blend "source" replaces the canvas: the patch is fully transparent. */
    expect_blank_at(&out, 2, 2, "apng_hole.png inside the alpha-zero patch");
    expect_blank_at(&out, 5, 5, "apng_hole.png inside the alpha-zero patch");
    expect_color_at(&out, 1, 2, 63, 255, "apng_hole.png left of the patch");
    expect_color_at(&out, 2, 1, 63, 255, "apng_hole.png above the patch");

    image_fini(&out);
    l->close(ctx);
}

/* ----------------------------------------- T8.49 interlaced APNG frames */

static void t8_49_interlaced_frames_are_complete(void)
{
    require_fixture_apng_interlaced_png();
    const Loader* l = png_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (png_open("apng_interlaced.png", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    expect(info.frames == 2, "apng_interlaced.png reports %d frames", info.frames);

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    LoadStatus st = l->first(ctx, &out, false, &fi, NULL, NULL);
    expect(st == LOAD_OK, "the interlaced frame 0 failed: %s", util_last_error());
    expect_flat(&out, 1, 255, "apng_interlaced.png frame 0");

    st = l->next(ctx, &out, &fi, NULL, NULL);
    expect(st == LOAD_OK, "the interlaced frame 1 failed: %s", util_last_error());
    expect_flat(&out, 17, 255, "apng_interlaced.png frame 1");

    image_fini(&out);
    l->close(ctx);
}

/* ------------------------------------------ T8.50 a hidden first frame */

static void t8_50_a_hidden_first_frame_is_not_delivered(void)
{
    require_fixture_apng_hidden_png();
    const Loader* l = png_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (png_open("apng_hidden.png", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    /* acTL counts the hidden background frame; only the two painted ones are
        delivered. */
    expect(info.frames == 2, "apng_hidden.png reports %d frames", info.frames);

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    LoadStatus st = l->first(ctx, &out, false, &fi, NULL, NULL);
    expect(st == LOAD_OK, "the frame after the background failed: %s", util_last_error());
    expect(fi.index == 0 && fi.delay_ms == 200, "frame 0 has index %d and a %d ms delay",
           fi.index, fi.delay_ms);
    expect_flat(&out, 17, 255, "apng_hidden.png frame 0");

    st = l->next(ctx, &out, &fi, NULL, NULL);
    expect(st == LOAD_OK, "the second frame failed: %s", util_last_error());
    expect(fi.index == 1 && fi.delay_ms == 100, "frame 1 has index %d and a %d ms delay",
           fi.index, fi.delay_ms);
    expect_color_at(&out, 2, 2, 41, 255, "apng_hidden.png frame 1 inside the block");
    expect_color_at(&out, 1, 1, 17, 255, "apng_hidden.png frame 1 outside the block");

    expect(l->next(ctx, &out, &fi, NULL, NULL) == LOAD_END, "apng_hidden.png has more frames");

    /* Seek uses the delivered indices. */
    st = l->seek(ctx, 0, &out, &fi, NULL, NULL);
    expect(st == LOAD_OK, "seeking to frame 0 failed: %s", util_last_error());
    expect(fi.index == 0, "seek to frame 0 reported index %d", fi.index);
    expect_flat(&out, 17, 255, "apng_hidden.png frame 0 after a seek");

    st = l->seek(ctx, 1, &out, &fi, NULL, NULL);
    expect(st == LOAD_OK, "seeking to frame 1 failed: %s", util_last_error());
    expect_color_at(&out, 5, 5, 41, 255, "apng_hidden.png frame 1 after a seek");

    image_fini(&out);
    l->close(ctx);
}

/* ------------------------------------------- T8.51 first() rewinds the run */

static void t8_51_first_rewinds_the_animation(void)
{
    require_fixture_apng_partial_png();
    const Loader* l = png_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (png_open("apng_partial.png", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    static const int want_color[3] = { 1, 17, 33 };

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    /* Run to the end. */
    walk_frames(l, ctx, &out, &fi, 3);

    /* Then start again: the replay is identical, frame by frame. */
    for (int pass = 0; pass < 2; ++pass) {
        Image step;
        image_init(&step, test_app());

        LoadStatus st = l->first(ctx, &step, false, &fi, NULL, NULL);
        for (int i = 0; i < 3 && st == LOAD_OK; ++i) {
            expect(fi.index == i, "pass %d frame %d is reported as index %d", pass, i, fi.index);
            expect_color_at(&step, i == 2 ? 10 : (i == 1 ? 4 : 0),
                            i == 2 ? 6 : (i == 1 ? 2 : 0), want_color[i], 255,
                            "apng_partial.png replay");
            st = l->next(ctx, &step, &fi, NULL, NULL);
        }
        expect(st == LOAD_END, "pass %d did not end with LOAD_END", pass);
        if (pass == 1) expect(pixels_equal(&out, &step), "the replay differs from the first run");
        image_fini(&step);
    }

    image_fini(&out);
    l->close(ctx);
}

/* -------------------------------------------- T8.52 seek out of range */

static void t8_52_seek_out_of_range(void)
{
    require_fixture_apng4_png();
    const Loader* l = png_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (png_open("apng4.png", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->seek(ctx, -1, &out, &fi, NULL, NULL) == LOAD_ERROR, "seeking frame -1 is not an error");
    expect(util_last_error() && strstr(util_last_error(), "outside") != NULL,
           "seeking frame -1 reports \"%s\"", util_last_error());

    expect(l->seek(ctx, 4, &out, &fi, NULL, NULL) == LOAD_ERROR, "seeking frame 4 is not an error");
    expect(util_last_error() && strstr(util_last_error(), "4") != NULL,
           "seeking frame 4 reports \"%s\"", util_last_error());

    /* The context still works. */
    expect(l->seek(ctx, 3, &out, &fi, NULL, NULL) == LOAD_OK,
           "seeking the last frame failed: %s", util_last_error());
    expect_flat(&out, 51, 255, "apng4.png frame 3 after the failed seeks");

    image_fini(&out);
    l->close(ctx);
}

/* ------------------------------------------- T8.53 a broken fcTL fails */

static void t8_53_a_broken_fctl_is_an_error(void)
{
    require_fixture_apng_bad_dispose_png();
    require_fixture_apng_bad_offset_png();
    require_fixture_apng_bad_size_png();
    static const struct { const char* name; const char* reason; } cases[] = {
        { "apng_bad_size.png",    "Invalid frame width"  },
        { "apng_bad_offset.png",  "Oversized frame"      },
        { "apng_bad_dispose.png", "Invalid dispose_op"   }
    };

    const Loader* l = png_handler();
    for (size_t i = 0; i < countof(cases); ++i) {
        LoaderCtx* ctx;
        LoaderInfo info;
        LoadStatus st = png_open(cases[i].name, true, NULL, NULL, &ctx, &info);

        expect(st == LOAD_OK, "opening %s returned %d; the header is intact", cases[i].name, (int)st);
        if (st != LOAD_OK) continue;

        Image out;
        image_init(&out, test_app());
        FrameInfo fi;

        expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
               "%s frame 0 failed: %s", cases[i].name, util_last_error());

        st = l->next(ctx, &out, &fi, NULL, NULL);
        expect(st == LOAD_ERROR, "%s frame 1 returned %d, not LOAD_ERROR", cases[i].name, (int)st);
        expect(util_last_error() && strstr(util_last_error(), cases[i].reason) != NULL,
               "%s frame 1 reports \"%s\"", cases[i].name, util_last_error());

        image_fini(&out);
        l->close(ctx);
    }
}

/* ----------------------------------------- T8.54 truncated frame data fails */

static void t8_54_truncated_frame_data_is_an_error(void)
{
    require_fixture_apng_cut_png();
    const Loader* l = png_handler();
    LoaderCtx* ctx;
    LoaderInfo info;

    /* The header is whole; the last frame's fdAT is cut off. */
    if (png_open("apng_cut.png", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;
    expect(info.frames == 4, "apng_cut.png reports %d frames", info.frames);

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    LoadStatus st = l->first(ctx, &out, false, &fi, NULL, NULL);
    expect(st == LOAD_OK, "the first frame of apng_cut.png failed: %s", util_last_error());

    for (int i = 1; i < 3; ++i) {
        st = l->next(ctx, &out, &fi, NULL, NULL);
        expect(st == LOAD_OK, "frame %d of apng_cut.png failed: %s", i, util_last_error());
    }

    st = l->next(ctx, &out, &fi, NULL, NULL);
    expect(st == LOAD_ERROR, "the truncated frame returned %d, not LOAD_ERROR", (int)st);
    expect(util_last_error() && util_last_error()[0] != 0,
           "the truncated frame reports no error text");

    image_fini(&out);
    l->close(ctx);
}

/* -------------------------------------------- T8.55 cancellation */

static void t8_55_cancellation_stops_the_decode(void)
{
    require_fixture_apng_big_png();
    const Loader* l = png_handler();

    /* Cancelling before the header is read: open reports it as cancelled. */
    {
        CancelProbe probe;
        probe.calls = 0;
        probe.stop_after = 1;

        LoaderCtx* ctx;
        LoaderInfo info;
        LoadStatus st = png_open("apng_big.png", true, cancel_after, &probe, &ctx, &info);
        expect(st == LOAD_CANCELLED, "open of apng_big.png returned %d, not LOAD_CANCELLED", (int)st);
        expect(ctx == NULL, "a cancelled open left a context behind");
    }

    /* Cancelling in the middle of a frame. */
    {
        LoaderCtx* ctx;
        LoaderInfo info;
        if (png_open("apng_big.png", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

        CancelProbe probe;
        probe.calls = 0;
        probe.stop_after = 4;

        Image out;
        image_init(&out, test_app());
        FrameInfo fi;

        LoadStatus st = l->first(ctx, &out, false, &fi, cancel_after, &probe);
        expect(st == LOAD_CANCELLED, "first() of apng_big.png returned %d, not LOAD_CANCELLED", (int)st);

        /* The context recovers: the stream restarts from the beginning. */
        st = l->first(ctx, &out, false, &fi, NULL, NULL);
        expect(st == LOAD_OK, "the context did not recover from cancellation: %s", util_last_error());
        expect_flat(&out, 1, 255, "apng_big.png frame 0 after the cancelled attempt");

        probe.calls = 0;
        probe.stop_after = 4;
        st = l->next(ctx, &out, &fi, cancel_after, &probe);
        expect(st == LOAD_CANCELLED, "next() of apng_big.png returned %d, not LOAD_CANCELLED", (int)st);

        probe.calls = 0;
        probe.stop_after = 4;
        st = l->seek(ctx, 1, &out, &fi, cancel_after, &probe);
        expect(st == LOAD_CANCELLED, "seek() of apng_big.png returned %d, not LOAD_CANCELLED", (int)st);

        st = l->seek(ctx, 1, &out, &fi, NULL, NULL);
        expect(st == LOAD_OK, "seek() after a cancelled attempt failed: %s", util_last_error());
        expect_flat(&out, 17, 255, "apng_big.png frame 1 after the cancelled seek");

        image_fini(&out);
        l->close(ctx);
    }
}

/* -------------------------------------------- T8.56 streaming buffers */

static void t8_56_streaming_reuses_one_buffer(void)
{
    require_fixture_apng_partial_png();
    const Loader* l = png_handler();
    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx;
    LoaderInfo info;
    if (png_open("apng_partial.png", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    /* frame 0 is kept by the context for the loop; the caller's buffer is
       refilled in place for every following frame. */
    LoadStatus st = l->first(ctx, &out, false, &fi, NULL, NULL);
    expect(st == LOAD_OK, "first() failed: %s", util_last_error());
    unsigned char* buffer = out.bgra;

    /* canvas + the retained frame 0 + the caller's buffer; a partial frame
       needs a scratch buffer of its own once it is painted. */
    expect(test_image_live_buffers() == baseline + 3,
           "a streaming APNG holds %d pixel buffers after the first frame",
           (int)(test_image_live_buffers() - baseline));

    for (int i = 1; i < info.frames; ++i) {
        st = l->next(ctx, &out, &fi, NULL, NULL);
        expect(st == LOAD_OK, "frame %d failed: %s", i, util_last_error());
        expect(out.bgra == buffer, "frame %d allocated a new buffer instead of reusing it", i);
    }
    expect(test_image_live_buffers() == baseline + 4,
           "a partial APNG frame keeps a scratch buffer (%d held)",
           (int)(test_image_live_buffers() - baseline));

    l->close(ctx);
    expect(test_image_live_buffers() == baseline + 1,
           "close() left %d pixel buffers alive; only the caller's remains",
           (int)(test_image_live_buffers() - baseline));
    expect(test_image_live_bytes() >= (size_t)info.width * (size_t)info.height * 4,
           "the caller's frame is not held");

    image_fini(&out);
    expect(test_image_live_buffers() == baseline, "the test leaked a pixel buffer");
}

static void t8_57_non_streaming_hands_over_frame_zero(void)
{
    require_fixture_apng4_png();
    const Loader* l = png_handler();
    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx;
    LoaderInfo info;
    if (png_open("apng4.png", false, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    LoadStatus st = l->first(ctx, &out, false, &fi, NULL, NULL);
    expect(st == LOAD_OK, "first() failed: %s", util_last_error());
    expect(test_image_live_buffers() == baseline + 2,
           "a non-streaming APNG holds %d pixel buffers after the first frame",
           (int)(test_image_live_buffers() - baseline));

    unsigned char* buffer = out.bgra;
    for (int i = 1; i < info.frames; ++i) {
        st = l->next(ctx, &out, &fi, NULL, NULL);
        expect(st == LOAD_OK, "frame %d failed: %s", i, util_last_error());
        expect(out.bgra == buffer, "frame %d allocated a new buffer instead of reusing it", i);
    }

    l->close(ctx);
    expect(test_image_live_buffers() == baseline + 1, "close() left %d extra buffers",
           (int)(test_image_live_buffers() - baseline));
    image_fini(&out);
    expect(test_image_live_buffers() == baseline, "the test leaked a pixel buffer");
}

/* ------------------------- T8.58 a single-frame APNG has no canvas */

static void t8_58_a_single_frame_apng_needs_no_canvas(void)
{
    require_fixture_apng_still_dispose_png();
    const Loader* l = png_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (png_open("apng_still_dispose.png", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    expect(info.frames == 1, "apng_still_dispose.png reports %d frames", info.frames);

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    /* The frame carries an fcTL with dispose "previous", which needs a
       snapshot of a picture that has no canvas of its own. */
    LoadStatus st = l->first(ctx, &out, false, &fi, NULL, NULL);
    expect(st == LOAD_OK, "the dispose-2 single frame failed: %s", util_last_error());
    expect(fi.index == 0 && fi.delay_ms == 0, "frame 0 has index %d and a %d ms delay",
           fi.index, fi.delay_ms);
    expect_flat(&out, 41, 255, "apng_still_dispose.png frame 0");

    st = l->next(ctx, &out, &fi, NULL, NULL);
    expect(st == LOAD_END, "a one-frame acTL reported status %d", (int)st);

    st = l->seek(ctx, 0, &out, &fi, NULL, NULL);
    expect(st == LOAD_OK, "seeking to the only frame failed: %s", util_last_error());
    expect_flat(&out, 41, 255, "apng_still_dispose.png frame 0 after a seek");

    image_fini(&out);
    l->close(ctx);
}

const Test phase8_apng_tests[] = {
    UNIT_TEST("T8.40", "the header gives geometry, frames and plays",    t8_40_geometry_frames_and_plays),
    UNIT_TEST("T8.41", "frames come in file order with their delays",    t8_41_frame_order_and_delays),
    UNIT_TEST("T8.42", "a still PNG is one frame",                       t8_42_still_pngs_stay_single_frame),
    UNIT_TEST("T8.43", "an interlaced still PNG is complete",            t8_43_an_interlaced_still_is_complete),
    UNIT_TEST("T8.44", "partial frames composite onto the canvas",       t8_44_partial_frames_composite),
    UNIT_TEST("T8.45", "dispose 1 clears the frame's region",            t8_45_dispose_1_clears_the_frame),
    UNIT_TEST("T8.46", "dispose 2 restores the canvas",                  t8_46_dispose_2_restores_the_canvas),
    UNIT_TEST("T8.47", "blend over composites the frame's alpha",        t8_47_blend_over_composites_alpha),
    UNIT_TEST("T8.48", "blend source paints transparency through",       t8_48_blend_source_paints_transparency),
    UNIT_TEST("T8.49", "interlaced frames are painted pass by pass",     t8_49_interlaced_frames_are_complete),
    UNIT_TEST("T8.50", "a hidden first frame is painted, not delivered", t8_50_a_hidden_first_frame_is_not_delivered),
    UNIT_TEST("T8.51", "first() rewinds and replays identically",        t8_51_first_rewinds_the_animation),
    UNIT_TEST("T8.52", "seeking out of range is an error",               t8_52_seek_out_of_range),
    UNIT_TEST("T8.53", "a malformed fcTL fails the frame",               t8_53_a_broken_fctl_is_an_error),
    UNIT_TEST("T8.54", "frame data short of its pixels is an error",     t8_54_truncated_frame_data_is_an_error),
    UNIT_TEST("T8.55", "cancellation stops open, first, next and seek",  t8_55_cancellation_stops_the_decode),
    UNIT_TEST("T8.56", "streaming reuses one pixel buffer",              t8_56_streaming_reuses_one_buffer),
    UNIT_TEST("T8.57", "non-streaming hands frame 0 to the caller",      t8_57_non_streaming_hands_over_frame_zero),
    UNIT_TEST("T8.58", "a single-frame acTL has no canvas",              t8_58_a_single_frame_apng_needs_no_canvas),
    TEST_TABLE_END
};
