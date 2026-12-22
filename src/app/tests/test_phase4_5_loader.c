#include "../definc.h"
//

#include "test_phase4_decoders.h"
#include "test_core.h"
#include "fixtures.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

#include "../loader.h"
#include "../mediatype.h"
#include "../image.h"
#include "../media.h"
#include "../config.h"
#include "../util.h"
#include "../window.h"
#include "../dynlib/ffmpeg.h"

/* Phase 4.5 asserts the decode interface itself: the status codes, the cancel
   predicate, who owns frame 0, and the geometry a handler reports from the
   header before any pixel exists. */

/* ---------------------------------------------------------------- helpers */

/* Open a fixture through the handler its probe routes to. */
static LoadStatus open_fixture(const char* fixture, bool streaming,
                               CancelCheckFn cancel, void* cookie,
                               LoaderCtx** ctx, LoaderInfo* info,
                               const Loader** loader)
{
    char* path = fixture_path(fixture);
    MediaProbe probe;

    app_assert(ctx != NULL);
    app_assert(info != NULL);

    if (!test_mediatype_probe_file(path, &probe)) {
        expect(false, "the probe of %s failed: %s", fixture, mediatype_error_text(&probe));
        free(path);
        return LOAD_ERROR;
    }

    const Loader* l = loader_find_format(probe.format);
    if (!l || !loader_decoder_ready(l)) {
        expect(false, "%s routes to a handler with no decoder", fixture);
        mediatype_probe_fini(&probe);
        free(path);
        return LOAD_ERROR;
    }

    LoaderOptions opts;
    opts.stream_frames = streaming;
    opts.app = test_app();
    memset(info, 0, sizeof(*info));
    *ctx = NULL;

    ByteSource src;
    if (!source_open(&probe, &src)) {
        expect(false, "the stream of %s could not be opened: %s",
               fixture, util_last_error());
        mediatype_probe_fini(&probe);
        free(path);
        return LOAD_ERROR;
    }

    LoadStatus st = l->open(&src, &opts, cancel, cookie, ctx, info);

    if (loader) *loader = l;
    mediatype_probe_fini(&probe);
    free(path);
    return st;
}

/* Compare an RGBA buffer with the fixture's seed-driven colours. */
static void expect_pixels_match(const Image* im, unsigned int seed, const char* what)
{
    if (!image_is_valid(im)) { expect(false, "%s carries no pixels", what); return; }

    for (int y = 0; y < im->h; ++y) {
        for (int x = 0; x < im->w; ++x) {
            pixel_bgra want = fixture_expected_pixel(seed, x, y);
            pixel_bgra got  = test_image_px(im, x, y);
            expect(got == want,
                   "%s pixel (%d,%d) is %d,%d,%d,%d; the fixture has %d,%d,%d,%d",
                   what, x, y, pixel_bgra_getr(got), pixel_bgra_getg(got),
                   pixel_bgra_getb(got), pixel_bgra_geta(got),
                   pixel_bgra_getr(want), pixel_bgra_getg(want),
                   pixel_bgra_getb(want), pixel_bgra_geta(want));
            if (test_failure_count() > 8) return;   /* one dump of detail is enough */
        }
    }
}

/* ------------------------------------------------ T4.16 geometry from the header */

static void t4_16_open_reports_geometry_without_pixels(void)
{
    require_fixture_blocks32_jpg();
    require_fixture_header_only_ppm();
    require_fixture_sample_psd();
    require_fixture_seed64_png();
    require_fixture_seed8_bmp();
    require_fixture_seed8_ppm();
    require_fixture_seed8_tga();

    static const struct { const char* fixture; int w, h; MediaFormat fmt; } cases[] = {
        { "seed8.bmp",   8,  8, FMT_BMP },
        { "seed64.png",  64, 64, FMT_PNG },
        { "seed8.tga",   8,  8, FMT_TGA },
        { "sample.psd",  12,  9, FMT_PSD },
        { "seed8.ppm",   8,  8, FMT_PPM },
        { "blocks32.jpg", 32, 32, FMT_JPG },
        { "header_only.ppm", 8, 8, FMT_PPM }
    };

    for (int i = 0; i < (int)countof(cases); ++i) {
        LoaderCtx* ctx = NULL;
        LoaderInfo info;
        const Loader* l = NULL;

        LoadStatus st = open_fixture(cases[i].fixture, true, NULL, NULL, &ctx, &info, &l);
        expect(st == LOAD_OK, "open of %s returned %d: %s",
               cases[i].fixture, (int)st, util_last_error());
        if (st != LOAD_OK) continue;

        expect(info.width == cases[i].w && info.height == cases[i].h,
               "%s reports %dx%d, the header says %dx%d",
               cases[i].fixture, info.width, info.height, cases[i].w, cases[i].h);
        expect(info.frames >= 1, "%s reports %d frames", cases[i].fixture, info.frames);
        expect(info.loops >= 0, "%s reports a negative loop count", cases[i].fixture);

        /* A header without pixel data is readable, and the decode that follows
           it is what fails - the geometry never depends on the pixels. */
        if (strcmp(cases[i].fixture, "header_only.ppm") == 0) {
            Image out; image_init(&out, test_app());
            FrameInfo fi; fi.index = -1; fi.delay_ms = -1;
            LoadStatus decode = l->first(ctx, &out, 1, &fi, NULL, NULL);
            expect(decode == LOAD_ERROR, "a header-only PPM decoded anyway (status %d)",
                   (int)decode);
            expect(!image_is_valid(&out), "the failed decode left a buffer behind");
            expect(util_last_error() && util_last_error()[0],
                   "the failed decode of a header-only PPM has no error text");
            image_fini(&out);
        }

        l->close(ctx);
    }

    /* A handler with no stream behind it fails at open, with the reason in the
       error slot. */
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    memset(&info, 0, sizeof(info));
    ByteSource dead;
    memset(&dead, 0, sizeof(dead));
    expect(loader_find_format(FMT_BMP)->open(&dead, NULL, NULL, NULL, &ctx, &info) == LOAD_ERROR,
           "opening a handler with no stream is not reported as an error");
    expect(ctx == NULL, "open handed out a context it could not back");
    expect(util_last_error() && util_last_error()[0], "a closed stream set no error text");
}

/* ------------------------------------------------- T4.17 last_call transfers */

static void t4_17_last_call_gives_frame_0_to_the_caller(void)
{
    require_fixture_blocks32_jpg();
    require_fixture_handover_jpg();
    require_fixture_seed64_png();
    require_fixture_seed8_bmp();

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    const Loader* l = NULL;

    if (open_fixture("seed8.bmp", true, NULL, NULL, &ctx, &info, &l) != LOAD_OK) return;

    Image a; image_init(&a, test_app());
    FrameInfo fi; fi.index = -1; fi.delay_ms = -1;

    expect(l->first(ctx, &a, 1, &fi, NULL, NULL) == LOAD_OK,
           "the first call failed: %s", util_last_error());
    expect(fi.index == 0, "frame 0 was reported as frame %d", fi.index);
    expect(fi.delay_ms == 0, "a still frame reports a %d ms delay", fi.delay_ms);
    expect_pixels_match(&a, 1, "the transferred frame 0");

    /* The context gave its buffer away, so the next call re-reads the file. */
    Image b; image_init(&b, test_app());
    expect(l->first(ctx, &b, 1, &fi, NULL, NULL) == LOAD_OK,
           "the second call failed: %s", util_last_error());
    expect(a.bgra != b.bgra, "two transfers returned the same buffer");
    expect_pixels_match(&b, 1, "the re-decoded frame 0");

    image_fini(&a);
    image_fini(&b);
    l->close(ctx);

    /* libpng rewinds the handle after handing frame 0 away, so the transfer is
       repeatable there too. */
    LoaderCtx* pctx = NULL;
    LoaderInfo pinfo;
    const Loader* png = NULL;
    if (open_fixture("seed64.png", true, NULL, NULL, &pctx, &pinfo, &png) != LOAD_OK) return;

    Image c; image_init(&c, test_app());
    expect(png->first(pctx, &c, 1, &fi, NULL, NULL) == LOAD_OK,
           "the PNG's frame 0 failed: %s", util_last_error());
    Image d; image_init(&d, test_app());
    expect(png->first(pctx, &d, 1, &fi, NULL, NULL) == LOAD_OK,
           "the PNG's second frame 0 failed: %s", util_last_error());
    expect(c.bgra != d.bgra, "two PNG transfers returned the same buffer");
    expect_pixels_match(&c, 7, "the PNG frame 0 after transfer");
    expect_pixels_match(&d, 7, "the PNG frame 0 re-decoded after transfer");

    image_fini(&c);
    image_fini(&d);
    png->close(pctx);

    /* libjpeg rewinds its handle after a transfer, so a JPEG re-decodes to
       exactly the pixels it produced the first time. */
    LoaderCtx* jctx = NULL;
    LoaderInfo jinfo;
    const Loader* jpeg = NULL;
    if (open_fixture("blocks32.jpg", true, NULL, NULL, &jctx, &jinfo, &jpeg) != LOAD_OK) return;

    Image e; image_init(&e, test_app());
    expect(jpeg->first(jctx, &e, 1, &fi, NULL, NULL) == LOAD_OK,
           "the JPEG's frame 0 failed: %s", util_last_error());
    expect(e.w == 32 && e.h == 32, "the transferred JPEG frame is %dx%d", e.w, e.h);

    Image g; image_init(&g, test_app());
    expect(jpeg->first(jctx, &g, 1, &fi, NULL, NULL) == LOAD_OK,
           "the JPEG's second frame 0 failed: %s", util_last_error());
    expect(e.bgra != g.bgra, "two JPEG transfers returned the same buffer");
    for (int i = 0; i < 32 * 32; ++i)
        expect(e.bgra[i] == g.bgra[i], "the re-decoded JPEG differs at pixel %d", i);
    expect(pixel_bgra_geta(g.bgra[0]) == 255, "a JPEG frame carries an alpha of %d",
           pixel_bgra_geta(g.bgra[0]));

    image_fini(&e);
    image_fini(&g);
    jpeg->close(jctx);

    /* A re-decode after the file changed underneath the context reads the new
       bytes from the top of the file and reports the library's own complaint:
       a closed stream restarts, it does not raise a library state error. */
    LoaderCtx* hctx = NULL;
    LoaderInfo hinfo;
    const Loader* hjpeg = NULL;

    /* The truncation below rewrites the file: it happens on a private copy. */
    char* handover = test_private_name("handover.jpg");
    expect(test_private_copy("handover.jpg"),
           "the private copy of handover.jpg could not be made: %s", util_last_error());
    if (open_fixture(handover, true, NULL, NULL, &hctx, &hinfo, &hjpeg) != LOAD_OK) {
        free(handover);
        return;
    }

    Image ok; image_init(&ok, test_app());
    expect(hjpeg->first(hctx, &ok, 1, &fi, NULL, NULL) == LOAD_OK,
           "the first handover decode failed: %s", util_last_error());
    expect(ok.w == 32 && ok.h == 32, "the handover frame is %dx%d", ok.w, ok.h);

    /* Replace the copy with its own header and the first twenty scan bytes. */
    char* hpath = fixture_path(handover);
    size_t hlen = 0;
    char* hbytes = heap_read_file(hpath, &hlen);
    free(hpath);
    size_t sos = 0;
    if (hbytes) {
        for (size_t i = 0; i + 1 < hlen; ++i) {
            if ((unsigned char)hbytes[i] == 0xFF && (unsigned char)hbytes[i + 1] == 0xDA) {
                sos = i;
                break;
            }
        }
        if (sos) {
            /* The decoder still holds the file, so the replacement shares reads. */
            int cut = fixture_replace_open(handover, hbytes, sos + 20);
            expect(cut, "the handover copy could not be truncated: %s", util_last_error());
        }
        free(hbytes);
    }
    expect(sos != 0, "handover.jpg has no start-of-scan marker");

    util_set_error("");
    Image bad; image_init(&bad, test_app());
    LoadStatus st = hjpeg->first(hctx, &bad, 1, &fi, NULL, NULL);
    expect(st == LOAD_ERROR, "re-decoding the truncated handover file returned %d", (int)st);
    expect(!image_is_valid(&bad), "the failed re-decode produced pixels");

    const char* err = util_last_error();
    expect(err && err[0], "the failed re-decode set no error text");
    expect(strstr(err, "Improper call") == NULL, "the failed re-decode reports \"%s\"",
           err ? err : "");

    image_fini(&bad);
    image_fini(&ok);
    hjpeg->close(hctx);
    free(handover);
}

/* ------------------------------------------------ T4.18 retained frame 0 */

static void t4_18_first_keeps_frame_0_while_the_caller_streams(void)
{
    require_fixture_seed64_png();

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    const Loader* l = NULL;

    if (open_fixture("seed64.png", true, NULL, NULL, &ctx, &info, &l) != LOAD_OK) return;

    Image copy; image_init(&copy, test_app());
    FrameInfo fi; fi.index = -1; fi.delay_ms = -1;

    /* last_call = false: the caller will loop, so the context holds frame 0 and the
       caller gets a copy. */
    expect(l->first(ctx, &copy, 0, &fi, NULL, NULL) == LOAD_OK,
           "first(last_call=false) failed: %s", util_last_error());
    expect_pixels_match(&copy, 7, "the copied frame 0");

    Image moved; image_init(&moved, test_app());
    expect(l->first(ctx, &moved, 1, &fi, NULL, NULL) == LOAD_OK,
           "first(last_call=true) failed: %s", util_last_error());
    expect(moved.bgra != copy.bgra, "the retained frame 0 was handed to two callers");
    expect_pixels_match(&moved, 7, "the retained frame 0 after transfer");

    image_fini(&copy);
    image_fini(&moved);
    l->close(ctx);
}

/* ------------------------------------- T4.19 the hand-over helper itself */

static void t4_19_handover_moves_or_copies_as_asked(void)
{
    Image f0; image_init(&f0, test_app());
    image_alloc(&f0, 3, 2, ALPHA_UNKNOWN);
    for (int i = 0; i < 6; ++i)
        f0.bgra[i] = pixel_bgra_of((unsigned char)(i + 1), 200, 10, 255);
    pixel_bgra* original = f0.bgra;

    Image out; image_init(&out, test_app());

    expect(loader_hand_over_frame(&out, &f0, true, true), "the last-call hand-over failed");
    expect(out.bgra == original, "the last call copied instead of moving the buffer");
    expect(f0.bgra == NULL, "the context kept the buffer it handed away");
    expect(out.w == 3 && out.h == 2, "the transferred image is %dx%d", out.w, out.h);
    expect(!image_has_alpha(&out), "the handed-over opaque image reports alpha");
    image_clear(&out);

    image_alloc(&f0, 3, 2, ALPHA_UNKNOWN);
    for (int i = 0; i < 6; ++i) f0.bgra[i] = pixel_bgra_of((unsigned char)(i + 100), 0, 0, 0);
    original = f0.bgra;

    expect(loader_hand_over_frame(&out, &f0, false, true), "the streaming hand-over failed");
    expect(out.bgra != original, "a streaming caller was given the loader's buffer");
    expect(f0.bgra == original, "the context lost frame 0 it should keep for looping");
    expect(memcmp(out.bgra, original, 6 * sizeof(pixel_bgra)) == 0,
           "the copied frame 0 differs from the stored one");
    expect(image_has_alpha(&out), "the copied transparent image reports no alpha");
    /* A caller that caches every frame needs nothing from the context. */
    expect(loader_hand_over_frame(&out, &f0, false, false), "the non-streaming hand-over failed");
    expect(out.bgra == original, "a frame-caching caller got a copy instead of the buffer");
    expect(f0.bgra == NULL, "the context still holds a frame it transferred");

    image_fini(&f0);
    image_fini(&out);

    /* image_reuse keeps the buffer when the size is unchanged. */
    Image frame; image_init(&frame, test_app());
    expect(image_reuse(&frame, 4, 4, ALPHA_NO), "image_reuse could not allocate 4x4");
    pixel_bgra* p = frame.bgra;
    expect(image_reuse(&frame, 4, 4, ALPHA_NO) && frame.bgra == p,
           "image_reuse reallocated a buffer of the same size");
    expect(image_reuse(&frame, 5, 4, ALPHA_YES) && frame.bgra != p,
           "image_reuse kept a buffer of the wrong size");
    expect(frame.w == 5 && frame.h == 4, "image_reuse left the size at %dx%d", frame.w, frame.h);
    /* The freshly allocated buffer is zeroed, so every alpha byte is 0. */
    expect(image_has_alpha(&frame), "the alpha state passed to image_reuse was ignored");

    Image dup; image_init(&dup, test_app());
    expect(image_copy(&dup, &frame), "image_copy failed");
    expect(dup.bgra != frame.bgra && memcmp(dup.bgra, frame.bgra, image_byte_count(&frame)) == 0,
           "image_copy did not copy the pixels");
    image_fini(&dup);
    image_fini(&frame);
}

/* ------------------------------------------------- T4.20 cancellation */

typedef struct CancelCounter {
    int calls;
    int limit;
} CancelCounter;

/* Deterministic: the predicate fires after a fixed number of units of work,
   never after a delay. */
static bool cancel_after_n_calls(void* cookie)
{
    CancelCounter* cc = (CancelCounter*)cookie;
    ++cc->calls;
    return cc->calls >= cc->limit;
}

static void expect_cancelled_decode(const char* fixture, int limit)
{
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    const Loader* l = NULL;
    CancelCounter cc;
    cc.calls = 0;
    cc.limit = limit;

    util_set_error("");   /* a cancelled load must leave nothing behind */

    LoadStatus st = open_fixture(fixture, true, cancel_after_n_calls, &cc, &ctx, &info, &l);
    if (st == LOAD_OK) {
        if (l->load) st = l->load(ctx, NULL, NULL, cancel_after_n_calls, &cc);
        if (st == LOAD_OK) {
            Image out; image_init(&out, test_app());
            FrameInfo fi; fi.index = -1; fi.delay_ms = -1;
            st = l->first(ctx, &out, true, &fi, cancel_after_n_calls, &cc);
            expect(!image_is_valid(&out), "a cancelled decode of %s produced pixels", fixture);
            image_fini(&out);
        }
        if (ctx) l->close(ctx);
    }

    expect(st == LOAD_CANCELLED,
           "decoding %s with the predicate firing after %d units returned %d, not CANCELLED",
           fixture, limit, (int)st);
    const char* err = util_last_error();
    expect(err == NULL || err[0] == 0, "a cancelled decode of %s set an error: %s",
           fixture, err ? err : "");
}

static void t4_20_cancellation_stops_at_each_unit_of_work(void)
{
    require_fixture_media1200x600_ppm();
    require_fixture_seed256_jpg();
    require_fixture_seed64_png();
    require_fixture_seed8_bmp();

    static const char* fixtures[] = { "seed8.bmp", "seed64.png", "seed256.jpg", "media1200x600.ppm" };

    for (int i = 0; i < (int)countof(fixtures); ++i) {
        LoaderCtx* ctx = NULL;
        LoaderInfo info;
        const Loader* l = NULL;
        CancelCounter cc;
        cc.calls = 0;
        cc.limit = INT_MAX;

        LoadStatus st = open_fixture(fixtures[i], true, cancel_after_n_calls, &cc, &ctx, &info, &l);
        if (st == LOAD_OK) {
            if (l->load) st = l->load(ctx, NULL, NULL, cancel_after_n_calls, &cc);
            if (st == LOAD_OK) {
                Image out; image_init(&out, test_app());
                FrameInfo fi; fi.index = 0; fi.delay_ms = 0;
                st = l->first(ctx, &out, true, &fi, cancel_after_n_calls, &cc);
                image_fini(&out);
            }
            if (ctx) l->close(ctx);
        }

        expect(st == LOAD_OK, "the uncancelled decode of %s returned %d", fixtures[i], (int)st);
        expect(cc.calls >= 2, "the decode of %s consulted the predicate only %d times",
               fixtures[i], cc.calls);

        expect_cancelled_decode(fixtures[i], 0);            /* before the first read */
        expect_cancelled_decode(fixtures[i], cc.calls / 2); /* in the middle of it */
    }
}

/* --------------------------------------- T4.21 a synthetic frame sequence */

/* A handler written inside the test: three 4x3 frames, a thumbnail, seeking and
   a raster. It exercises the entry points no compiled decoder implements yet. */
typedef struct SeqCtx {
    int   w, h, frames, loops, next_index;
    bool  streaming;
    Image frame0;
    int   sink_calls;
} SeqCtx;

static bool seq_frame(SeqCtx* c, int index, Image* out)
{
    if (!image_reuse(out, c->w, c->h, ALPHA_NO)) return false;
    for (int y = 0; y < c->h; ++y) {
        for (int x = 0; x < c->w; ++x) {
            out->bgra[(size_t)y * (size_t)c->w + (size_t)x] =
                pixel_bgra_of((unsigned char)(index * 7 + x),
                              (unsigned char)(index * 11 + y),
                              (unsigned char)(index * 13 + 1), 255);
        }
    }
    return true;
}

static LoadStatus seq_open(ByteSource* src, const LoaderOptions* opts,
                           CancelCheckFn cancel, void* cookie,
                           LoaderCtx** ctx, LoaderInfo* info)
{
    (void)src; (void)cancel; (void)cookie;

    SeqCtx* c = (SeqCtx*)heap_alloc_zero(sizeof(SeqCtx));
    if (!c) return LOAD_ERROR;

    c->w        = 4;
    c->h        = 3;
    c->frames   = 3;
    c->loops    = 2;
    c->streaming = opts ? opts->stream_frames : true;
    c->next_index = 0;
    image_init(&c->frame0, test_app());

    if (info) {
        info->width             = c->w;
        info->height            = c->h;
        info->frames            = c->frames;
        info->loops             = c->loops;
    }
    *ctx = (LoaderCtx*)c;
    return LOAD_OK;
}

static LoadStatus seq_load(LoaderCtx* ctx_, ThumbnailSinkFn sink, void* sink_cookie,
                           CancelCheckFn cancel, void* cookie)
{
    (void)cancel; (void)cookie;
    SeqCtx* c = (SeqCtx*)ctx_;
    app_assert(c != NULL);

    if (!seq_frame(c, 0, &c->frame0)) return LOAD_ERROR;

    if (sink) {
        Image thumb; image_init(&thumb, test_app());
        if (image_alloc(&thumb, 2, 2, ALPHA_NO)) {
            for (int y = 0; y < 2; ++y) {
                for (int x = 0; x < 2; ++x) {
                    thumb.bgra[(size_t)y * 2 + (size_t)x] = pixel_bgra_of(50, 40,
                                                                          (unsigned char)(60 * x + 30), 255);
                }
            }
            ++c->sink_calls;
            sink(sink_cookie, &thumb);   /* the sink owns the buffer from here on */
        }
    }
    return LOAD_OK;
}

static LoadStatus seq_first(LoaderCtx* ctx_, Image* out, bool last_call, FrameInfo* info,
                            CancelCheckFn cancel, void* cookie)
{
    (void)cancel; (void)cookie;
    SeqCtx* c = (SeqCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);

    if (!image_is_valid(&c->frame0) && !seq_frame(c, 0, &c->frame0)) return LOAD_ERROR;
    if (!loader_hand_over_frame(out, &c->frame0, last_call, c->streaming)) return LOAD_ERROR;

    c->next_index = 1;
    if (info) { info->index = 0; info->delay_ms = 100; }
    return LOAD_OK;
}

static LoadStatus seq_next(LoaderCtx* ctx_, Image* inout, FrameInfo* info,
                           CancelCheckFn cancel, void* cookie)
{
    (void)cancel; (void)cookie;
    SeqCtx* c = (SeqCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(inout != NULL);

    if (c->next_index >= c->frames) return LOAD_END;   /* nothing to give: inout stays */
    if (!seq_frame(c, c->next_index, inout)) return LOAD_ERROR;

    if (info) { info->index = c->next_index; info->delay_ms = 100 + c->next_index * 50; }
    ++c->next_index;
    return LOAD_OK;
}

static LoadStatus seq_seek(LoaderCtx* ctx_, int index, Image* out, FrameInfo* info,
                           CancelCheckFn cancel, void* cookie)
{
    (void)cancel; (void)cookie;
    SeqCtx* c = (SeqCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);
    if (index < 0 || index >= c->frames) return LOAD_ERROR;

    if (!seq_frame(c, index, out)) return LOAD_ERROR;
    c->next_index = index + 1;
    if (info) { info->index = index; info->delay_ms = 100 + index * 50; }
    return LOAD_OK;
}

static LoadStatus seq_raster(const LoaderCtx* ctx_, Image* out, const RasterRequest* req,
                             CancelCheckFn cancel, void* cookie)
{
    (void)cancel; (void)cookie;
    const SeqCtx* c = (const SeqCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);
    app_assert(req != NULL);
    if (req->dst_w <= 0 || req->dst_h <= 0) return LOAD_ERROR;

    if (!image_reuse(out, req->dst_w, req->dst_h, ALPHA_NO)) return LOAD_ERROR;

    unsigned char zoom_value = (unsigned char)(req->zoom * 50.0);
    for (int y = 0; y < req->dst_h; ++y) {
        for (int x = 0; x < req->dst_w; ++x) {
            out->bgra[(size_t)y * (size_t)req->dst_w + (size_t)x] =
                pixel_bgra_of((unsigned char)(c->h + req->sub_y + y),
                              (unsigned char)(c->w + req->sub_x + x),
                              zoom_value, 255);
        }
    }
    return LOAD_OK;
}

static void seq_close(LoaderCtx* ctx_)
{
    SeqCtx* c = (SeqCtx*)ctx_;
    app_assert(c != NULL);
    image_fini(&c->frame0);
    free(c);
}

static const Loader g_seq_loader = {
    "sequence", KIND_IMAGE, { FMT_UNKNOWN }, 0,
    seq_open, seq_load, seq_first, seq_next, seq_seek, seq_raster, NULL, seq_close
};

static void t4_21_a_frame_sequence_ends_with_load_end(void)
{

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    LoaderOptions opts; opts.stream_frames = true; opts.app = test_app();

    expect(g_seq_loader.open(NULL, &opts, NULL, NULL, &ctx, &info) == LOAD_OK,
           "the sequence handler could not open");
    expect(info.frames == 3 && info.loops == 2, "the sequence reports %d frames and %d loops",
           info.frames, info.loops);
    expect(loader_is_animated(&g_seq_loader), "a handler with `next` is not animated");
    expect(loader_decoder_ready(&g_seq_loader), "the sequence handler is not ready");

    Image img; image_init(&img, test_app());
    FrameInfo fi; fi.index = -1; fi.delay_ms = -1;

    expect(g_seq_loader.first(ctx, &img, 0, &fi, NULL, NULL) == LOAD_OK, "first() failed");
    expect(fi.index == 0, "first() reported frame %d", fi.index);
    pixel_bgra frame0[4 * 3];
    memcpy(frame0, img.bgra, sizeof(frame0));

    int delivered = 1;   /* first() took frame 0 */
    for (;;) {
        LoadStatus st = g_seq_loader.next(ctx, &img, &fi, NULL, NULL);
        if (st == LOAD_END) break;
        expect(st == LOAD_OK, "next() returned %d", (int)st);
        expect(fi.index == delivered, "next() delivered frame %d as number %d",
               fi.index, delivered);
        expect(fi.delay_ms == 100 + fi.index * 50, "frame %d has a %d ms delay",
               fi.index, fi.delay_ms);
        ++delivered;
    }

    expect(delivered == 3, "a three-frame sequence delivered %d frames", delivered);

    /* LOAD_END gives no frame: the caller's buffer and the FrameInfo stay as they
       were, and the loop that follows is the caller's decision. */
    fi.index = -1;
    fi.delay_ms = -1;
    expect(g_seq_loader.next(ctx, &img, &fi, NULL, NULL) == LOAD_END,
           "an exhausted stream does not report LOAD_END");
    expect(fi.index == -1 && fi.delay_ms == -1,
           "LOAD_END wrote frame info: index %d, delay %d", fi.index, fi.delay_ms);
    expect(image_is_valid(&img), "LOAD_END discarded the caller's buffer");

    /* first() rewinds, so the caller can loop without the loader knowing about it. */
    expect(g_seq_loader.first(ctx, &img, 0, &fi, NULL, NULL) == LOAD_OK,
           "first() after LOAD_END did not rewind");
    expect(fi.index == 0, "the rewound frame is %d", fi.index);
    expect(memcmp(img.bgra, frame0, sizeof(frame0)) == 0, "the rewound frame is not frame 0");

    Image target; image_init(&target, test_app());
    expect(g_seq_loader.seek(ctx, 2, &target, &fi, NULL, NULL) == LOAD_OK, "seek(2) failed");
    expect(fi.index == 2, "seek(2) reported frame %d", fi.index);

    expect(g_seq_loader.seek(ctx, 3, &target, &fi, NULL, NULL) == LOAD_ERROR,
           "seeking past the last frame is not an error");
    expect(g_seq_loader.seek(ctx, -1, &target, &fi, NULL, NULL) == LOAD_ERROR,
           "seeking to a negative index is not an error");

    RasterRequest req;
    req.zoom  = 2.5;
    req.dst_w = 6; req.dst_h = 4;
    req.sub_x = 1; req.sub_y = 2;

    Image raster; image_init(&raster, test_app());
    expect(g_seq_loader.raster(ctx, &raster, &req, NULL, NULL) == LOAD_OK, "raster() failed");
    expect(raster.w == req.dst_w && raster.h == req.dst_h,
           "the raster is %dx%d, the request asked for %dx%d",
           raster.w, raster.h, req.dst_w, req.dst_h);
    pixel_bgra px = test_image_px(&raster, 0, 0);
    expect(pixel_bgra_getr(px) == 125 && pixel_bgra_geta(px) == 255,
           "the raster at zoom 2.5 starts with %d,%d,%d,%d",
           pixel_bgra_getr(px), pixel_bgra_getg(px),
           pixel_bgra_getb(px), pixel_bgra_geta(px));
    px = test_image_px(&raster, 5, 3);
    expect(pixel_bgra_getr(px) == 125 && pixel_bgra_getg(px) == 4 + 1 + 5 &&
           pixel_bgra_getb(px) == 3 + 2 + 3,
           "the raster corner is %d,%d,%d",
           pixel_bgra_getr(px), pixel_bgra_getg(px), pixel_bgra_getb(px));
    image_fini(&raster);

    image_fini(&img);
    image_fini(&target);
    g_seq_loader.close(ctx);
}

/* ----------------------------------------- T4.22 the sink owns its buffer */

static Image g_adopted_thumb;
static int   g_sink_calls;

static void sink_adopt(void* cookie, Image* thumb)
{
    (void)cookie;
    ++g_sink_calls;
    image_clear(&g_adopted_thumb);
    g_adopted_thumb = *thumb;          /* the buffer moves into the sink */
    thumb->bgra = NULL;
    thumb->w = thumb->h = 0;
}

static void sink_free(void* cookie, Image* thumb)
{
    (void)cookie;
    ++g_sink_calls;
    image_fini(thumb);                 /* the sink chose to drop it */
}

static void t4_22_the_sink_owns_what_it_is_handed(void)
{
    require_fixture_seed64_png();

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    image_init(&g_adopted_thumb, test_app());
    g_sink_calls = 0;

    if (open_fixture("seed64.png", true, NULL, NULL, &ctx, &info, NULL) != LOAD_OK) return;
    const Loader* l = loader_find_format(FMT_PNG);

    /* A compiled-in decoder has no embedded preview, so the sink is never fired. */
    l->load(ctx, sink_free, NULL, NULL, NULL);
    expect(g_sink_calls == 0, "the PNG decoder fired the thumbnail sink %d times", g_sink_calls);
    l->close(ctx);

    if (g_seq_loader.open(NULL, NULL, NULL, NULL, &ctx, &info) != LOAD_OK) return;
    g_sink_calls = 0;
    expect(g_seq_loader.load(ctx, sink_adopt, NULL, NULL, NULL) == LOAD_OK,
           "the sequence handler's load failed");
    expect(g_sink_calls == 1, "the sink was called %d times", g_sink_calls);
    expect(image_is_valid(&g_adopted_thumb), "the sink did not receive a thumbnail");
    expect(g_adopted_thumb.w == 2 && g_adopted_thumb.h == 2,
           "the thumbnail is %dx%d, the handler built 2x2",
           g_adopted_thumb.w, g_adopted_thumb.h);
    pixel_bgra px = test_image_px(&g_adopted_thumb, 1, 1);
    expect(px == pixel_bgra_of(50, 40, 90, 255), "the thumbnail pixel is %d,%d,%d,%d",
           pixel_bgra_getr(px), pixel_bgra_getg(px),
           pixel_bgra_getb(px), pixel_bgra_geta(px));
    image_fini(&g_adopted_thumb);
    g_seq_loader.close(ctx);

    /* A sink that frees what it is handed leaks nothing either. */
    if (g_seq_loader.open(NULL, NULL, NULL, NULL, &ctx, &info) == LOAD_OK) {
        g_sink_calls = 0;
        g_seq_loader.load(ctx, sink_free, NULL, NULL, NULL);
        expect(g_sink_calls == 1, "the freeing sink was not called");
        g_seq_loader.close(ctx);
    }
}

/* --------------------------------- T4.23 capability is pointer presence */

static void t4_23_capabilities_are_the_declared_entry_points(void)
{
    static const Loader still_loader = {
        "still", KIND_IMAGE, { FMT_UNKNOWN }, 0,
        seq_open, seq_load, seq_first, NULL, NULL, NULL, NULL, seq_close
    };
    static const Loader vector_loader = {
        "vector", KIND_IMAGE, { FMT_UNKNOWN }, 0,
        seq_open, NULL, NULL, NULL, NULL, seq_raster, NULL, seq_close
    };
    static const Loader walker_loader = {
        "walker", KIND_IMAGE, { FMT_UNKNOWN }, 0,
        seq_open, NULL, NULL, seq_next, NULL, NULL, NULL, seq_close
    };
    static const Loader empty_loader = {
        "unwired", KIND_VIDEO, { FMT_UNKNOWN }, 0,
        NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL
    };

    expect(!loader_is_animated(&still_loader), "a handler without `next` is animated");
    expect(loader_decoder_ready(&still_loader), "a handler with open/first/close is not ready");

    expect(loader_decoder_ready(&vector_loader), "a raster-only handler is not decodable");
    expect(!loader_is_animated(&vector_loader), "the raster-only handler animates");

    expect(loader_is_animated(&walker_loader), "the walker has no `next`");
    expect(!loader_decoder_ready(&walker_loader),
           "a handler with neither `first` nor `raster` cannot decode");

    expect(!loader_decoder_ready(&empty_loader), "an unwired handler reports a decoder");
    expect(!loader_is_animated(&empty_loader), "an unwired handler reports animation");
    expect(!loader_decoder_ready(NULL), "no handler is reported as ready");
    expect(!loader_is_animated(NULL), "no handler is animated");
}

/* ----------------------------------- T4.24 what the media item keeps */

static void t4_24_the_media_item_carries_what_its_handler_reported(Window* win)
{
    require_fixture_clip_mp4();
    require_fixture_sample_psd();
    require_fixture_seed8_png();
    require_fixture_square_svg();

    char* path = fixture_path("seed8.png");
    expect(test_render_load(window_render(win), path), "seed8.png did not load: %s", media_error_text(render_media(window_render(win))));
    expect(test_media_frame_count(render_media(window_render(win))) == 1, "a still PNG reports %d frames", test_media_frame_count(render_media(window_render(win))));
    expect(test_media_loops(render_media(window_render(win))) == 1, "a still PNG loops %d times", test_media_loops(render_media(window_render(win))));
    expect(!media_is_animated(render_media(window_render(win))), "a still PNG is reported as animated");
    int w = 0, h = 0;
    test_media_image_size(render_media(window_render(win)), &w, &h);
    expect(w == 8 && h == 8, "the loaded item is %dx%d", w, h);
    free(path);

    path = fixture_path("sample.psd");
    expect(test_render_load(window_render(win), path), "sample.psd did not load: %s", media_error_text(render_media(window_render(win))));
    expect(test_media_frame_count(render_media(window_render(win))) == 1 && !media_is_animated(render_media(window_render(win))),
           "the PSD item reports %d frames and animation %d",
           test_media_frame_count(render_media(window_render(win))), media_is_animated(render_media(window_render(win))));
    free(path);

    /* The SVG handler keeps geometry, never pixels: it rasterizes per paint. */
    path = fixture_path("square.svg");
    expect(test_render_load(window_render(win), path), "square.svg did not load: %s", media_error_text(render_media(window_render(win))));
    expect(!media_has_pixels(render_media(window_render(win))), "the SVG handler produced a bitmap");
    expect(media_is_vector(render_media(window_render(win))), "the SVG item has no vector context");
    expect(!media_is_animated(render_media(window_render(win))), "an SVG is reported as animated");
    expect(test_media_frame_count(render_media(window_render(win))) == 1, "an SVG reports %d frames", test_media_frame_count(render_media(window_render(win))));
    test_media_image_size(render_media(window_render(win)), &w, &h);
    expect(w == 12 && h == 9, "the SVG geometry is %dx%d", w, h);
    free(path);

    /* A header-only container: FFmpeg reads the file and reports the missing
       index. Its message is collected here rather than printed. */
    path = fixture_path("clip.mp4");
    test_ffmpeg_capture_logs(true);
    test_render_load(window_render(win), path);
    char* log = test_ffmpeg_log_text();
    test_ffmpeg_capture_logs(false);
    expect(strstr(log, "moov atom not found") != NULL,
           "FFmpeg said \"%s\" about clip.mp4", log);
    free(log);
    expect(!media_has_pixels(render_media(window_render(win))), "the video handler produced pixels");
    expect(strstr(media_error_text(render_media(window_render(win))), "FFmpeg") != NULL,
           "the video error text is \"%s\"", media_error_text(render_media(window_render(win))));
    free(path);

    Media* on_screen = render_media(window_render(win));
    test_media_clear(on_screen);
    expect(test_media_frame_count(on_screen) == 0 && test_media_loops(on_screen) == 0 && !media_is_animated(on_screen),
           "clearing the item did not reset the handler state (frames=%d loops=%d animated=%d)",
           test_media_frame_count(on_screen), test_media_loops(on_screen),
           media_is_animated(on_screen) ? 1 : 0);
}

/* ------------------------------- T4.27 a failed decode restarts cleanly */

static void t4_27_a_failed_decode_can_be_tried_again(void)
{
    require_fixture_truncated_jpg();

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    const Loader* l = NULL;
    if (open_fixture("truncated.jpg", true, NULL, NULL, &ctx, &info, &l) != LOAD_OK) return;

    expect(info.width == 32 && info.height == 32,
           "the truncated JPEG reports %dx%d from its header", info.width, info.height);

    FrameInfo fi; fi.index = -1; fi.delay_ms = -1;
    util_set_error("");

    Image a; image_init(&a, test_app());
    LoadStatus st = l->first(ctx, &a, 1, &fi, NULL, NULL);
    expect(st == LOAD_ERROR, "the truncated JPEG returned %d", (int)st);
    expect(!image_is_valid(&a), "the failed decode handed out a buffer");

    /* The retry reads the stream from the start and reports the same
       unfinished scan. */
    Image b; image_init(&b, test_app());
    st = l->first(ctx, &b, 1, &fi, NULL, NULL);
    expect(st == LOAD_ERROR, "retrying the truncated JPEG returned %d", (int)st);
    expect(!image_is_valid(&b), "the retry handed out a buffer");

    const char* err = util_last_error();
    expect(err && err[0], "retrying a broken JPEG set no error text");
    expect(strstr(err, "Improper call") == NULL, "the retry reports \"%s\"", err ? err : "");
    expect(strstr(err, "libjpeg") != NULL, "the retry does not name the library: \"%s\"",
           err ? err : "");

    image_fini(&a);
    image_fini(&b);
    l->close(ctx);
}

/* ------------------------------- T4.28 the header read is a unit of work */

static void t4_28_a_cancelled_header_read_cancels_the_open(void)
{
    require_fixture_blocks32_jpg();

    /* The predicate fires on its second consultation: the entry check passes,
       so the stop lands inside libjpeg's own header read, at a buffer refill. */
    CancelCounter cc;
    cc.calls = 0;
    cc.limit = 2;

    util_set_error("");
    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    const Loader* l = NULL;

    LoadStatus st = open_fixture("blocks32.jpg", true, cancel_after_n_calls, &cc,
                                 &ctx, &info, &l);

    expect(st == LOAD_CANCELLED, "a header read stopped by the predicate returned %d",
           (int)st);
    expect(ctx == NULL, "a cancelled open handed out a context");
    expect(cc.calls >= 2, "the header read never consulted the predicate (%d calls)",
           cc.calls);

    const char* err = util_last_error();
    expect(err == NULL || err[0] == 0, "a cancelled header read set an error: %s",
           err ? err : "");
}

const Test phase4_5_tests[] = {
    UNIT_TEST("T4.16", "open reports geometry before pixels exist", t4_16_open_reports_geometry_without_pixels),
    UNIT_TEST("T4.17", "the last call takes ownership of frame 0", t4_17_last_call_gives_frame_0_to_the_caller),
    UNIT_TEST("T4.18", "first keeps frame 0 for a streaming caller", t4_18_first_keeps_frame_0_while_the_caller_streams),
    UNIT_TEST("T4.19", "frame-0 handover moves or copies as asked", t4_19_handover_moves_or_copies_as_asked),
    UNIT_TEST("T4.20", "cancellation stops the decode without an error", t4_20_cancellation_stops_at_each_unit_of_work),
    UNIT_TEST("T4.21", "a frame sequence ends with LOAD_END", t4_21_a_frame_sequence_ends_with_load_end),
    UNIT_TEST("T4.22", "the thumbnail sink owns the buffer it gets", t4_22_the_sink_owns_what_it_is_handed),
    UNIT_TEST("T4.23", "capabilities are the entry points declared", t4_23_capabilities_are_the_declared_entry_points),
    INTEGRATION_TEST("T4.24", "the media item keeps what its handler reported", t4_24_the_media_item_carries_what_its_handler_reported),
    UNIT_TEST("T4.27", "a failed decode can be tried again", t4_27_a_failed_decode_can_be_tried_again),
    UNIT_TEST("T4.28", "the header read consults the cancel predicate", t4_28_a_cancelled_header_read_cancels_the_open),
    TEST_TABLE_END,
};
