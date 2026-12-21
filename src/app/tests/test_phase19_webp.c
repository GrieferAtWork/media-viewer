#include "../definc.h"
//
#include "test_phase19_webp.h"
#include "test_core.h"
#include "fixtures.h"
#include "fixtures_webp.h"

#include <stdio.h>
#include <string.h>

#include "../loader.h"
#include "../mediatype.h"
#include "../image.h"
#include "../stream.h"
#include "../util.h"
#include "../anim.h"
#include "../media.h"
#include "../render.h"
#include "../ui_bar.h"
#include "../window.h"

/* Phase 19 (WebP): the libwebp handler's geometry, frame walk, canvas
   compositing, seeking, cancellation and failure reports - and the routing that
   took WebP out of the FFmpeg handler. */

/* ---------------------------------------------------------------- helpers */

static const Loader* webp_handler(void)
{
    const Loader* l = loader_find_format(FMT_WEBP);
    expect(l && loader_decoder_ready(l), "the libwebp handler is not wired up");
    return l;
}

/* Open a fixture through the libwebp handler. */
static LoadStatus webp_open(const char* fixture, bool streaming,
                            CancelCheckFn cancel, void* cookie,
                            LoaderCtx** ctx, LoaderInfo* info)
{
    char* path = fixture_path(fixture);
    MediaProbe probe;
    const Loader* l = webp_handler();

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

static void expect_pixel_at(const Image* im, int x, int y, unsigned int seed,
                            int alpha, const char* what)
{
    pixel_bgra got = test_image_px(im, x, y);
    if (got == 0) {
        expect(false, "%s has no pixel (%d,%d)", what, x, y);
        return;
    }
    pixel_bgra want = pixel_bgra_witha(fixture_expected_pixel(seed, x, y), alpha);
    expect(got == want,
           "%s pixel (%d,%d) is %d,%d,%d,%d; the fixture has %d,%d,%d,%d",
           what, x, y,
           pixel_bgra_getr(got), pixel_bgra_getg(got), pixel_bgra_getb(got), pixel_bgra_geta(got),
           pixel_bgra_getr(want), pixel_bgra_getg(want), pixel_bgra_getb(want), alpha);
}

static void expect_flat(const Image* im, unsigned int seed, int alpha, const char* what)
{
    if (!image_is_valid(im)) { expect(false, "%s carries no pixels", what); return; }

    for (int y = 0; y < im->h && test_failure_count() <= 8; ++y)
        for (int x = 0; x < im->w; ++x)
            expect_pixel_at(im, x, y, seed, alpha, what);
}

static int in_rect(int x, int y, int rx, int ry, int rw, int rh)
{
    return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}

typedef struct CancelProbe { int calls; int stop_after; } CancelProbe;

static bool cancel_after(void* cookie)
{
    CancelProbe* p = (CancelProbe*)cookie;
    return p && ++p->calls >= p->stop_after;
}

/* ---------------------------------- T19.1 WebP is routed to libwebp --------- */

static void t19_1_webp_routes_to_libwebp(void)
{
    const Loader* l = loader_find_format(FMT_WEBP);
    expect(l != NULL, "no handler is registered for WebP");
    if (!l) return;

    expect(strcmp(l->name, "libwebp") == 0, "the WebP handler is called %s", l->name);
    expect(l->kind == KIND_IMAGE, "the WebP handler is kind %s", mediatype_kind_name(l->kind));
    expect(loader_decoder_ready(l), "the libwebp handler is not ready");
    expect(loader_is_animated(l), "libwebp has no frame walk");
    expect(loader_is_text(l) == false, "libwebp is not a text handler");
    expect(l->raster == NULL, "libwebp rasterizes a bitmap");
    expect(l->load == NULL, "libwebp reads a preview a WebP does not carry");
    expect(l->seek != NULL, "libwebp cannot address a frame by index");

    /* FFmpeg still owns the containers it demuxes, but not WebP. */
    const Loader* ffmpeg = loader_find_format(FMT_MP4);
    expect(ffmpeg && strcmp(ffmpeg->name, "ffmpeg") == 0, "the FFmpeg handler is gone");
    if (ffmpeg) {
        for (int i = 0; i < LOADER_FORMATS_PER_HANDLER; ++i)
            expect(ffmpeg->formats[i] != FMT_WEBP, "FFmpeg still claims WebP");
    }

    expect(mediatype_format_from_extension("shot.webp") == FMT_WEBP,
           "the extension table does not know 'webp'");
}

/* --------------------------------- T19.2 a still WebP ----------------------- */

static void t19_2_a_still_webp_is_one_frame(void)
{
    require_fixture_webp_alpha_webp();
    require_fixture_webp_clear_webp();
    require_fixture_webp_still_webp();
    static const struct { const char* name; int w, h; unsigned int seed; bool pixels; } cases[] = {
        { "webp_still.webp", 40, 30, 11, true  },
        { "webp_alpha.webp", 36, 24, 7,  false },
        { "webp_clear.webp", 20, 16, 5,  false },
    };

    const Loader* l = webp_handler();
    for (size_t i = 0; i < countof(cases); ++i) {
        LoaderCtx* ctx;
        LoaderInfo info;
        if (webp_open(cases[i].name, true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

        expect(info.width  == cases[i].w,     "%s reports a %d wide picture; the fixture is %d",
               cases[i].name, info.width, cases[i].w);
        expect(info.height == cases[i].h,     "%s reports a %d high picture; the fixture is %d",
               cases[i].name, info.height, cases[i].h);
        expect(info.frames == 1,              "%s reports %d frames", cases[i].name, info.frames);
        expect(info.loops  == 1,              "%s reports %d plays", cases[i].name, info.loops);
        expect(info.can_seek,                 "%s is not addressable by frame index", cases[i].name);

        Image out;
        image_init(&out, test_app());
        FrameInfo fi;
        memset(&fi, 0, sizeof(fi));

        LoadStatus st = l->first(ctx, &out, true, &fi, NULL, NULL);
        expect(st == LOAD_OK, "the first frame of %s failed: %s", cases[i].name, util_last_error());
        expect(fi.index == 0 && fi.delay_ms == 0,
               "frame 0 of %s is index %d with a %d ms delay", cases[i].name, fi.index, fi.delay_ms);
        if (cases[i].pixels) expect_flat(&out, cases[i].seed, 255, cases[i].name);

        st = l->next(ctx, &out, &fi, NULL, NULL);
        expect(st == LOAD_END, "after the only frame next() returned %d", (int)st);

        image_fini(&out);
        l->close(ctx);
    }
}

/* ---------------------------------- T19.3 alpha channels -------------------- */

static void t19_3_alpha_channels_survive(void)
{
    require_fixture_webp_alpha_webp();
    const Loader* l = webp_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (webp_open("webp_alpha.webp", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "webp_alpha.webp failed: %s", util_last_error());
    expect(image_has_alpha(&out), "the alpha channel of webp_alpha.webp is not read");

    for (int y = 0; y < info.height && test_failure_count() <= 8; ++y)
        for (int x = 0; x < info.width; ++x) {
            if (x >= out.w || y >= out.h) { expect(false, "no pixel (%d,%d)", x, y); continue; }
            pixel_bgra got = test_image_px(&out, x, y);
            pixel_bgra want = fixture_expected_pixel(7, x, y);
            expect(pixel_bgra_getr(got) == pixel_bgra_getr(want) &&
                   pixel_bgra_getg(got) == pixel_bgra_getg(want) &&
                   pixel_bgra_getb(got) == pixel_bgra_getb(want),
                   "pixel (%d,%d) is %d,%d,%d; the fixture has %d,%d,%d",
                   x, y, pixel_bgra_getr(got), pixel_bgra_getg(got), pixel_bgra_getb(got),
                   pixel_bgra_getr(want), pixel_bgra_getg(want), pixel_bgra_getb(want));
            expect(pixel_bgra_geta(got) == (int)fixture_webp_alpha_at(7, x, y),
                   "pixel (%d,%d) has alpha %d; the fixture has %d",
                   x, y, pixel_bgra_geta(got), (int)fixture_webp_alpha_at(7, x, y));
        }

    image_fini(&out);
    l->close(ctx);
}

static void t19_4_a_clear_webp_is_transparent(void)
{
    require_fixture_webp_clear_webp();
    const Loader* l = webp_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (webp_open("webp_clear.webp", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, true, &fi, NULL, NULL) == LOAD_OK,
           "webp_clear.webp failed: %s", util_last_error());
    expect(image_has_alpha(&out), "a fully transparent WebP reports no alpha");
    for (int y = 0; y < info.height && test_failure_count() <= 8; ++y)
        for (int x = 0; x < info.width; ++x) {
            if (x >= out.w || y >= out.h) { expect(false, "no pixel (%d,%d)", x, y); continue; }
            pixel_bgra px = test_image_px(&out, x, y);
            expect(pixel_bgra_geta(px) == 0, "pixel (%d,%d) of webp_clear.webp has alpha %d",
                   x, y, pixel_bgra_geta(px));
        }

    image_fini(&out);
    l->close(ctx);
}

/* -------------------------- T19.5 frames, delays and looping ---------------- */

static void t19_5_frames_come_in_order_with_delays(void)
{
    require_fixture_webp_spin_webp();
    const Loader* l = webp_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (webp_open("webp_spin.webp", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    expect(info.width == 32 && info.height == 24, "webp_spin.webp reports %dx%d", info.width, info.height);
    expect(info.frames == 4, "webp_spin.webp reports %d frames", info.frames);
    expect(info.loops == 0, "webp_spin.webp reports %d plays; the ANIM count is 0", info.loops);

    static const int want_delay[4] = { 100, 200, 50, 300 };
    static const unsigned int want_seed[4] = { 101, 102, 103, 104 };

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;
    memset(&fi, 0, sizeof(fi));

    LoadStatus st = l->first(ctx, &out, true, &fi, NULL, NULL);
    for (int i = 0; i < 4 && st == LOAD_OK; ++i) {
        expect(fi.index == i, "frame %d is reported as index %d", i, fi.index);
        expect(fi.delay_ms == want_delay[i], "frame %d is held %d ms; the fixture holds it %d ms",
               i, fi.delay_ms, want_delay[i]);
        expect_flat(&out, want_seed[i], 255, "webp_spin.webp frame");
        st = l->next(ctx, &out, &fi, NULL, NULL);
    }
    expect(st == LOAD_END, "the fourth frame is followed by %d", (int)st);

    /* first() starts the walk over. */
    st = l->first(ctx, &out, true, &fi, NULL, NULL);
    expect(st == LOAD_OK, "replaying webp_spin.webp failed: %s", util_last_error());
    expect(fi.index == 0 && fi.delay_ms == 100, "the replay starts at index %d, %d ms",
           fi.index, fi.delay_ms);
    expect_flat(&out, 101, 255, "webp_spin.webp after a rewind");

    image_fini(&out);
    l->close(ctx);
}

/* ----------------------- T19.6 partial frames on the canvas ----------------- */

/* webp_canvas.webp: frame 0 covers the 48x32 canvas, frame 1 (12,8)-(24x16) is
   painted without blending and then cleared, frame 2 (4,4)-(16x16) blends over
   what is left. */
static void t19_6_partial_frames_composite_on_the_canvas(void)
{
    require_fixture_webp_canvas_webp();
    const Loader* l = webp_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (webp_open("webp_canvas.webp", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    expect(info.frames == 3, "webp_canvas.webp reports %d frames", info.frames);
    expect(info.loops == 2,  "webp_canvas.webp reports %d plays", info.loops);

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    LoadStatus st = l->first(ctx, &out, true, &fi, NULL, NULL);
    expect(st == LOAD_OK, "frame 0 of webp_canvas.webp failed: %s", util_last_error());
    expect_flat(&out, 201, 255, "webp_canvas.webp frame 0");

    st = l->next(ctx, &out, &fi, NULL, NULL);
    expect(st == LOAD_OK, "frame 1 failed: %s", util_last_error());
    for (int y = 0; y < info.height && test_failure_count() <= 8; ++y) {
        for (int x = 0; x < info.width; ++x) {
            if (in_rect(x, y, 12, 8, 24, 16)) expect_pixel_at(&out, x, y, 202, 255, "the painted frame");
            else                               expect_pixel_at(&out, x, y, 201, 255, "the canvas around it");
        }
    }

    st = l->next(ctx, &out, &fi, NULL, NULL);
    expect(st == LOAD_OK, "frame 2 failed: %s", util_last_error());
    for (int y = 0; y < info.height && test_failure_count() <= 8; ++y) {
        for (int x = 0; x < info.width; ++x) {
            if (in_rect(x, y, 4, 4, 16, 16))       expect_pixel_at(&out, x, y, 203, 255, "the blended frame");
            else if (in_rect(x, y, 12, 8, 24, 16)) expect_pixel_at(&out, x, y, 201, 0,   "the cleared region");
            else                                   expect_pixel_at(&out, x, y, 201, 255, "the untouched canvas");
        }
    }

    st = l->next(ctx, &out, &fi, NULL, NULL);
    expect(st == LOAD_END, "three frames are followed by %d", (int)st);

    image_fini(&out);
    l->close(ctx);
}

/* ------------------------------ T19.7 seeking by index ---------------------- */

static void t19_7_seek_addresses_any_frame(void)
{
    require_fixture_webp_spin_webp();
    const Loader* l = webp_handler();
    LoaderCtx* ctx;
    LoaderInfo info;
    if (webp_open("webp_spin.webp", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    static const int want_index[3]  = { 3, 0, 2 };
    static const int want_delay[3]  = { 300, 100, 50 };
    static const unsigned int want_seed[3] = { 104, 101, 103 };

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    for (int i = 0; i < 3; ++i) {
        LoadStatus st = l->seek(ctx, want_index[i], &out, &fi, NULL, NULL);
        expect(st == LOAD_OK, "seeking to frame %d failed: %s", want_index[i], util_last_error());
        expect(fi.index == want_index[i], "frame %d is reported as index %d", want_index[i], fi.index);
        expect(fi.delay_ms == want_delay[i], "frame %d is held %d ms", want_index[i], fi.delay_ms);
        expect_flat(&out, want_seed[i], 255, "the sought frame");
    }

    /* The walk continues from wherever the seek left it: frame 2, then the end. */
    LoadStatus st = l->next(ctx, &out, &fi, NULL, NULL);
    expect(st == LOAD_OK, "a seek to frame 2 is followed by %d", (int)st);
    expect(fi.index == 3, "the frame after the seek is index %d", fi.index);
    expect_flat(&out, 104, 255, "the frame after the seek");
    st = l->next(ctx, &out, &fi, NULL, NULL);
    expect(st == LOAD_END, "the last frame is followed by %d", (int)st);

    st = l->seek(ctx, 4, &out, &fi, NULL, NULL);
    expect(st == LOAD_ERROR, "a seek past the end returned %d", (int)st);
    expect(util_last_error() != NULL && strstr(util_last_error(), "outside") != NULL,
           "the out-of-range seek says \"%s\"", util_last_error());
    st = l->seek(ctx, -1, &out, &fi, NULL, NULL);
    expect(st == LOAD_ERROR, "a negative frame index returned %d", (int)st);

    image_fini(&out);
    l->close(ctx);
}

/* ------------------------- T19.8 a damaged bitstream fails ------------------ */

static void t19_8_a_cut_webp_reports_why(void)
{
    require_fixture_webp_cut_webp();
    const Loader* l = webp_handler();
    LoaderCtx* ctx;
    LoaderInfo info;

    LoadStatus st = webp_open("webp_cut.webp", true, NULL, NULL, &ctx, &info);
    expect(st == LOAD_ERROR, "a 20-byte WebP opened with status %d", (int)st);
    expect(util_last_error() != NULL && *util_last_error() != '\0', "the failure carries no message");
    expect(strstr(util_last_error(), "truncated") != NULL,
           "the truncated WebP reports \"%s\"", util_last_error());
    expect(ctx == NULL, "a failed open left a context behind");
}

static void t19_9_a_frame_outside_the_canvas_fails(void)
{
    require_fixture_webp_outside_webp();
    const Loader* l = webp_handler();
    LoaderCtx* ctx;
    LoaderInfo info;

    LoadStatus st = webp_open("webp_outside.webp", true, NULL, NULL, &ctx, &info);
    expect(st == LOAD_ERROR, "a frame outside its canvas opened with status %d", (int)st);
    expect(util_last_error() != NULL && *util_last_error() != '\0', "the failure carries no message");
    expect(ctx == NULL, "a failed open left a context behind");
}

/* ------------------------------ T19.10 cancellation ------------------------- */

static void t19_10_cancellation_stops_the_decode(void)
{
    require_fixture_webp_spin_webp();
    const Loader* l = webp_handler();
    LoaderCtx* ctx;
    LoaderInfo info;

    /* Cancelled before the file is read. */
    CancelProbe before = { 0, 1 };
    LoadStatus st = webp_open("webp_spin.webp", true, cancel_after, &before, &ctx, &info);
    expect(st == LOAD_CANCELLED, "opening with the cancel flag set returned %d", (int)st);

    /* Cancelled while the bitstream is being read. */
    CancelProbe during = { 0, 2 };
    st = webp_open("webp_spin.webp", true, cancel_after, &during, &ctx, &info);
    expect(st == LOAD_CANCELLED, "reading a WebP with the cancel flag set returned %d", (int)st);

    /* A frame at a time: first stops, then next, then seek. */
    if (webp_open("webp_spin.webp", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    CancelProbe first = { 0, 1 };
    st = l->first(ctx, &out, true, &fi, cancel_after, &first);
    expect(st == LOAD_CANCELLED, "first() with the cancel flag set returned %d", (int)st);

    if (l->first(ctx, &out, true, &fi, NULL, NULL) != LOAD_OK) { image_fini(&out); l->close(ctx); return; }

    CancelProbe next = { 0, 1 };
    st = l->next(ctx, &out, &fi, cancel_after, &next);
    expect(st == LOAD_CANCELLED, "next() with the cancel flag set returned %d", (int)st);

    CancelProbe seek = { 0, 1 };
    st = l->seek(ctx, 2, &out, &fi, cancel_after, &seek);
    expect(st == LOAD_CANCELLED, "seek() with the cancel flag set returned %d", (int)st);

    image_fini(&out);
    l->close(ctx);
}

/* ---------------- T19.11 the frame buffers a walk keeps alive --------------- */

static void t19_11_streaming_reuses_the_callers_buffer(void)
{
    require_fixture_webp_spin_webp();
    const Loader* l = webp_handler();
    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx;
    LoaderInfo info;
    if (webp_open("webp_spin.webp", true, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    expect(l->first(ctx, &out, false, &fi, NULL, NULL) == LOAD_OK, "first() failed: %s", util_last_error());
    /* frame 0 is kept for the loop; the caller's buffer is refilled in place. */
    expect(test_image_live_buffers() == baseline + 2,
           "a streaming WebP walk holds %d pixel buffers after the first frame",
           (int)(test_image_live_buffers() - baseline));
    pixel_bgra* buffer = out.bgra;
    for (int i = 1; i < info.frames; ++i) {
        LoadStatus st = l->next(ctx, &out, &fi, NULL, NULL);
        expect(st == LOAD_OK, "frame %d failed: %s", i, util_last_error());
        expect(out.bgra == buffer, "frame %d allocated a new pixel buffer", i);
    }
    expect(test_image_live_buffers() == baseline + 2,
           "a streaming WebP walk still holds %d pixel buffers", (int)(test_image_live_buffers() - baseline));

    l->close(ctx);
    expect(test_image_live_buffers() == baseline + 1, "close() left %d pixel buffers alive; only the caller's remains",
           (int)(test_image_live_buffers() - baseline));
    image_fini(&out);
    expect(test_image_live_buffers() == baseline, "the test leaked a pixel buffer");
}

static void t19_12_non_streaming_hands_over_frame_zero(void)
{
    require_fixture_webp_spin_webp();
    const Loader* l = webp_handler();
    long long baseline = test_image_live_buffers();

    LoaderCtx* ctx;
    LoaderInfo info;
    if (webp_open("webp_spin.webp", false, NULL, NULL, &ctx, &info) != LOAD_OK) return;

    Image out;
    image_init(&out, test_app());
    FrameInfo fi;

    LoadStatus st = l->first(ctx, &out, false, &fi, NULL, NULL);
    expect(st == LOAD_OK, "first() failed: %s", util_last_error());
    expect(test_image_live_buffers() == baseline + 1,
           "a cached WebP walk holds %d pixel buffers after the first frame",
           (int)(test_image_live_buffers() - baseline));

    pixel_bgra* buffer = out.bgra;
    for (int i = 1; i < info.frames; ++i) {
        st = l->next(ctx, &out, &fi, NULL, NULL);
        expect(st == LOAD_OK, "frame %d failed: %s", i, util_last_error());
        expect(out.bgra == buffer, "frame %d allocated a new pixel buffer", i);
    }

    l->close(ctx);
    expect(test_image_live_buffers() == baseline + 1, "close() left %d extra buffers",
           (int)(test_image_live_buffers() - baseline));
    image_fini(&out);
    expect(test_image_live_buffers() == baseline, "the test leaked a pixel buffer");
}

/* ---------------- T19.13 what the window does with a WebP ------------------- */

static void t19_13_a_webp_animation_plays_in_the_window(Window* win)
{
    require_fixture_webp_spin_webp();
    require_fixture_webp_still_webp();
    Frame* f = test_scene(win, "webp_spin.webp", 400, 300);
    Media* m = render_media(window_render(win));

    expect(media_is_animated(m), "webp_spin.webp is not recognised as animated");
    expect(anim_active(media_anim(m)), "webp_spin.webp has no playback object");
    expect(test_anim_frame_count(media_anim(m)) == 4, "playback sees %d frames",
           test_anim_frame_count(media_anim(m)));
    expect(anim_playing(media_anim(m)), "a WebP animation is not playing");
    test_frame_free(f);

    f = test_scene(win, "webp_still.webp", 400, 300);
    m = render_media(window_render(win));
    expect(!media_is_animated(m), "a still WebP is treated as animated");
    expect(media_anim(m) == NULL, "playback opened for a still WebP");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE),
           "Play/Pause is shown for a still WebP");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_SEEK),
           "the seek bar is shown for a still WebP");
    test_frame_free(f);
}

const Test phase19_webp_tests[] = {
    UNIT_TEST("T19.1",  "WebP is routed to libwebp, not FFmpeg",          t19_1_webp_routes_to_libwebp),
    UNIT_TEST("T19.2",  "a still WebP is one frame of exact pixels",      t19_2_a_still_webp_is_one_frame),
    UNIT_TEST("T19.3",  "the alpha channel of a WebP survives",           t19_3_alpha_channels_survive),
    UNIT_TEST("T19.4",  "a transparent WebP stays transparent",           t19_4_a_clear_webp_is_transparent),
    UNIT_TEST("T19.5",  "frames come in file order with their delays",    t19_5_frames_come_in_order_with_delays),
    UNIT_TEST("T19.6",  "partial frames composite onto the canvas",       t19_6_partial_frames_composite_on_the_canvas),
    UNIT_TEST("T19.7",  "any frame can be addressed by index",            t19_7_seek_addresses_any_frame),
    UNIT_TEST("T19.8",  "a cut-off bitstream reports why it failed",      t19_8_a_cut_webp_reports_why),
    UNIT_TEST("T19.9",  "a frame outside the canvas is an error",         t19_9_a_frame_outside_the_canvas_fails),
    UNIT_TEST("T19.10", "cancellation stops open, first, next and seek",  t19_10_cancellation_stops_the_decode),
    UNIT_TEST("T19.11", "a streaming walk reuses the caller's buffer",    t19_11_streaming_reuses_the_callers_buffer),
    UNIT_TEST("T19.12", "non-streaming hands frame 0 to the caller",      t19_12_non_streaming_hands_over_frame_zero),
    INTEGRATION_TEST("T19.13", "a WebP animation plays, a still one does not", t19_13_a_webp_animation_plays_in_the_window),
    TEST_TABLE_END
};
