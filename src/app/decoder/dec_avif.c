#include "../definc.h"

#include "dec_avif.h"

#include <string.h>

/* libavif.lib is linked statically (src\external\libavif\build.bat), and it
   decodes AV1 through libdav1d.lib, which the same script builds. */
#include "../../external/libavif/include/avif.h"

#include "../util.h"
#include "../image.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   libavif reads the ISOBMFF container and the AV1 payload of every item; the
   frames of an image sequence are decoded one at a time on demand. Each frame
   is converted to 8-bit BGRA, the alpha plane included, so a picture's samples
   are scaled down from 10- or 12-bit ones. The file is held in memory for the
   duration of the decode, so any frame can be addressed by index.
   doc/decoders/avif.md.
   -------------------------------------------------------------------------- */

#define AVIF_READ_BLOCK 4096

typedef struct AvifCtx {
    ByteSource    src;          /* [owned] the handle the probe opened */
    Application*  app;          /* [1..1] [const] the app its Images are booked on */
    bool          streaming;    /* LoaderOptions.stream_frames */
    char*         data;         /* [1..1] [owned] the container: data_len bytes */
    size_t        data_len;
    avifDecoder*  dec;          /* [1..1] [owned] the parse and the frame walk */
    int           w, h;         /* the picture size the container declares */
    int           frames;       /* 1 for a still */
    int           loops;        /* 0 = forever, 1 = once, N = N passes */
    bool          alpha;        /* the container carries an alpha plane */
    int           cursor;       /* last frame delivered, -1 before the first */
    Image         frame0;       /* [owned] the decoded first frame */
    CancelCheckFn cancel;       /* [0..1] the predicate of the call in flight */
    void*         cancel_cookie;
} AvifCtx;

static void avif_release(AvifCtx* c)
{
    app_assert(c != NULL);
    if (c->dec) avifDecoderDestroy(c->dec);
    source_close(&c->src);
    image_fini(&c->frame0);
    free(c->data);
    free(c);
}

static const char* avif_result_name(avifResult r)
{
    switch ((int)r) {
        case AVIF_RESULT_OK:                    return "no error";
        case AVIF_RESULT_UNKNOWN_ERROR:         return "an unknown error";
        case AVIF_RESULT_INVALID_FTYP:          return "the container has no AVIF brand";
        case AVIF_RESULT_NO_CONTENT:            return "the container holds no image item";
        case AVIF_RESULT_NO_YUV_FORMAT_SELECTED: return "the container selects no YUV format";
        case AVIF_RESULT_REFORMAT_FAILED:       return "the samples cannot be reformatted";
        case AVIF_RESULT_UNSUPPORTED_DEPTH:     return "the container declares a bit depth libavif cannot read";
        case AVIF_RESULT_BMFF_PARSE_FAILED:     return "the container is malformed";
        case AVIF_RESULT_MISSING_IMAGE_ITEM:    return "the container holds no AV1 image item";
        case AVIF_RESULT_DECODE_COLOR_FAILED:   return "the AV1 colour stream is malformed";
        case AVIF_RESULT_DECODE_ALPHA_FAILED:   return "the AV1 alpha stream is malformed";
        case AVIF_RESULT_COLOR_ALPHA_SIZE_MISMATCH: return "the colour and the alpha planes have different sizes";
        case AVIF_RESULT_ISPE_SIZE_MISMATCH:    return "the container's dimensions disagree with the AV1 stream";
        case AVIF_RESULT_NO_CODEC_AVAILABLE:    return "no AV1 codec is available";
        case AVIF_RESULT_NO_IMAGES_REMAINING:   return "the image sequence has no frames left";
        case AVIF_RESULT_INVALID_EXIF_PAYLOAD:  return "the container's Exif payload is invalid";
        case AVIF_RESULT_INVALID_IMAGE_GRID:    return "the image grid of the container is invalid";
        case AVIF_RESULT_TRUNCATED_DATA:        return "the container is cut off";
        case AVIF_RESULT_IO_ERROR:              return "the container could not be read";
        case AVIF_RESULT_OUT_OF_MEMORY:         return "libavif ran out of memory";
        case AVIF_RESULT_INCOMPATIBLE_IMAGE:    return "the picture is incompatible with the container";
        case AVIF_RESULT_INTERNAL_ERROR:        return "libavif failed internally";
        default:                                return "the container is invalid";
    }
}

/* Every libavif failure is reported as what failed, libavif's own reason and the
   result code it returned. */
static void avif_fail(const char* what, avifResult r, const avifDecoder* dec)
{
    app_assert(what != NULL);
    app_assert(dec != NULL);
    if (dec->diag.error[0])
        util_set_error("libavif %s: %s (%s, code %d)", what, dec->diag.error,
                       avif_result_name(r), (int)r);
    else
        util_set_error("libavif %s: %s (code %d)", what, avif_result_name(r), (int)r);
}

/* The whole file into c->data. 1: read; 0: failed (reason in the last-error
   slot); -1: cancelled. */
static int avif_read_all(AvifCtx* c, CancelCheckFn cancel, void* cancel_cookie)
{
    Buf    bit;
    buf_init(&bit);

    unsigned char block[AVIF_READ_BLOCK];
    size_t  got;
    size_t  total = 0;

    while ((got = source_read(&c->src, block, sizeof block)) > 0) {
        if (cancel && cancel(cancel_cookie)) { buf_free(&bit); return -1; }
        if (!buf_reserve(&bit, total + got)) {
            buf_free(&bit);
            util_set_error("the AVIF file is too large to hold in memory");
            return 0;
        }
        buf_append(&bit, block, got);
        total += got;
    }

    if (total == 0) {
        buf_free(&bit);
        util_set_error("the AVIF file is empty");
        return 0;
    }

    c->data     = buf_take(&bit);
    c->data_len = total;
    return 1;
}

/* How long the frame at `index` is held, in milliseconds. */
static int avif_delay_ms(const AvifCtx* c, int index)
{
    app_assert(c != NULL);
    app_assert(c->dec != NULL);

    if (c->frames <= 1) return FRAME_DELAY_FOREVER;

    avifImageTiming timing;
    memset(&timing, 0, sizeof timing);
    if (avifDecoderNthImageTiming(c->dec, (uint32_t)index, &timing) != AVIF_RESULT_OK)
        return 1;
    if (timing.timescale == 0 || timing.durationInTimescales == 0) return 1;

    /* Rounded to the nearest millisecond, and never zero. */
    long long ms = (long long)timing.durationInTimescales * 1000 / (long long)timing.timescale;
    if (ms <= 0) ms = 1;
    if (ms > INT_MAX) ms = INT_MAX;
    return (int)ms;
}

/* Does any pixel of the raster just written carry alpha below 255? */
static alpha_state avif_alpha_state(const AvifCtx* c, const Image* im)
{
    app_assert(c != NULL);
    app_assert(im != NULL);

    if (!c->alpha) return ALPHA_NO;

    const pixel_bgra* px = im->bgra;
    size_t count = (size_t)im->w * (size_t)im->h;
    for (size_t i = 0; i < count; ++i)
        if (pixel_bgra_geta(px[i]) < 255) return ALPHA_YES;
    return ALPHA_NO;
}

/* Decode the frame at `index` of the held container into `into`.
   1: delivered; 0: the sequence has no such frame; -1: failed (reason in the
   last-error slot); -2: cancelled. */
static int avif_fetch(AvifCtx* c, int index, Image* into)
{
    app_assert(c != NULL);
    app_assert(c->dec != NULL);
    app_assert(into != NULL);

    if (index < 0 || index >= c->frames) return 0;
    if (c->cancel && c->cancel(c->cancel_cookie)) return -2;

    avifResult r = avifDecoderNthImage(c->dec, (uint32_t)index);
    if (r != AVIF_RESULT_OK) {
        avif_fail("could not decode AVIF frame %d", r, c->dec);
        return -1;
    }

    const avifImage* img = c->dec->image;
    if (!img || img->width == 0 || img->height == 0) {
        util_set_error("libavif decoded AVIF frame %d with no pixels", index);
        return -1;
    }

    int w = (int)img->width;
    int h = (int)img->height;
    if (!image_reuse(into, w, h, ALPHA_UNKNOWN)) return -1;

    avifRGBImage rgb;
    avifRGBImageSetDefaults(&rgb, img);
    rgb.depth  = 8;
    rgb.format = AVIF_RGB_FORMAT_BGRA;
    rgb.pixels   = (uint8_t*)into->bgra;
    rgb.rowBytes = (uint32_t)w * 4u;

    r = avifImageYUVToRGB(img, &rgb);
    if (r != AVIF_RESULT_OK) {
        avif_fail("could not convert AVIF frame %d to BGRA", r, c->dec);
        return -1;
    }

    image_set_alpha(into, avif_alpha_state(c, into));
    c->cursor = index;
    return 1;
}

/* ---------------------------------------------------------------- entry points */

LoadStatus dec_avif_open(ByteSource* src, const LoaderOptions* opts,
                         CancelCheckFn cancel, void* cancel_cookie,
                         LoaderCtx** ctx, LoaderInfo* info)
{
    app_assert(src != NULL);
    app_assert(ctx != NULL);
    app_assert(info != NULL);
    *ctx = NULL;
    memset(info, 0, sizeof(*info));

    if (!src->file) {
        util_set_error("the media stream is closed");
        return LOAD_ERROR;
    }
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    AvifCtx* c = (AvifCtx*)heap_alloc_zero(sizeof(AvifCtx));
    if (!c) {
        util_set_error("out of memory for the libavif context");
        return LOAD_ERROR;
    }
    c->src           = *src;
    c->app           = opts ? opts->app : NULL;
    c->streaming     = opts ? opts->stream_frames : true;
    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;
    c->cursor        = -1;
    image_init(&c->frame0, c->app);

    int st = avif_read_all(c, cancel, cancel_cookie);
    if (st == -1) { avif_release(c); return LOAD_CANCELLED; }
    if (st == 0)  { avif_release(c); return LOAD_ERROR; }

    c->dec = avifDecoderCreate();
    if (!c->dec) {
        util_set_error("libavif could not create a decoder");
        avif_release(c);
        return LOAD_ERROR;
    }
    /* libavif's own cap on the pixel count stays; a single dimension is not
       limited and the frame count of a sequence is not capped. */
    c->dec->imageDimensionLimit = 0;
    c->dec->imageCountLimit     = 0;
    c->dec->maxThreads          = 1;

    avifDecoderSetIOMemory(c->dec, (const uint8_t*)c->data, c->data_len);

    avifResult r = avifDecoderParse(c->dec);
    if (r != AVIF_RESULT_OK) {
        avif_fail("could not read the AVIF container", r, c->dec);
        avif_release(c);
        return LOAD_ERROR;
    }

    c->w     = (int)c->dec->image->width;
    c->h     = (int)c->dec->image->height;
    c->frames = (int)c->dec->imageCount;
    c->alpha  = c->dec->alphaPresent != 0;

    if (c->w <= 0 || c->h <= 0 || c->frames <= 0) {
        util_set_error("libavif read the AVIF image as %dx%d with %d frames",
                       c->w, c->h, c->frames);
        avif_release(c);
        return LOAD_ERROR;
    }

    /* repetitionCount counts the repeats after the first pass. */
    if (c->frames <= 1) c->loops = 1;
    else if (c->dec->repetitionCount == AVIF_REPETITION_COUNT_INFINITE) c->loops = 0;
    else if (c->dec->repetitionCount == AVIF_REPETITION_COUNT_UNKNOWN)  c->loops = 1;
    else if (c->dec->repetitionCount < 0)                              c->loops = 1;
    else                                                              c->loops = c->dec->repetitionCount + 1;

    info->width    = c->w;
    info->height   = c->h;
    info->frames   = c->frames;
    info->loops    = c->loops;
    info->can_seek = true;    /* every frame is decoded from the held container */

    *ctx = (LoaderCtx*)c;
    return LOAD_OK;
}

LoadStatus dec_avif_first(LoaderCtx* ctx_, Image* out, bool last_call, FrameInfo* info,
                          CancelCheckFn cancel, void* cancel_cookie)
{
    AvifCtx* c = (AvifCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(c->dec != NULL);
    app_assert(out != NULL);

    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    int st = avif_fetch(c, 0, &c->frame0);
    if (st == -2) return LOAD_CANCELLED;
    if (st == 0) {
        util_set_error("libavif produced no AVIF frame");
        return LOAD_ERROR;
    }
    if (st == -1) return LOAD_ERROR;

    if (!loader_hand_over_frame(out, &c->frame0, last_call, c->streaming)) {
        util_set_error("out of memory for the first AVIF frame");
        return LOAD_ERROR;
    }
    if (info) {
        info->index    = 0;
        info->delay_ms = avif_delay_ms(c, 0);
    }
    return LOAD_OK;
}

LoadStatus dec_avif_next(LoaderCtx* ctx_, Image* inout, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie)
{
    AvifCtx* c = (AvifCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(c->dec != NULL);
    app_assert(inout != NULL);

    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    if (c->frames <= 1) return LOAD_END;

    int next = c->cursor + 1;
    if (next >= c->frames) return LOAD_END;

    int st = avif_fetch(c, next, inout);
    if (st == -2) return LOAD_CANCELLED;
    if (st == 0) {
        util_set_error("libavif ran out of AVIF frames before frame %d", next);
        return LOAD_ERROR;
    }
    if (st == -1) return LOAD_ERROR;

    if (info) {
        info->index    = c->cursor;
        info->delay_ms = avif_delay_ms(c, c->cursor);
    }
    return LOAD_OK;
}

LoadStatus dec_avif_seek(LoaderCtx* ctx_, int frame_index, Image* out, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie)
{
    AvifCtx* c = (AvifCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(c->dec != NULL);
    app_assert(out != NULL);

    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    if (frame_index < 0 || frame_index >= c->frames) {
        util_set_error("AVIF frame %d is outside the %d frames of the sequence",
                       frame_index, c->frames);
        return LOAD_ERROR;
    }

    int st = avif_fetch(c, frame_index, out);
    if (st == -2) return LOAD_CANCELLED;
    if (st == 0) {
        util_set_error("libavif ran out of AVIF frames before frame %d", frame_index);
        return LOAD_ERROR;
    }
    if (st == -1) return LOAD_ERROR;

    if (info) {
        info->index    = c->cursor;
        info->delay_ms = avif_delay_ms(c, c->cursor);
    }
    return LOAD_OK;
}

void dec_avif_close(LoaderCtx* ctx_)
{
    avif_release((AvifCtx*)ctx_);
}
