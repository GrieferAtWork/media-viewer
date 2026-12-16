#include "../definc.h"

#include "dec_jxl.h"

#include <string.h>

/* libjxl.lib is linked statically, so JXL_EXPORT is a plain declaration. */
#include "../../external/libjxl/include/jxl/decode.h"

/* The vendored libjxl keeps the message of every error it reports in a
   per-thread slot instead of writing it to standard error
   (src\external\libjxl\src\lib\jxl\base\status.h). */
extern const char* JxlLastDebugMessage(void);
extern void JxlClearDebugMessage(void);

#include "../util.h"
#include "../image.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   libjxl (JPEG XL): the codestream - bare or inside a container - is fed to the
   decoder in JXL_READ_BLOCK blocks as the byte source yields them, so a large
   file is never held in memory whole. libjxl coalesces layers and disposal, so
   every JXL_DEC_FULL_IMAGE is a complete frame; it arrives as 8-bit RGBA and
   becomes a BGRA raster. A decoder event, and the input block that feeds it, is
   the unit of work the cancel predicate is consulted at. doc/decoders.md.
   -------------------------------------------------------------------------- */

#define JXL_READ_BLOCK 4096

/* What one turn of the decoder produced. */
typedef enum JxlStep {
    JXL_STEP_CANCELLED  = -2,  /* the cancel predicate fired */
    JXL_STEP_ERROR      = -1,  /* the walk failed; reason in the last-error slot */
    JXL_STEP_END        = 0,   /* the codestream is walked to the end */
    JXL_STEP_FRAME      = 1,   /* a frame landed in `into` */
    JXL_STEP_INFO       = 2,   /* the basic info is known */
    JXL_STEP_PREVIEW    = 3,   /* the preview frame landed in `into` */
    JXL_STEP_FRAME_HDR  = 4,   /* a frame header is read; its pixels come next */
} JxlStep;

typedef struct JxlCtx {
    ByteSource   src;             /* [owned] the handle the probe opened */
    Application* app;             /* [1..1] [const] the app its Images are booked on */
    JxlDecoder*  dec;             /* [1..1] [owned] the frame walk */
    unsigned char block[JXL_READ_BLOCK];
    size_t       left;            /* [0..JXL_READ_BLOCK] bytes of `block` fed to the
                                   decoder and not yet consumed */
    bool         eof;             /* the byte source has no more bytes */
    bool         input_pending;   /* bytes in `block` are inside the decoder, not
                                   released yet */
    bool         input_closed;    /* JxlDecoderCloseInput was called */
    bool         finished;        /* JXL_DEC_SUCCESS: the codestream is walked */
    bool         header_read;     /* JXL_DEC_BASIC_INFO was seen */
    int          w, h;            /* the image size */
    int          frames;          /* 1 for a still, 0 while an animation is walked */
    int          loops;           /* 0 = forever, 1 = once, N = N passes */
    bool         opaque;          /* the codestream carries no alpha channel */
    bool         animated;        /* the codestream carries animation frames */
    bool         have_preview;    /* the codestream carries a preview frame */
    int          preview_w, preview_h;
    bool         sequential;      /* the handle cannot be re-wound */
    bool         streaming;       /* the context walks the frames itself */
    int          cursor;          /* last frame delivered, -1 before the first */
    int          delay_ms;        /* how long the frame at cursor is held */
    unsigned char* out;           /* [0..1] [owned] the RGBA buffer the decoder is
                                   filling; NULL between frames */
    size_t       out_size;        /* [valid_if(out)] bytes of `out` */
    Image        frame0;          /* [owned] the first frame, kept for looping */
    CancelCheckFn cancel;         /* [0..1] the predicate of the call in progress */
    void*        cancel_cookie;   /* [0..1] handed to it */
} JxlCtx;

/* The reason libjxl gave for the call that just failed, or NULL when it gave
   none. The slot is emptied before every call that can fail.
   A message reads "<file>:<line>: <text>". When the part ahead of the first
   space carries a path, the pointer skips the directories: it starts at the
   file's basename and keeps everything after it. */
static const char* jxl_reason(void)
{
    const char* msg = JxlLastDebugMessage();
    if (!msg || !*msg) return NULL;

    const char* space = strchr(msg, ' ');
    if (!space) return msg;

    const char* sep = NULL;
    for (const char* p = msg; p < space; ++p) {
        if (*p == '\\' || *p == '/') { sep = p; break; }
    }
    if (!sep) return msg;

    const char* start = (msg[1] == ':') ? msg + 2 : msg;   /* past the drive letter */
    const char* end   = strchr(start, ':');
    if (!end || end > space) return msg;

    const char* name = start;
    for (const char* p = start; p < end; ++p) {
        if (*p == '\\' || *p == '/') name = p + 1;
    }
    return name;
}

/* util_set_error for a libjxl failure: `what` plus libjxl's own message. */
static void jxl_report(const char* what)
{
    const char* why = jxl_reason();
    if (why) util_set_error("%s: %s", what, why);
    else     util_set_error("%s", what);
}

static void jxl_release(JxlCtx* c)
{
    app_assert(c != NULL);
    if (c->out) free(c->out);
    if (c->dec) JxlDecoderDestroy(c->dec);
    source_close(&c->src);
    image_fini(&c->frame0);
    free(c);
}

/* A decoder ready to walk the codestream from its start. 1: ready; 0: failed
   (reason in the last-error slot); -1: cancelled. */
static int jxl_restart(JxlCtx* c)
{
    app_assert(c != NULL);

    if (c->cancel && c->cancel(c->cancel_cookie)) return -1;

    JxlClearDebugMessage();
    if (c->dec) { JxlDecoderDestroy(c->dec); c->dec = NULL; }

    if (!source_seek(&c->src, 0)) {
        util_set_error("the JPEG XL stream cannot be re-wound");
        return 0;
    }

    c->dec = JxlDecoderCreate(NULL);
    if (!c->dec) {
        jxl_report("libjxl could not create a decoder");
        return 0;
    }
    if (JxlDecoderSubscribeEvents(c->dec, JXL_DEC_BASIC_INFO | JXL_DEC_FRAME |
                                        JXL_DEC_FULL_IMAGE | JXL_DEC_PREVIEW_IMAGE) !=
        JXL_DEC_SUCCESS) {
        jxl_report("libjxl does not support the decoder events");
        return 0;
    }

    c->left         = 0;
    c->eof          = false;
    c->input_pending = false;
    c->input_closed = false;
    c->finished     = false;
    c->header_read  = false;
    c->cursor       = -1;
    c->delay_ms     = 0;
    return 1;
}

/* How long the frame the decoder just reported is held on screen. */
static int jxl_frame_delay(JxlCtx* c)
{
    JxlFrameHeader header;
    if (JxlDecoderGetFrameHeader(c->dec, &header) != JXL_DEC_SUCCESS) {
        return FRAME_DELAY_FOREVER;
    }
    if (header.duration == 0) return FRAME_DELAY_FOREVER;

    JxlBasicInfo basic;
    if (JxlDecoderGetBasicInfo(c->dec, &basic) != JXL_DEC_SUCCESS) return FRAME_DELAY_FOREVER;
    if (basic.animation.tps_numerator == 0) return FRAME_DELAY_FOREVER;

    /* duration ticks at tps_numerator/tps_denominator ticks per second. */
    long long ms = (long long)header.duration * 1000 *
                   (long long)basic.animation.tps_denominator /
                   (long long)basic.animation.tps_numerator;
    return ms > 0 ? (int)ms : FRAME_DELAY_FOREVER;
}

/* One turn of the decoder: feed input, take the event it reports. */
static JxlStep jxl_step(JxlCtx* c, Image* into)
{
    app_assert(c != NULL);
    app_assert(c->dec != NULL);
    app_assert(into != NULL);

    for (;;) {
        if (c->cancel && c->cancel(c->cancel_cookie)) return JXL_STEP_CANCELLED;

        if (c->left > 0 && !c->input_pending) {
            JxlDecoderSetInput(c->dec, c->block, c->left);
            c->input_pending = true;
        }
        if (c->eof && !c->input_closed) {
            JxlDecoderCloseInput(c->dec);
            c->input_closed = true;
        }

        JxlClearDebugMessage();
        JxlDecoderStatus st = JxlDecoderProcessInput(c->dec);

        if (st == JXL_DEC_NEED_MORE_INPUT) {
            size_t remaining = JxlDecoderReleaseInput(c->dec);
            c->input_pending = false;
            if (remaining > 0) {
                memmove(c->block, c->block + (c->left - remaining), remaining);
            }
            c->left = remaining;

            if (c->input_closed) {
                util_set_error("the JPEG XL codestream is truncated");
                return JXL_STEP_ERROR;
            }
            if (c->eof) continue;   /* the top of the loop closes the input */

            size_t got = source_read(&c->src, c->block + c->left,
                                    sizeof(c->block) - c->left);
            if (got == 0) c->eof = true;
            else c->left += got;
            continue;
        }

        if (st == JXL_DEC_ERROR) {
            jxl_report("libjxl could not read the JPEG XL codestream");
            return JXL_STEP_ERROR;
        }

        if (st == JXL_DEC_BASIC_INFO) {
            JxlBasicInfo basic;
            if (JxlDecoderGetBasicInfo(c->dec, &basic) != JXL_DEC_SUCCESS) {
                jxl_report("libjxl could not read the JPEG XL basic info");
                return JXL_STEP_ERROR;
            }
            if (basic.xsize == 0 || basic.ysize == 0 ||
                (size_t)basic.xsize > SIZE_MAX / (size_t)basic.ysize / 4) {
                util_set_error("libjxl read the JPEG XL image as %ux%u",
                               basic.xsize, basic.ysize);
                return JXL_STEP_ERROR;
            }
            c->w          = (int)basic.xsize;
            c->h          = (int)basic.ysize;
            c->opaque     = (basic.alpha_bits == 0);
            c->animated   = (basic.have_animation != 0);
            c->frames     = c->animated ? 0 : 1;
            c->loops      = c->animated ? (int)basic.animation.num_loops : 1;
            c->have_preview = (basic.have_preview != 0);
            c->preview_w  = (int)basic.preview.xsize;
            c->preview_h  = (int)basic.preview.ysize;
            c->header_read = true;
            return JXL_STEP_INFO;
        }

        if (st == JXL_DEC_FRAME) {
            c->delay_ms = jxl_frame_delay(c);
            return JXL_STEP_FRAME_HDR;   /* the pixels of this frame come next */
        }

        if (st == JXL_DEC_NEED_PREVIEW_OUT_BUFFER) {
            JxlPixelFormat fmt;
            fmt.num_channels = 4;
            fmt.data_type    = JXL_TYPE_UINT8;
            fmt.endianness   = JXL_NATIVE_ENDIAN;
            fmt.align        = 0;

            size_t size = 0;
            JxlClearDebugMessage();
            if (JxlDecoderPreviewOutBufferSize(c->dec, &fmt, &size) != JXL_DEC_SUCCESS) {
                jxl_report("libjxl could not tell the size of the JPEG XL preview");
                return JXL_STEP_ERROR;
            }
            unsigned char* rgba = (unsigned char*)heap_alloc(size);
            if (!rgba) {
                util_set_error("out of memory for the JPEG XL preview %dx%d",
                               c->preview_w, c->preview_h);
                return JXL_STEP_ERROR;
            }
            JxlClearDebugMessage();
            if (JxlDecoderSetPreviewOutBuffer(c->dec, &fmt, rgba, size) != JXL_DEC_SUCCESS) {
                jxl_report("libjxl could not take the JPEG XL preview buffer");
                free(rgba);
                return JXL_STEP_ERROR;
            }
            if (c->out) free(c->out);
            c->out      = rgba;
            c->out_size = size;
            continue;
        }

        if (st == JXL_DEC_PREVIEW_IMAGE) {
            if (!c->out) {
                util_set_error("libjxl decoded a JPEG XL preview with no output buffer");
                return JXL_STEP_ERROR;
            }
            pixels_to_bgra(c->out, c->out_size / 4);
            unsigned char* bgra = c->out;
            c->out      = NULL;
            c->out_size = 0;

            if (!image_set(into, c->preview_w, c->preview_h, bgra, ALPHA_UNKNOWN)) {
                util_set_error("out of memory for the JPEG XL preview %dx%d",
                               c->preview_w, c->preview_h);
                return JXL_STEP_ERROR;
            }
            return JXL_STEP_PREVIEW;
        }

        if (st == JXL_DEC_NEED_IMAGE_OUT_BUFFER) {
            JxlPixelFormat fmt;
            fmt.num_channels = 4;
            fmt.data_type    = JXL_TYPE_UINT8;
            fmt.endianness   = JXL_NATIVE_ENDIAN;
            fmt.align        = 0;

            size_t size = 0;
            JxlClearDebugMessage();
            if (JxlDecoderImageOutBufferSize(c->dec, &fmt, &size) != JXL_DEC_SUCCESS) {
                jxl_report("libjxl could not tell the size of the JPEG XL frame");
                return JXL_STEP_ERROR;
            }
            unsigned char* rgba = (unsigned char*)heap_alloc(size);
            if (!rgba) {
                util_set_error("out of memory for a JPEG XL frame %dx%d", c->w, c->h);
                return JXL_STEP_ERROR;
            }
            JxlClearDebugMessage();
            if (JxlDecoderSetImageOutBuffer(c->dec, &fmt, rgba, size) != JXL_DEC_SUCCESS) {
                jxl_report("libjxl could not take the JPEG XL frame buffer");
                free(rgba);
                return JXL_STEP_ERROR;
            }
            if (c->out) free(c->out);
            c->out      = rgba;
            c->out_size = size;
            continue;
        }

        if (st == JXL_DEC_FULL_IMAGE) {
            if (!c->out) {
                util_set_error("libjxl decoded a JPEG XL frame with no output buffer");
                return JXL_STEP_ERROR;
            }
            pixels_to_bgra(c->out, c->out_size / 4);
            unsigned char* bgra = c->out;
            c->out      = NULL;
            c->out_size = 0;

            if (!image_set(into, c->w, c->h, bgra,
                           c->opaque ? ALPHA_NO : ALPHA_UNKNOWN)) {
                util_set_error("out of memory for a JPEG XL frame %dx%d", c->w, c->h);
                return JXL_STEP_ERROR;
            }
            ++c->cursor;
            return JXL_STEP_FRAME;
        }

        if (st == JXL_DEC_SUCCESS) {
            c->finished = true;
            return JXL_STEP_END;
        }

        jxl_report("libjxl reported an unexpected decoder state");
        return JXL_STEP_ERROR;
    }
}

/* Feed the decoder until a frame lands in `into` or the codestream ends. The
   basic info, a frame header and the preview are steps on the way. */
static JxlStep jxl_fetch_frame(JxlCtx* c, Image* into)
{
    for (;;) {
        JxlStep st = jxl_step(c, into);
        if (st != JXL_STEP_INFO && st != JXL_STEP_PREVIEW &&
            st != JXL_STEP_FRAME_HDR) return st;
    }
}

/* Walk up to the embedded preview, whose pixels land in `into`. `JXL_STEP_END`
   means the codestream ran out before a preview frame appeared. */
static JxlStep jxl_read_preview(JxlCtx* c, Image* into)
{
    if (!c->have_preview) return JXL_STEP_END;

    for (;;) {
        JxlStep st = jxl_step(c, into);
        if (st == JXL_STEP_FRAME_HDR) return JXL_STEP_END;  /* the first display
                                                            frame follows: there
                                                            is no preview */
        if (st != JXL_STEP_INFO) return st;
    }
}

/* ---------------------------------------------------------------- entry points */

LoadStatus dec_jxl_open(ByteSource* src, const LoaderOptions* opts,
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

    JxlCtx* c = (JxlCtx*)heap_alloc_zero(sizeof(JxlCtx));
    if (!c) {
        util_set_error("out of memory for the JPEG XL context");
        return LOAD_ERROR;
    }
    c->src           = *src;
    c->app           = opts ? opts->app : NULL;
    c->sequential    = !src->seekable;
    c->streaming     = (opts ? opts->stream_frames : true) && !c->sequential;
    c->cursor        = -1;
    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;
    image_init(&c->frame0, c->app);

    int st = jxl_restart(c);
    if (st == -1) { jxl_release(c); return LOAD_CANCELLED; }
    if (st == 0)  { jxl_release(c); return LOAD_ERROR; }

    /* The geometry is known once the basic info arrives; no pixel is decoded
       during open. */
    JxlStep step = jxl_step(c, &c->frame0);
    if (step == JXL_STEP_CANCELLED) { jxl_release(c); return LOAD_CANCELLED; }
    if (step != JXL_STEP_INFO)      { jxl_release(c); return LOAD_ERROR; }

    info->width    = c->w;
    info->height   = c->h;
    info->frames   = c->frames;
    info->loops    = c->loops;
    info->can_seek = !c->sequential;

    *ctx = (LoaderCtx*)c;
    return LOAD_OK;
}

LoadStatus dec_jxl_load(LoaderCtx* ctx_, ThumbnailSinkFn sink, void* sink_cookie,
                        CancelCheckFn cancel, void* cancel_cookie)
{
    JxlCtx* c = (JxlCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(c->dec != NULL);

    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;

    /* A preview is a bonus: a codestream without one has no thumbnail to show.
       It is handed to the sink straight away and never kept in the context. */
    if (sink && c->have_preview) {
        Image thumb; image_init(&thumb, c->app);
        JxlStep st = jxl_read_preview(c, &thumb);
        if (st == JXL_STEP_PREVIEW) {
            sink(sink_cookie, &thumb);   /* the sink owns the buffer afterwards */
        } else {
            image_fini(&thumb);          /* nothing was handed over */
        }
        if (st == JXL_STEP_CANCELLED) return LOAD_CANCELLED;
        if (st == JXL_STEP_ERROR)     return LOAD_ERROR;
    }
    return LOAD_OK;
}

LoadStatus dec_jxl_first(LoaderCtx* ctx_, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie)
{
    JxlCtx* c = (JxlCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(c->dec != NULL);
    app_assert(out != NULL);

    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;

    /* A re-windable handle starts the walk over; a one-pass handle keeps
       walking, so its first frame is the one already reached. */
    if (!c->sequential && c->cursor >= 0) {
        int st = jxl_restart(c);
        if (st == -1) return LOAD_CANCELLED;
        if (st == 0)  return LOAD_ERROR;
    }

    JxlStep st = jxl_fetch_frame(c, &c->frame0);
    if (st == JXL_STEP_CANCELLED) return LOAD_CANCELLED;
    if (st != JXL_STEP_FRAME) {
        jxl_report("libjxl produced no JPEG XL frame");
        return LOAD_ERROR;
    }

    if (!loader_hand_over_frame(out, &c->frame0, last_call, c->streaming)) {
        util_set_error("out of memory for the first JPEG XL frame");
        return LOAD_ERROR;
    }
    if (info) {
        info->index    = 0;
        info->delay_ms = c->delay_ms;
    }
    return LOAD_OK;
}

LoadStatus dec_jxl_next(LoaderCtx* ctx_, Image* inout, FrameInfo* info,
                        CancelCheckFn cancel, void* cancel_cookie)
{
    JxlCtx* c = (JxlCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(c->dec != NULL);
    app_assert(inout != NULL);

    if (c->finished || !c->animated) return LOAD_END;

    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;

    JxlStep st = jxl_fetch_frame(c, inout);
    if (st == JXL_STEP_CANCELLED) return LOAD_CANCELLED;
    if (st == JXL_STEP_END)       return LOAD_END;
    if (st == JXL_STEP_ERROR)     return LOAD_ERROR;

    if (info) {
        info->index    = c->cursor;
        info->delay_ms = c->delay_ms;
    }
    return LOAD_OK;
}

LoadStatus dec_jxl_seek(LoaderCtx* ctx_, int frame_index, Image* out, FrameInfo* info,
                        CancelCheckFn cancel, void* cancel_cookie)
{
    JxlCtx* c = (JxlCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(c->dec != NULL);
    app_assert(out != NULL);

    if (c->sequential) {
        util_set_error("the frames of a JPEG XL animation read from a one-pass "
                       "stream cannot be addressed by index");
        return LOAD_ERROR;
    }
    if (frame_index < 0 || (c->frames > 0 && frame_index >= c->frames)) {
        util_set_error("frame %d is outside the %d frames", frame_index, c->frames);
        return LOAD_ERROR;
    }
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;

    /* The walk only moves forward, so an index at or behind the cursor starts
       it over and runs up to the frame asked for. */
    if (frame_index <= c->cursor) {
        int st = jxl_restart(c);
        if (st == -1) return LOAD_CANCELLED;
        if (st == 0)  return LOAD_ERROR;
    }

    while (c->cursor < frame_index) {
        if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;
        JxlStep st = jxl_fetch_frame(c, out);
        if (st == JXL_STEP_CANCELLED) return LOAD_CANCELLED;
        if (st == JXL_STEP_ERROR) return LOAD_ERROR;
        if (st == JXL_STEP_END) {
            util_set_error("libjxl ran out of frames before frame %d", frame_index);
            return LOAD_ERROR;
        }
    }
    if (info) {
        info->index    = c->cursor;
        info->delay_ms = c->delay_ms;
    }
    return LOAD_OK;
}

void dec_jxl_close(LoaderCtx* ctx_)
{
    jxl_release((JxlCtx*)ctx_);
}
