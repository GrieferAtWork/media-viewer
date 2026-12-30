#include "../definc.h"
//

#include "test_phase8_anim.h"
#include "test_core.h"
#include "fixtures.h"
#include "fixtures_gif.h"

#include <stdio.h>
#include <string.h>

#include "../loader.h"
#include "../mediatype.h"
#include "../image.h"
#include "../util.h"

/* Phase 8 (gif): what the decoder learns from the header, how frames composite
 * onto the canvas, and how the loader interface's statuses, seeking and
 * cancellation behave for a gif. */

/* ---------------------------------------------------------------- helpers */

static const Loader* gif_handler(void)
{
    const Loader* l = loader_find_format(FMT_GIF);
    expect(l && loader_decoder_ready(l), "the gif handler is not wired up");
    return l;
}

/* Open a fixture through the gif handler. */
static LoadStatus gif_open(const char* fixture, bool streaming,
                           CancelCheckFn cancel, void* cookie,
                           LoaderCtx** ctx, LoaderInfo* info)
{
    char* path = fixture_path(fixture);
    MediaProbe probe;
    const Loader* l = gif_handler();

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
    source_close(&src);   /* adopted by the context, or left here */

    mediatype_probe_fini(&probe);
    free(path);
    return st;
}

/* Every pixel of `im` is the fixture colour of palette index `index`. */
static void expect_flat(const Image* im, int index, const char* what)
{
    if (!image_is_valid(im)) { expect(false, "%s carries no pixels", what); return; }

    int er, eg, eb;
    fixture_gif_color(index, &er, &eg, &eb);
    expect_image_is(im, 0, 0, im->w - 1, im->h - 1, pixel_bgra_of(eb, eg, er, 255), "%s", what);
}

static void expect_color_at(const Image* im, int x, int y, int index, const char* what)
{
    int er, eg, eb;
    fixture_gif_color(index, &er, &eg, &eb);
    expect_image_is(im, x, y, x, y, pixel_bgra_of(eb, eg, er, 255), "%s", what);
}

static void expect_blank_at(const Image* im, int x, int y, const char* what)
{
    expect_image_transparent(im, x, y, x, y, "%s", what);
}

static void expect_the_same_pixels(const Image* a, const Image* b, const char* what)
{
    if (!image_is_valid(a) || !image_is_valid(b) || a->w != b->w || a->h != b->h) {
        expect(false, "%s: %dx%d and %dx%d pictures cannot be compared",
               what, a ? a->w : 0, a ? a->h : 0, b ? b->w : 0, b ? b->h : 0);
        return;
    }
    expect_image_like(a, b->bgra, 0, "%s", what);
}

typedef struct CancelProbe { int calls; int stop_after; } CancelProbe;

static bool cancel_after(void* cookie)
{
    CancelProbe* p = (CancelProbe*)cookie;
    return p && ++p->calls >= p->stop_after;
}

/* ------------------------------------------------ T8.20 header-only geometry */

static void t8_20_geometry_frames_and_loops(void)
{
    require_fixture_anim4_gif();
    require_fixture_anim_loop3_gif();
    require_fixture_anim_once_gif();
    require_fixture_delta_gif();
    require_fixture_gif87a_gif();
    require_fixture_interlaced_gif();
    static const struct { const char* name; int w, h, frames, loops; } cases[] = {
        { "anim4.gif",       8,  8, 4, 0 },   /* Netscape extension: loop forever */
        { "anim_once.gif",   8,  8, 2, 1 },   /* no extension at all */
        { "anim_loop3.gif",  6,  6, 3, 3 },
        { "interlaced.gif",  8,  8, 1, 1 },
        { "delta.gif",      16, 16, 2, 0 },
        { "gif87a.gif",      8,  8, 1, 1 }
    };

    const Loader* l = gif_handler();
    for (size_t i = 0; i < countof(cases); ++i) {
        LoaderCtx* ctx;
        LoaderInfo info;
        LoadStatus st = gif_open(cases[i].name, true, NULL, NULL, &ctx, &info);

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

/* ----------------------------------------- T8.21 frame order, delays, end */

static void t8_21_frame_order_and_delays(void)
{
    require_fixture_anim4_gif();
    const Loader* l = gif_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (gif_open("anim4.gif", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    static const int want_index[4] = { 0, 1, 2, 3 };
    static const int want_delay[4] = { 100, 200, 300, 400 };
    static const int want_color[4] = { 17, 33, 51, 67 };

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;
    memset(&fi, 0, sizeof(fi));

    LoadStatus st = l->first(ctx, &out, true, &fi, NULL, NULL);
    expect(st == LOAD_OK, "the first frame of anim4.gif failed: %s", util_last_error());

    for (int i = 0; i < 4 && st == LOAD_OK; ++i) {
        expect(fi.index == want_index[i], "frame %d is reported as index %d", i, fi.index);
        expect(fi.delay_ms == want_delay[i], "frame %d has a %d ms delay; the fixture has %d",
               i, fi.delay_ms, want_delay[i]);
        expect_color_at(&out, 0, 0, want_color[i], "anim4.gif frame");

        st = l->next(ctx, &out, &fi, NULL, NULL);
    }

    expect(st == LOAD_END, "after the last frame next() returned %d, not LOAD_END", (int)st);

    /* LOAD_END changes nothing: neither the pixels nor the frame info. */
    int before_index = fi.index, before_delay = fi.delay_ms;
    st = l->next(ctx, &out, &fi, NULL, NULL);
    expect(st == LOAD_END, "next() past the end returned %d", (int)st);
    expect(fi.index == before_index && fi.delay_ms == before_delay,
           "LOAD_END rewrote the frame info to index %d, %d ms", fi.index, fi.delay_ms);
    expect_color_at(&out, 0, 0, want_color[3], "anim4.gif after LOAD_END");

    image_fini(&out);
    l->close(ctx);
}

/* ------------------------------------------------ T8.22 first rewinds */

static void t8_22_first_rewinds_the_animation(void)
{
    require_fixture_anim4_gif();
    const Loader* l = gif_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (gif_open("anim4.gif", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    static const int want_color[4] = { 17, 33, 51, 67 };

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    /* Run to the end. */
    l->first(ctx, &out, false, &fi, NULL, NULL);
    for (int i = 1; i < 4; ++i) l->next(ctx, &out, &fi, NULL, NULL);

    /* Then start again: the replay is identical. */
    for (int pass = 0; pass < 2; ++pass) {
        LoadStatus st = l->first(ctx, &out, false, &fi, NULL, NULL);
        expect(st == LOAD_OK, "the second run of the first frame failed: %s", util_last_error());
        if (st != LOAD_OK) break;
        expect(fi.index == 0, "first() after the end reports index %d", fi.index);
        expect_color_at(&out, 0, 0, want_color[0], "anim4.gif replayed frame 0");

        for (int i = 1; i < 4; ++i) {
            st = l->next(ctx, &out, &fi, NULL, NULL);
            expect(st == LOAD_OK, "replay frame %d failed: %s", i, util_last_error());
            expect(fi.index == i, "the replay of frame %d reports index %d", i, fi.index);
            expect_color_at(&out, 0, 0, want_color[i], "anim4.gif replay");
        }
        expect(l->next(ctx, &out, &fi, NULL, NULL) == LOAD_END, "the replay does not end");
    }

    image_fini(&out);
    l->close(ctx);
}

/* ------------------------------------------------ T8.23 seeking by index */

static void t8_23_seek_lands_on_any_frame(void)
{
    require_fixture_anim4_gif();
    const Loader* l = gif_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (gif_open("anim4.gif", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    static const int want_color[4] = { 17, 33, 51, 67 };
    static const int order[4]      = { 3, 0, 2, 1 };   /* any order, not just forward */

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    for (int i = 0; i < 4; ++i) {
        int want = order[i];
        LoadStatus st = l->seek(ctx, want, &out, &fi, NULL, NULL);
        expect(st == LOAD_OK, "seeking frame %d failed: %s", want, util_last_error());
        if (st == LOAD_OK) {
            expect(fi.index == want, "seek(%d) reports index %d", want, fi.index);
            expect_color_at(&out, 0, 0, want_color[want], "anim4.gif after seek");
        }
    }

    /* Seeking continues from wherever it landed. */
    LoadStatus st = l->seek(ctx, 1, &out, &fi, NULL, NULL);
    expect(st == LOAD_OK, "seek(1) failed: %s", util_last_error());
    st = l->next(ctx, &out, &fi, NULL, NULL);
    expect(st == LOAD_OK && fi.index == 2, "next() after seek(1) gave index %d", fi.index);
    expect_color_at(&out, 0, 0, want_color[2], "anim4.gif after seek(1) + next");

    image_fini(&out);
    l->close(ctx);
}

static void t8_24_seek_out_of_range(void)
{
    require_fixture_anim4_gif();
    const Loader* l = gif_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (gif_open("anim4.gif", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    int bad[3] = { 4, -1, 100 };
    for (int i = 0; i < 3; ++i) {
        LoadStatus st = l->seek(ctx, bad[i], &out, &fi, NULL, NULL);
        expect(st == LOAD_ERROR, "seek(%d) returned %d instead of LOAD_ERROR", bad[i], (int)st);
        expect(util_last_error() && strstr(util_last_error(), "4 frames") != NULL,
               "seek(%d) does not say how many frames the file has: \"%s\"",
               bad[i], util_last_error());
    }

    /* A valid index still works after the failed ones. */
    expect(l->seek(ctx, 3, &out, &fi, NULL, NULL) == LOAD_OK,
           "the rejected seeks broke the context: %s", util_last_error());

    image_fini(&out);
    l->close(ctx);
}

/* -------------------------------------- T8.25 frames composite onto each other */

static void t8_25_partial_frames_composite(void)
{
    require_fixture_delta_gif();
    const Loader* l = gif_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (gif_open("delta.gif", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    expect(info.frames == 2, "delta.gif reports %d frames", info.frames);

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    LoadStatus st = l->first(ctx, &out, true, &fi, NULL, NULL);
    expect(st == LOAD_OK, "the first frame of delta.gif failed: %s", util_last_error());
    expect_flat(&out, 17, "delta.gif frame 0");

    st = l->next(ctx, &out, &fi, NULL, NULL);
    expect(st == LOAD_OK, "the second frame of delta.gif failed: %s", util_last_error());
    expect_color_at(&out, 0,  0, 33, "delta.gif frame 1, left edge");
    expect_color_at(&out, 7,  8, 33, "delta.gif frame 1, left half");
    expect_color_at(&out, 8,  8, 17, "delta.gif frame 1, right half");
    expect_color_at(&out, 15, 15, 17, "delta.gif frame 1, right edge");

    image_fini(&out);
    l->close(ctx);
}

/* ---------------------------------------------- T8.26 disposal 2 clears */

static void t8_26_dispose_2_clears_the_frame(void)
{
    require_fixture_dispose2_gif();
    const Loader* l = gif_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (gif_open("dispose2.gif", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    /* Frame 1 paints a 5x7 patch at (3,4). */
    expect(l->seek(ctx, 1, &out, &fi, NULL, NULL) == LOAD_OK,
           "seeking frame 1 failed: %s", util_last_error());
    expect_color_at(&out, 3, 4, 33, "dispose2.gif frame 1 inside its patch");
    expect_color_at(&out, 7, 10, 33, "dispose2.gif frame 1 at its far corner");
    expect_color_at(&out, 2, 4, 17, "dispose2.gif frame 1 outside its patch");

    /* Frame 2 is one pixel; the patch is gone. */
    expect(l->seek(ctx, 2, &out, &fi, NULL, NULL) == LOAD_OK,
           "seeking frame 2 failed: %s", util_last_error());
    expect_blank_at(&out, 3, 4, "dispose2.gif after disposal 2");
    expect_blank_at(&out, 7, 10, "dispose2.gif after disposal 2");
    expect_color_at(&out, 0, 0, 51, "dispose2.gif frame 2");
    expect_color_at(&out, 10, 10, 17, "dispose2.gif untouched canvas");

    /* Walking there in order gives the same canvas. */
    Image walk;
    image_init(&walk, test_app());
    l->first(ctx, &walk, true, &fi, NULL, NULL);
    l->next(ctx, &walk, &fi, NULL, NULL);
    l->next(ctx, &walk, &fi, NULL, NULL);
    expect_the_same_pixels(&out, &walk, "walking to frame 2 gives the same canvas as seeking it");

    image_fini(&walk);
    image_fini(&out);
    l->close(ctx);
}

/* --------------------------------------------- T8.27 disposal 3 restores */

static void t8_27_dispose_3_restores_the_canvas(void)
{
    require_fixture_dispose3_gif();
    const Loader* l = gif_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (gif_open("dispose3.gif", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->seek(ctx, 1, &out, &fi, NULL, NULL) == LOAD_OK,
           "seeking frame 1 failed: %s", util_last_error());
    expect_color_at(&out, 2, 2, 33, "dispose3.gif frame 1 inside its patch");
    expect_color_at(&out, 5, 5, 33, "dispose3.gif frame 1 at its far corner");
    expect_color_at(&out, 1, 1, 17, "dispose3.gif frame 1 outside its patch");

    /* Frame 2 is one pixel; the 4x4 patch frame 1 painted is back. */
    expect(l->seek(ctx, 2, &out, &fi, NULL, NULL) == LOAD_OK,
           "seeking frame 2 failed: %s", util_last_error());
    expect_color_at(&out, 2, 2, 17, "dispose3.gif after disposal 3");
    expect_color_at(&out, 5, 5, 17, "dispose3.gif after disposal 3");
    expect_color_at(&out, 0, 0, 51, "dispose3.gif frame 2");

    image_fini(&out);
    l->close(ctx);
}

/* ----------------------------------------------- T8.28 a transparent index */

static void t8_28_transparency_leaves_the_canvas(void)
{
    require_fixture_transparent_gif();
    const Loader* l = gif_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (gif_open("transparent.gif", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    LoadStatus st = l->first(ctx, &out, true, &fi, NULL, NULL);
    expect(st == LOAD_OK, "the first frame of transparent.gif failed: %s", util_last_error());
    expect(image_has_alpha(&out), "a frame with a transparent index reports no alpha");

    /* Rows cycle through palette indices 0,1,2,3; index 0 is transparent. */
    for (int y = 0; y < out.h; ++y) {
        if (y % 4 == 0) expect_blank_at(&out, 2, y, "transparent.gif transparent row");
        else            expect_color_at(&out, 2, y, y % 4, "transparent.gif painted row");
    }

    image_fini(&out);
    l->close(ctx);
}

/* ------------------------------------------------ T8.29 interlaced frames */

static void t8_29_interlaced_pass_order(void)
{
    require_fixture_interlaced_gif();
    const Loader* l = gif_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (gif_open("interlaced.gif", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    LoadStatus st = l->first(ctx, &out, true, &fi, NULL, NULL);
    expect(st == LOAD_OK, "the interlaced frame failed: %s", util_last_error());

    /* The stream carries rows 0,4,2,6,1,3,5,7 with colours 41,42,43,44 by row. */
    for (int y = 0; y < out.h; ++y)
        expect_color_at(&out, 3, y, 41 + (y % 4), "interlaced.gif row");

    image_fini(&out);
    l->close(ctx);
}

/* ------------------------------------------------- T8.30 local palettes */

static void t8_30_a_frame_palette_overrides_the_global_one(void)
{
    require_fixture_local_palette_gif();
    const Loader* l = gif_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (gif_open("local_palette.gif", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    LoadStatus st = l->first(ctx, &out, true, &fi, NULL, NULL);
    expect(st == LOAD_OK, "the first frame failed: %s", util_last_error());
    expect_flat(&out, 17, "local_palette.gif frame 0 (global palette)");

    st = l->next(ctx, &out, &fi, NULL, NULL);
    expect(st == LOAD_OK, "the second frame failed: %s", util_last_error());
    /* Its pixels are index 1, which in the frame's own four-entry table is
     * the colour of global index 101. */
    expect_flat(&out, 101, "local_palette.gif frame 1 (local palette)");

    image_fini(&out);
    l->close(ctx);
}

/* ------------------------------------------------------ T8.31 GIF87a files */

static void t8_31_gif87a_has_no_delays(void)
{
    require_fixture_gif87a_gif();
    const Loader* l = gif_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (gif_open("gif87a.gif", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    expect(info.frames == 1, "gif87a.gif reports %d frames", info.frames);
    expect(info.loops == 1, "gif87a.gif reports %d loops", info.loops);

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    LoadStatus st = l->first(ctx, &out, true, &fi, NULL, NULL);
    expect(st == LOAD_OK, "gif87a.gif's frame failed: %s", util_last_error());
    expect(fi.delay_ms == 100,
           "a GIF87a frame without a graphic control extension is held %d ms", fi.delay_ms);
    expect_flat(&out, 17, "gif87a.gif frame 0");
    expect(l->next(ctx, &out, &fi, NULL, NULL) == LOAD_END, "gif87a.gif has more frames than the file holds");

    image_fini(&out);
    l->close(ctx);
}

/* ------------------------------------------------ T8.32 malformed files */

static void t8_32_truncated_files_fail_to_open(void)
{
    require_fixture_cut_frame_gif();
    require_fixture_truncated_gif_gif();
    LoaderCtx* ctx;
    LoaderInfo info;

    /* Header only: six magic bytes, no screen descriptor. */
    LoadStatus st = gif_open("truncated_gif.gif", true, NULL, NULL, &ctx, &info);
    expect(st == LOAD_ERROR, "a 6-byte gif opened with status %d", (int)st);
    expect(util_last_error() && strstr(util_last_error(), "screen descriptor") != NULL,
           "the short gif reports \"%s\"", util_last_error());
    expect(ctx == NULL, "a failed open left a context behind");

    /* The frame data runs off the end of the file. */
    st = gif_open("cut_frame.gif", true, NULL, NULL, &ctx, &info);
    expect(st == LOAD_ERROR, "a gif whose frame data is cut off opened with status %d", (int)st);
    expect(util_last_error() && strstr(util_last_error(), "truncated") != NULL,
           "the cut gif reports \"%s\"", util_last_error());
    expect(ctx == NULL, "a failed open left a context behind");
}

static void t8_33_frame_data_short_of_its_pixels(void)
{
    require_fixture_short_frame_gif();
    const Loader* l = gif_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (gif_open("short_frame.gif", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    /* The block stream is complete: the index knows one 8x8 frame. Its stream
     * holds only 16 pixels, so decoding is where the file gives up. */
    expect(info.frames == 1, "short_frame.gif reports %d frames", info.frames);

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    LoadStatus st = l->first(ctx, &out, true, &fi, NULL, NULL);
    expect(st == LOAD_ERROR, "a frame with too few pixels decoded with status %d", (int)st);
    expect(util_last_error() && strstr(util_last_error(), "16 of 64") != NULL,
           "the short frame reports \"%s\"", util_last_error());

    image_fini(&out);
    l->close(ctx);
}

static void t8_34_a_zero_sized_frame_is_an_error(void)
{
    require_fixture_zero_frame_gif();
    LoaderCtx* ctx;
    LoaderInfo info;

    LoadStatus st = gif_open("zero_frame.gif", true, NULL, NULL, &ctx, &info);
    expect(st == LOAD_ERROR, "a 0x5 frame opened with status %d", (int)st);
    expect(util_last_error() && strstr(util_last_error(), "0x5 frame") != NULL,
           "the 0x5 frame reports \"%s\"", util_last_error());
    expect(ctx == NULL, "a failed open left a context behind");
}

static void t8_38_a_frame_without_a_color_table_is_an_error(void)
{
    require_fixture_no_palette_gif();
    LoaderCtx* ctx;
    LoaderInfo info;

    LoadStatus st = gif_open("no_palette.gif", true, NULL, NULL, &ctx, &info);
    expect(st == LOAD_ERROR, "a gif with no color table opened with status %d", (int)st);
    expect(util_last_error() && strstr(util_last_error(), "no color table") != NULL,
           "the palette-less gif reports \"%s\"", util_last_error());
    expect(ctx == NULL, "a failed open left a context behind");
}

/* --------------------------------------------------- T8.35 cancellation */

static void t8_35_cancellation_stops_the_decode(void)
{
    require_fixture_noisy_gif();
    const Loader* l = gif_handler();

    /* Cancelling before the header is walked: open reports it as cancelled. */
    {
        CancelProbe probe;
        probe.calls = 0;
        probe.stop_after = 1;

        LoaderCtx* ctx;
        LoaderInfo info;
        LoadStatus st = gif_open("noisy.gif", true, cancel_after, &probe, &ctx, &info);
        expect(st == LOAD_CANCELLED, "open of noisy.gif returned %d, not LOAD_CANCELLED", (int)st);
        expect(ctx == NULL, "a cancelled open left a context behind");
    }

    /* Cancelling in the middle of a frame. */
    {
        LoaderCtx* ctx;
        LoaderInfo info;
        if (gif_open("noisy.gif", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

        CancelProbe probe;
        probe.calls = 0;
        probe.stop_after = 5;

        Image out;
        image_init(&out, test_app());
        FrameInfo fi;

        LoadStatus st = l->first(ctx, &out, false, &fi, cancel_after, &probe);
        expect(st == LOAD_CANCELLED, "first() of noisy.gif returned %d, not LOAD_CANCELLED", (int)st);

        /* The context is usable again: the same frame decodes without cancelling. */
        st = l->first(ctx, &out, false, &fi, NULL, NULL);
        expect(st == LOAD_OK, "the context did not recover from cancellation: %s", util_last_error());

        probe.calls = 0;
        probe.stop_after = 5;
        st = l->next(ctx, &out, &fi, cancel_after, &probe);
        expect(st == LOAD_CANCELLED, "next() of noisy.gif returned %d, not LOAD_CANCELLED", (int)st);

        st = l->seek(ctx, 2, &out, &fi, cancel_after, &probe);
        expect(st == LOAD_CANCELLED, "seek() of noisy.gif returned %d, not LOAD_CANCELLED", (int)st);

        image_fini(&out);
        l->close(ctx);
    }
}

/* ------------------------------------------------- T8.36 streaming buffers */

static void t8_36_streaming_reuses_one_buffer(void)
{
    require_fixture_anim4_gif();
    const Loader* l = gif_handler();
    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx;
    LoaderInfo info;
    if (gif_open("anim4.gif", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    /* Frame 0 is kept by the context for the loop; the caller's buffer is
     * refilled in place for every following frame. */
    LoadStatus st = l->first(ctx, &out, false, &fi, NULL, NULL);
    expect(st == LOAD_OK, "first() failed: %s", util_last_error());
    pixel_bgra* buffer = out.bgra;
    expect(test_image_live_buffers() == baseline + 3,
           "a streaming gif holds %d pixel buffers after the first frame",
           (int)(test_image_live_buffers() - baseline));

    for (int i = 1; i < info.frames; ++i) {
        st = l->next(ctx, &out, &fi, NULL, NULL);
        expect(st == LOAD_OK, "frame %d failed: %s", i, util_last_error());
        expect(out.bgra == buffer, "frame %d allocated a new buffer instead of reusing it", i);
    }

    l->close(ctx);
    expect(test_image_live_buffers() == baseline + 1,
           "close() left %d pixel buffers alive; only the caller's remains",
           (int)(test_image_live_buffers() - baseline));
    expect(test_image_live_bytes() >= (size_t)info.width * (size_t)info.height * 4,
           "the caller's frame is not held");

    image_fini(&out);
    expect(test_image_live_buffers() == baseline, "the test leaked a pixel buffer");
}

static void t8_37_non_streaming_hands_over_frame_zero(void)
{
    require_fixture_anim4_gif();
    const Loader* l = gif_handler();
    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx;
    LoaderInfo info;
    if (gif_open("anim4.gif", false, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    LoadStatus st = l->first(ctx, &out, false, &fi, NULL, NULL);
    expect(st == LOAD_OK, "first() failed: %s", util_last_error());
    expect(test_image_live_buffers() == baseline + 2,
           "a non-streaming gif holds %d pixel buffers after the first frame",
           (int)(test_image_live_buffers() - baseline));

    pixel_bgra* buffer = out.bgra;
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

/* -------------------------------- T8.39 delays too small to time anything */

static void t8_39_a_useless_delay_is_the_default_hold(void)
{
    require_fixture_zero_delay_gif();
    const Loader* l = gif_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (gif_open("zero_delay.gif", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    /* Declared delays: 0, 1 and 2 centiseconds. Only the last one is usable. */
    static const int want_delay[3] = { 100, 100, 20 };
    static const int want_color[3] = { 17, 33, 51 };

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    LoadStatus st = l->first(ctx, &out, true, &fi, NULL, NULL);
    expect(st == LOAD_OK, "the first frame failed: %s", util_last_error());

    for (int i = 0; i < 3 && st == LOAD_OK; ++i) {
        expect(fi.index == i, "frame %d is reported as index %d", i, fi.index);
        expect(fi.delay_ms == want_delay[i], "the frame declared %d centiseconds and is held %d ms",
               i, fi.delay_ms);
        expect_color_at(&out, 0, 0, want_color[i], "zero_delay.gif frame");
        if (i + 1 < 3) st = l->next(ctx, &out, &fi, NULL, NULL);
    }

    image_fini(&out);
    l->close(ctx);
}

const Test phase8_gif_tests[] = {
    UNIT_TEST("T8.20", "the header gives geometry, frames and loops",   t8_20_geometry_frames_and_loops),
    UNIT_TEST("T8.21", "frames come in file order with their delays",   t8_21_frame_order_and_delays),
    UNIT_TEST("T8.22", "first() rewinds and replays identically",       t8_22_first_rewinds_the_animation),
    UNIT_TEST("T8.23", "seek lands on any frame index",                 t8_23_seek_lands_on_any_frame),
    UNIT_TEST("T8.24", "seeking out of range is an error",              t8_24_seek_out_of_range),
    UNIT_TEST("T8.25", "partial frames composite onto the canvas",      t8_25_partial_frames_composite),
    UNIT_TEST("T8.26", "disposal 2 clears the frame's region",          t8_26_dispose_2_clears_the_frame),
    UNIT_TEST("T8.27", "disposal 3 restores the canvas",                t8_27_dispose_3_restores_the_canvas),
    UNIT_TEST("T8.28", "a transparent index paints nothing",            t8_28_transparency_leaves_the_canvas),
    UNIT_TEST("T8.29", "interlaced frames are painted pass by pass",    t8_29_interlaced_pass_order),
    UNIT_TEST("T8.30", "a frame's own palette overrides the global one",t8_30_a_frame_palette_overrides_the_global_one),
    UNIT_TEST("T8.31", "a GIF87a frame without a delay is held by default",   t8_31_gif87a_has_no_delays),
    UNIT_TEST("T8.32", "truncated gifs fail to open",                   t8_32_truncated_files_fail_to_open),
    UNIT_TEST("T8.33", "frame data short of its pixels is an error",    t8_33_frame_data_short_of_its_pixels),
    UNIT_TEST("T8.34", "a zero-sized frame is an error",                t8_34_a_zero_sized_frame_is_an_error),
    UNIT_TEST("T8.35", "cancellation stops open, first, next and seek", t8_35_cancellation_stops_the_decode),
    UNIT_TEST("T8.36", "streaming reuses one pixel buffer",             t8_36_streaming_reuses_one_buffer),
    UNIT_TEST("T8.37", "non-streaming hands frame 0 to the caller",     t8_37_non_streaming_hands_over_frame_zero),
    UNIT_TEST("T8.38", "a frame with no color table is an error",       t8_38_a_frame_without_a_color_table_is_an_error),
    UNIT_TEST("T8.39", "a delay too small to time anything is the default hold", t8_39_a_useless_delay_is_the_default_hold),
    TEST_TABLE_END
};
