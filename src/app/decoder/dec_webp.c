#include "../definc.h"

#include "dec_webp.h"

#include <string.h>

#include "../../external/libwebp/include/decode.h"
#include "../../external/libwebp/include/demux.h"

#include "../util.h"
#include "../image.h"
#include "../mediatype.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   libwebp, delivering the canvas as 8-bit BGRA: the file is read whole into
   memory, the animation decoder composites each frame onto the canvas (blend
   "over", disposal as the ANMF flags say) and hands out full-canvas frames.
   A frame is the unit of work the cancel predicate is consulted at; reading the
   file is done in WEBP_READ_BLOCK blocks. doc/decoders.md.
   -------------------------------------------------------------------------- */

#define WEBP_READ_BLOCK 4096

typedef struct WebpCtx {
    ByteSource         src;          /* [owned] the handle the probe opened */
    Application*       app;          /* [1..1] [const] the app its Images are booked on */
    char*              data;         /* [1..1] [owned] the bitstream: data_len bytes */
    size_t             data_len;
    WebPAnimDecoder*   anim;         /* [1..1] [owned] the frame walk */
    int                w, h;         /* the canvas size */
    int                frames;       /* 1 for a still */
    int                loops;        /* 0 = forever, 1 = once, N = N passes */
    bool               opaque;       /* a still with no alpha anywhere */
    bool               streaming;    /* the context walks the frames itself */
    int                cursor;       /* last frame delivered, -1 before the first */
    int                timestamp;    /* ms accumulated up to cursor */
    int                delay_ms;     /* how long the frame at cursor is held */
    Image              frame0;       /* [owned] the first frame, kept for the loop */
} WebpCtx;

static const char* webp_status_text(VP8StatusCode st)
{
    switch (st) {
        case VP8_STATUS_NOT_ENOUGH_DATA:     return "the bitstream is truncated";
        case VP8_STATUS_BITSTREAM_ERROR:     return "the bitstream is malformed";
        case VP8_STATUS_UNSUPPORTED_FEATURE: return "the bitstream uses a feature libwebp does not support";
        case VP8_STATUS_INVALID_PARAM:       return "the bitstream is invalid";
        case VP8_STATUS_OUT_OF_MEMORY:       return "libwebp ran out of memory";
        default:                             return "the bitstream is invalid";
    }
}

static void webp_release(WebpCtx* c)
{
    app_assert(c != NULL);
    if (c->anim) WebPAnimDecoderDelete(c->anim);
    source_close(&c->src);
    image_fini(&c->frame0);
    free(c->data);
    free(c);
}

/* The whole file into c->data. 1: read; 0: failed (reason in the last-error
   slot); -1: cancelled. */
static int webp_read_all(WebpCtx* c, CancelCheckFn cancel, void* cancel_cookie)
{
    Buf    bit;
    buf_init(&bit);

    unsigned char block[WEBP_READ_BLOCK];
    size_t  got;
    size_t  total = 0;

    while ((got = source_read(&c->src, block, sizeof block)) > 0) {
        if (cancel && cancel(cancel_cookie)) { buf_free(&bit); return -1; }
        if (!buf_reserve(&bit, total + got)) {
            buf_free(&bit);
            util_set_error("the WebP file is too large to hold in memory");
            return 0;
        }
        buf_append(&bit, block, got);
        total += got;
    }

    if (total == 0) {
        buf_free(&bit);
        util_set_error("the WebP file is empty");
        return 0;
    }

    c->data     = buf_take(&bit);     /* the buffer itself; total bytes of it are the bitstream */
    c->data_len = total;
    return 1;
}

/* Decode the frame at the walk's cursor into `into`, moving the cursor.
   1: delivered; 0: exhausted; -1: failed (reason in the last-error slot). */
static int webp_fetch(WebpCtx* c, Image* into)
{
    uint8_t* canvas;
    int      timestamp;

    if (!WebPAnimDecoderGetNext(c->anim, &canvas, &timestamp)) return 0;

    if (!image_reuse(into, c->w, c->h, c->opaque ? ALPHA_NO : ALPHA_UNKNOWN)) {
        util_set_error("out of memory for a WebP frame");
        return -1;
    }
    memcpy(into->bgra, canvas, (size_t)c->w * (size_t)c->h * 4);

    c->delay_ms  = timestamp - c->timestamp;
    c->timestamp = timestamp;
    ++c->cursor;
    return 1;
}

/* Start the walk over: the canvas is cleared by the decoder's own key-frame
   handling. */
static void webp_rewind(WebpCtx* c)
{
    WebPAnimDecoderReset(c->anim);
    c->cursor    = -1;
    c->timestamp = 0;
    c->delay_ms  = 0;
}

/* ---------------------------------------------------------------- entry points */

LoadStatus dec_webp_open(ByteSource* src, const LoaderOptions* opts,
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

    WebpCtx* c = (WebpCtx*)heap_alloc_zero(sizeof(WebpCtx));
    if (!c) {
        util_set_error("out of memory for the libwebp context");
        return LOAD_ERROR;
    }
    c->src       = *src;
    c->app       = opts ? opts->app : NULL;
    c->streaming = opts ? opts->stream_frames : true;
    c->cursor    = -1;
    image_init(&c->frame0, c->app);

    int st = webp_read_all(c, cancel, cancel_cookie);
    if (st == -1) { webp_release(c); return LOAD_CANCELLED; }
    if (st == 0)  { webp_release(c); return LOAD_ERROR; }

    WebPBitstreamFeatures features;
    VP8StatusCode status = WebPGetFeatures((const uint8_t*)c->data, c->data_len, &features);
    if (status != VP8_STATUS_OK) {
        util_set_error("libwebp could not read the WebP header: %s",
                       webp_status_text(status));
        webp_release(c);
        return LOAD_ERROR;
    }

    WebPAnimDecoderOptions options;
    if (!WebPAnimDecoderOptionsInit(&options)) {
        util_set_error("libwebp could not set up the animation decoder");
        webp_release(c);
        return LOAD_ERROR;
    }
    options.color_mode  = MODE_BGRA;
    options.use_threads = 0;

    WebPData bit;
    bit.bytes = (const uint8_t*)c->data;
    bit.size  = c->data_len;

    c->anim = WebPAnimDecoderNew(&bit, &options);
    if (!c->anim) {
        util_set_error("libwebp could not decode the WebP bitstream");
        webp_release(c);
        return LOAD_ERROR;
    }

    WebPAnimInfo anim;
    WebPAnimDecoderGetInfo(c->anim, &anim);
    c->w     = (int)anim.canvas_width;
    c->h     = (int)anim.canvas_height;
    c->frames = (int)anim.frame_count;
    c->loops  = (int)anim.loop_count;

    if (c->w <= 0 || c->h <= 0 || c->frames <= 0) {
        util_set_error("libwebp read the WebP image as %dx%d with %d frames",
                       c->w, c->h, c->frames);
        webp_release(c);
        return LOAD_ERROR;
    }

    /* A still whose bitstream carries no alpha is opaque: the canvas is the
       image. An animation's canvas can hold pixels no frame ever paints. */
    c->opaque = (c->frames == 1 && !features.has_alpha);

    info->width   = c->w;
    info->height  = c->h;
    info->frames  = c->frames;
    info->loops   = c->loops;
    info->can_seek = true;    /* the frames are addressed from the held bitstream */

    *ctx = (LoaderCtx*)c;
    return LOAD_OK;
}

LoadStatus dec_webp_first(LoaderCtx* ctx_, Image* out, bool last_call, FrameInfo* info,
                          CancelCheckFn cancel, void* cancel_cookie)
{
    WebpCtx* c = (WebpCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(c->anim != NULL);
    app_assert(out != NULL);

    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    webp_rewind(c);

    int st = webp_fetch(c, &c->frame0);
    if (st == -1) return LOAD_ERROR;
    if (st == 0) {
        util_set_error("libwebp produced no frame");
        return LOAD_ERROR;
    }

    if (!loader_hand_over_frame(out, &c->frame0, last_call, c->streaming)) {
        util_set_error("out of memory for the first frame");
        return LOAD_ERROR;
    }
    if (info) {
        info->index    = 0;
        info->delay_ms = c->delay_ms;
    }
    return LOAD_OK;
}

LoadStatus dec_webp_next(LoaderCtx* ctx_, Image* inout, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie)
{
    WebpCtx* c = (WebpCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(c->anim != NULL);
    app_assert(inout != NULL);

    if (c->cursor + 1 >= c->frames) return LOAD_END;
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    int st = webp_fetch(c, inout);
    if (st == 0) return LOAD_END;
    if (st == -1) return LOAD_ERROR;

    if (info) {
        info->index    = c->cursor;
        info->delay_ms = c->delay_ms;
    }
    return LOAD_OK;
}

LoadStatus dec_webp_seek(LoaderCtx* ctx_, int frame_index, Image* out, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie)
{
    WebpCtx* c = (WebpCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(c->anim != NULL);
    app_assert(out != NULL);

    if (frame_index < 0 || frame_index >= c->frames) {
        util_set_error("frame %d is outside the %d frames", frame_index, c->frames);
        return LOAD_ERROR;
    }
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    /* The walk only moves forward, so an index at or behind the cursor starts
       it over and runs up to the frame asked for. */
    if (frame_index <= c->cursor) webp_rewind(c);

    while (c->cursor < frame_index) {
        if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;
        int st = webp_fetch(c, out);
        if (st == -1) return LOAD_ERROR;
        if (st == 0) {
            util_set_error("libwebp ran out of frames before frame %d", frame_index);
            return LOAD_ERROR;
        }
    }
    if (info) {
        info->index    = c->cursor;
        info->delay_ms = c->delay_ms;
    }
    return LOAD_OK;
}

void dec_webp_close(LoaderCtx* ctx_)
{
    webp_release((WebpCtx*)ctx_);
}
