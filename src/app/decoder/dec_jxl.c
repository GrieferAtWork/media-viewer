#include "../definc.h"

#include "dec_jxl.h"

#include <string.h>

/* libjxl.lib is linked statically, so JXL_EXPORT is a plain declaration. */
#include "../../external/libjxl/include/jxl/decode.h"

/* The vendored libjxl keeps the message of every error it reports in a
 * per-thread slot instead of writing it to standard error
 * (src\external\libjxl\src\lib\jxl\base\status.h). */
extern const char* JxlLastDebugMessage(void);
extern void JxlClearDebugMessage(void);

#include "../util.h"
#include "../image.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
 * libjxl (JPEG XL): the codestream - bare or inside a container - is fed to the
 * decoder in JXL_READ_BLOCK blocks as the byte source yields them, so a large
 * file is never held in memory whole. Coalescing is off, so every
 * JXL_DEC_FULL_IMAGE is one codestream frame - a layer - taken uncoalesced, as
 * 8-bit RGBA, converted to BGRA and blended onto the handler's own canvas with
 * the visibility the caller asked for. A decoder event, and the input block that
 * feeds it, is the unit of work the cancel predicate is consulted at.
 * doc/decoders/jxl.md.
 * -------------------------------------------------------------------------- */

#define JXL_READ_BLOCK 4096

/* One codestream frame taken uncoalesced: a layer of the picture. */
typedef struct JxlLayer {
    char* name;    /* [0..1] [owned] the name the codestream gives the frame, NULL when it has none */
    bool  painted; /* the visibility this walk composited the layer with */
} JxlLayer;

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
    size_t       left;            /* [0..JXL_READ_BLOCK] bytes of `block` fed to the decoder and not yet consumed */
    bool         eof;             /* the byte source has no more bytes */
    bool         input_pending;   /* bytes in `block` are inside the decoder, not released yet */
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
    unsigned char* out;           /* [0..1] [owned] the RGBA buffer the decoder is filling; NULL between frames */
    size_t       out_size;        /* [valid_if(out)] bytes of `out` */
    Image        frame0;          /* [owned] the first frame, kept for looping */
    pixel_bgra*  canvas;          /* [0..1] [owned] w*h composite of the frames walked so far */
    JxlFrameHeader header;        /* [valid_if(header_seen)] the frame whose pixels come next */
    bool         header_seen;     /* the frame header of the frame being decoded is in `header` */
    JxlLayer*    layers;          /* [0..1] [owned] [0..layer_count] the frames walked, in file order */
    int          layer_count;     /* entries of `layers` */
    int          layer_capacity;  /* slots allocated in `layers` */
    const LayerState* want;       /* [0..1] [valid_if(want_count > 0)] the visibility the call in progress asks for */
    int          want_count;      /* entries of `want`; layers past it keep the visibility the file gives */
    bool         has_alpha;       /* the codestream carries an alpha component */
    CancelCheckFn cancel;         /* [0..1] the predicate of the call in progress */
    void*        cancel_cookie;   /* [0..1] handed to it */
} JxlCtx;

/* The reason libjxl gave for the call that just failed, or NULL when it gave
 * none. The slot is emptied before every call that can fail.
 * A message reads "<file>:<line>: <text>". When the part ahead of the first
 * space carries a path, the pointer skips the directories: it starts at the
 * file's basename and keeps everything after it. */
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
    if (c->canvas) free(c->canvas);
    if (c->layers) {
        for (int i = 0; i < c->layer_count; ++i) free(c->layers[i].name);
        free(c->layers);
    }
    if (c->dec) JxlDecoderDestroy(c->dec);
    source_close(&c->src);
    image_fini(&c->frame0);
    free(c);
    JxlClearDebugMessage();
}

/* ------------------------------------------------------------ the layer canvas */

/* The composite buffer, allocated once for the image's size. A walk of the
 * codestream starts clean; each frame blends onto what the frames before it left. */
static bool jxl_canvas_prepare(JxlCtx* c)
{
    app_assert(c != NULL);

    if (c->canvas) return true;

    size_t count = (size_t)c->w * (size_t)c->h;
    c->canvas = (pixel_bgra*)calloc(count, sizeof(pixel_bgra));
    if (!c->canvas) {
        util_set_error("out of memory for the JPEG XL composite %dx%d", c->w, c->h);
        return false;
    }
    return true;
}

/* A layer's visibility: the request where it reaches, the file's own elsewhere. */
static bool jxl_layer_visible(const JxlCtx* c, int index)
{
    if (c->want && index < c->want_count) return c->want[index].visible;
    return true;   /* the codestream paints every frame it carries */
}

static int clamp_255(double v)
{
    if (v < 0) v = 0;
    if (v > 255) v = 255;
    return (int)(v + 0.5);
}

/* One pixel of a layer blended onto the canvas. `a` is the layer's own alpha. */
static void jxl_blend_pixel(pixel_bgra* dst, pixel_bgra src, JxlBlendMode mode, bool has_alpha)
{
    double a = has_alpha ? pixel_bgra_geta(src) / 255.0 : 1.0;

    switch (mode) {
        case JXL_BLEND_ADD:
            *dst = pixel_bgra_of(clamp_255(pixel_bgra_getb(*dst) + pixel_bgra_getb(src)),
                                 clamp_255(pixel_bgra_getg(*dst) + pixel_bgra_getg(src)),
                                 clamp_255(pixel_bgra_getr(*dst) + pixel_bgra_getr(src)),
                                 clamp_255(pixel_bgra_geta(*dst) + pixel_bgra_geta(src)));
            break;

        case JXL_BLEND_BLEND:
            if (!has_alpha) { *dst = src; break; }
            *dst = pixel_bgra_of(
                clamp_255(pixel_bgra_getb(*dst) * (1 - a) + pixel_bgra_getb(src) * a),
                clamp_255(pixel_bgra_getg(*dst) * (1 - a) + pixel_bgra_getg(src) * a),
                clamp_255(pixel_bgra_getr(*dst) * (1 - a) + pixel_bgra_getr(src) * a),
                clamp_255(pixel_bgra_geta(*dst) + pixel_bgra_geta(src) -
                          pixel_bgra_geta(*dst) * pixel_bgra_geta(src) / 255.0));
            break;

        case JXL_BLEND_MULADD:
            if (!has_alpha) {
                *dst = pixel_bgra_of(clamp_255(pixel_bgra_getb(*dst) + pixel_bgra_getb(src)),
                                     clamp_255(pixel_bgra_getg(*dst) + pixel_bgra_getg(src)),
                                     clamp_255(pixel_bgra_getr(*dst) + pixel_bgra_getr(src)),
                                     clamp_255(pixel_bgra_geta(*dst) + pixel_bgra_geta(src)));
                break;
            }
            *dst = pixel_bgra_of(
                clamp_255(pixel_bgra_getb(*dst) * a + pixel_bgra_getb(src)),
                clamp_255(pixel_bgra_getg(*dst) * a + pixel_bgra_getg(src)),
                clamp_255(pixel_bgra_getr(*dst) * a + pixel_bgra_getr(src)),
                clamp_255(pixel_bgra_geta(*dst) * a + pixel_bgra_geta(src)));
            break;

        case JXL_BLEND_MUL:
            *dst = pixel_bgra_of(
                clamp_255(pixel_bgra_getb(*dst) * pixel_bgra_getb(src) / 255.0),
                clamp_255(pixel_bgra_getg(*dst) * pixel_bgra_getg(src) / 255.0),
                clamp_255(pixel_bgra_getr(*dst) * pixel_bgra_getr(src) / 255.0),
                clamp_255(pixel_bgra_geta(*dst) * pixel_bgra_geta(src) / 255.0));
            break;

        default:   /* JXL_BLEND_REPLACE */
            *dst = src;
            break;
    }
}

/* Blend one layer's pixels onto the canvas, inside the crop the frame gives it. */
static void jxl_paint_layer(JxlCtx* c, const pixel_bgra* px)
{
    app_assert(c != NULL);
    app_assert(px != NULL);

    const JxlLayerInfo* li = &c->header.layer_info;
    int x0 = li->have_crop ? (int)li->crop_x0 : 0;
    int y0 = li->have_crop ? (int)li->crop_y0 : 0;
    int fw = li->have_crop ? (int)li->xsize : c->w;
    int fh = li->have_crop ? (int)li->ysize : c->h;
    if (fw <= 0 || fh <= 0) return;

    int lo_x = x0 > 0 ? x0 : 0;
    int lo_y = y0 > 0 ? y0 : 0;
    int hi_x = x0 + fw < c->w ? x0 + fw : c->w;
    int hi_y = y0 + fh < c->h ? y0 + fh : c->h;
    if (lo_x >= hi_x || lo_y >= hi_y) return;

    JxlBlendMode mode = li->blend_info.blendmode;

    for (int y = lo_y; y < hi_y; ++y) {
        pixel_bgra* dst = c->canvas + (size_t)y * (size_t)c->w;
        const pixel_bgra* src = px + (size_t)(y - y0) * (size_t)fw;
        for (int x = lo_x; x < hi_x; ++x)
            jxl_blend_pixel(dst + x, src[x - x0], mode, c->has_alpha);
    }
}

/* A copy of the canvas lands in `into`. */
static bool jxl_canvas_into(JxlCtx* c, Image* into)
{
    app_assert(c != NULL);
    app_assert(into != NULL);
    app_assert(c->canvas != NULL);

    size_t count = (size_t)c->w * (size_t)c->h;
    pixel_bgra* copy = (pixel_bgra*)malloc(count * sizeof(pixel_bgra));
    if (!copy) {
        util_set_error("out of memory for a JPEG XL frame %dx%d", c->w, c->h);
        return false;
    }
    memcpy(copy, c->canvas, count * sizeof(pixel_bgra));
    return image_set(into, c->w, c->h, copy, c->opaque ? ALPHA_NO : ALPHA_UNKNOWN);
}

/* The frame header just read: its name joins the layer list. */
static bool jxl_note_layer(JxlCtx* c)
{
    app_assert(c != NULL);

    if (c->layer_count == c->layer_capacity) {
        int bigger = c->layer_capacity ? c->layer_capacity * 2 : 4;
        JxlLayer* grown = (JxlLayer*)realloc(c->layers, (size_t)bigger * sizeof(JxlLayer));
        if (!grown) {
            util_set_error("out of memory for the layers of the JPEG XL codestream");
            return false;
        }
        c->layers        = grown;
        c->layer_capacity = bigger;
    }

    JxlLayer* L = &c->layers[c->layer_count];
    L->name    = NULL;
    L->painted = true;

    unsigned int name_len = c->header.name_length;
    if (name_len > 0) {
        char* name = (char*)malloc(name_len + 1);
        if (!name) {
            util_set_error("out of memory for the name of a JPEG XL layer");
            return false;
        }
        JxlClearDebugMessage();
        if (JxlDecoderGetFrameName(c->dec, name, name_len + 1) == JXL_DEC_SUCCESS) {
            name[name_len] = '\0';
            L->name = name;
        } else {
            free(name);
        }
    }

    ++c->layer_count;
    return true;
}

/* The layers walked so far, with the visibility this walk painted them with. A
 * codestream whose last frame is still ahead has more than one frame, so even
 * the first one is a layer; a single-frame codestream has none to report. */
static bool jxl_report_layers(const JxlCtx* c, FrameInfo* info)
{
    app_assert(c != NULL);
    app_assert(info != NULL);

    info->layers      = NULL;
    info->layer_count = 0;

    if (c->layer_count <= 0) return true;
    if (c->layer_count == 1 && c->header.is_last) return true;

    LayerState* out = (LayerState*)calloc((size_t)c->layer_count, sizeof(LayerState));
    if (!out) {
        util_set_error("out of memory for the %d JPEG XL layers", c->layer_count);
        return false;
    }

    for (int i = 0; i < c->layer_count; ++i) {
        out[i].visible      = c->layers[i].painted;
        out[i].file_visible = true;
        if (c->layers[i].name) out[i].name = heap_strdup(c->layers[i].name);
    }

    info->layers      = out;
    info->layer_count = c->layer_count;
    return true;
}

/* A decoder ready to walk the codestream from its start. 1: ready; 0: failed
 * (reason in the last-error slot); -1: cancelled. */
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
    /* Frames arrive uncoalesced: every one is a layer the handler composites
     * itself, so a visibility the caller asks for can leave a layer out. */
    if (JxlDecoderSetCoalescing(c->dec, JXL_FALSE) != JXL_DEC_SUCCESS) {
        jxl_report("libjxl cannot read the codestream uncoalesced");
        return 0;
    }

    c->left         = 0;
    c->eof          = false;
    c->input_pending = false;
    c->input_closed = false;
    c->finished     = false;
    c->header_read  = false;
    c->header_seen = false;
    DBG_memset(&c->header, sizeof c->header);
    c->cursor       = -1;
    c->delay_ms     = 0;
    for (int i = 0; i < c->layer_count; ++i) free(c->layers[i].name);
    c->layer_count  = 0;
    if (c->canvas)
        memset(c->canvas, 0, (size_t)c->w * (size_t)c->h * sizeof(pixel_bgra));
    return 1;
}

/* The frame header libjxl just reported: it joins the layer list. */
static bool jxl_note_frame(JxlCtx* c)
{
    app_assert(c != NULL);

    JxlClearDebugMessage();
    if (JxlDecoderGetFrameHeader(c->dec, &c->header) != JXL_DEC_SUCCESS) {
        jxl_report("libjxl could not read the JPEG XL frame header");
        return false;
    }
    c->header_seen = true;
    return jxl_note_layer(c);
}

/* How long the frame the decoder just reported is held on screen. */
static int jxl_frame_delay(JxlCtx* c)
{
    const JxlFrameHeader header = c->header;
    if (!c->header_seen || header.duration == 0) return FRAME_DELAY_FOREVER;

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
            c->has_alpha  = (basic.alpha_bits > 0);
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
            if (!jxl_note_frame(c)) return JXL_STEP_ERROR;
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
            unsigned char* rgba = (unsigned char*)malloc(size);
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
            pixels_to_bgra((pixel_bgra*)c->out, c->out_size / 4);
            pixel_bgra* bgra = (pixel_bgra*)c->out;
            c->out = NULL;
            DBG_memset(&c->out_size, sizeof c->out_size);

            if (!image_set(into, c->preview_w, c->preview_h, bgra, ALPHA_UNKNOWN))
                return JXL_STEP_ERROR;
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
            unsigned char* rgba = (unsigned char*)malloc(size);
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
            if (!c->header_seen || c->out_size % 4 != 0 || c->layer_count == 0) {
                util_set_error("libjxl read a JPEG XL frame of %zu bytes", c->out_size);
                return JXL_STEP_ERROR;
            }

            pixel_bgra* px = (pixel_bgra*)c->out;
            pixels_to_bgra(px, c->out_size / 4);

            if (!jxl_canvas_prepare(c)) {
                free(c->out);
                c->out = NULL;
                DBG_memset(&c->out_size, sizeof c->out_size);
                return JXL_STEP_ERROR;
            }

            int layer = c->layer_count - 1;
            c->layers[layer].painted = jxl_layer_visible(c, layer);
            if (c->layers[layer].painted) jxl_paint_layer(c, px);

            free(c->out);
            c->out = NULL;
            DBG_memset(&c->out_size, sizeof c->out_size);

            if (!jxl_canvas_into(c, into)) return JXL_STEP_ERROR;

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
 * basic info, a frame header and the preview are steps on the way. */
static JxlStep jxl_fetch_frame(JxlCtx* c, Image* into)
{
    for (;;) {
        JxlStep st = jxl_step(c, into);
        if (st != JXL_STEP_INFO && st != JXL_STEP_PREVIEW &&
            st != JXL_STEP_FRAME_HDR) return st;
    }
}

/* Walk up to the embedded preview, whose pixels land in `into`. `JXL_STEP_END`
 * means the codestream ran out before a preview frame appeared. */
static JxlStep jxl_read_preview(JxlCtx* c, Image* into)
{
    if (!c->have_preview) return JXL_STEP_END;

    for (;;) {
        JxlStep st = jxl_step(c, into);
        if (st == JXL_STEP_FRAME_HDR) return JXL_STEP_END;  /* the first display
                                                             * frame follows: there
                                                             * is no preview */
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

    JxlCtx* c = (JxlCtx*)calloc(1, sizeof(JxlCtx));
    if (!c) {
        util_set_error("out of memory for the JPEG XL context");
        return LOAD_ERROR;
    }
    source_move(&c->src, src);
    c->app           = opts ? opts->app : NULL;
    c->sequential    = !c->src.seekable;
    c->streaming     = (opts ? opts->stream_frames : true) && !c->sequential;
    c->cursor        = -1;
    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;
    image_init(&c->frame0, c->app);

    int st = jxl_restart(c);
    if (st == -1) { jxl_release(c); return LOAD_CANCELLED; }
    if (st == 0)  { jxl_release(c); return LOAD_ERROR; }

    /* The geometry is known once the basic info arrives; no pixel is decoded
     * during open. */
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
     * It is handed to the sink straight away and never kept in the context. */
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

    const LayerState* want       = info ? info->layers : NULL;
    int               want_count = info ? info->layer_count : 0;
    c->want      = want;
    c->want_count = want_count;

    /* A re-windable handle starts the walk over; a one-pass handle keeps
     * walking, so its first frame is the one already reached. */
    if (!c->sequential && c->cursor >= 0) {
        int st = jxl_restart(c);
        if (st == -1) return LOAD_CANCELLED;
        if (st == 0)  return LOAD_ERROR;
    }

    /* A still is the composite of every frame its codestream carries; an
     * animation hands over the first frame and the rest follow one by one. */
    for (;;) {
        JxlStep st = jxl_fetch_frame(c, &c->frame0);
        if (st == JXL_STEP_CANCELLED) return LOAD_CANCELLED;
        if (st == JXL_STEP_END)       break;
        if (st != JXL_STEP_FRAME) {
            jxl_report("libjxl produced no JPEG XL frame");
            return LOAD_ERROR;
        }
        if (c->animated) break;
    }

    if (!loader_hand_over_frame(out, &c->frame0, last_call, c->streaming)) {
        util_set_error("out of memory for the first JPEG XL frame");
        return LOAD_ERROR;
    }
    if (info) {
        info->index    = 0;
        info->delay_ms = c->delay_ms;
        if (!jxl_report_layers(c, info)) return LOAD_ERROR;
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
    c->want          = info ? info->layers : NULL;
    c->want_count    = info ? info->layer_count : 0;

    JxlStep st = jxl_fetch_frame(c, inout);
    if (st == JXL_STEP_CANCELLED) return LOAD_CANCELLED;
    if (st == JXL_STEP_END)       return LOAD_END;
    if (st == JXL_STEP_ERROR)     return LOAD_ERROR;

    if (info) {
        info->index    = c->cursor;
        info->delay_ms = c->delay_ms;
        if (!jxl_report_layers(c, info)) return LOAD_ERROR;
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
    c->want          = info ? info->layers : NULL;
    c->want_count    = info ? info->layer_count : 0;

    /* The walk only moves forward, so an index at or behind the cursor starts
     * it over and runs up to the frame asked for. */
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
        if (!jxl_report_layers(c, info)) return LOAD_ERROR;
    }
    return LOAD_OK;
}

void dec_jxl_close(LoaderCtx* ctx_)
{
    jxl_release((JxlCtx*)ctx_);
}
