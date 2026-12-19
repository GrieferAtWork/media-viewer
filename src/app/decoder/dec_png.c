#include "../definc.h"

#include "dec_png.h"

#include <setjmp.h>
#include <stdio.h>
#include <string.h>

#include "../../external/libpng/include/png.h"

#include "../util.h"
#include "../image.h"
#include "../pixel.h"    /* pixel_bgra */
#include "../mediatype.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   libpng, always delivering 8-bit BGRA: palette and grayscale expand to RGB,
   tRNS becomes a real alpha, 16-bit channels are scaled with rounding, so libpng
   rows are already 4 bytes per pixel and land straight in the BGRA buffer. APNG
   frames composite onto a canvas as their fcTL chunks say (blend "over", dispose
   before the next frame); reaching a frame means reading every earlier one, and a
   rewind clears the canvas. Each chunk read consults the cancel predicate, frames
   in PNG_ROW_BLOCK row blocks. Failures longjmp through png_jmpbuf; a cancelled
   read reports LOAD_CANCELLED. doc/decoders/png.md.
   -------------------------------------------------------------------------- */

#define PNG_ROW_BLOCK 32

typedef struct PngCtx {
    ByteSource    src;           /* [owned] the handle the probe opened */
    Application*  app;           /* [1..1] [const] the app its Images are booked on */
    bool          sequential;    /* the handle cannot be re-wound */
    png_structp   png;           /* [0..1] [owned] the live read structure */
    png_infop     info;          /* [0..1] owned by png */

    int           w, h;
    int           frames;          /* 1 for a still, the acTL count for an APNG */
    int           loops;           /* acTL num_plays: 0 = forever, 1 = once */
    int           first_visible;   /* 1 when frame 0 is a hidden background */
    int           cursor;          /* last frame painted, -1 before the first */
    int           delay_ms;        /* the fcTL delay of the frame at cursor */
    int           fx, fy, fw, fh;  /* the rectangle of the frame at cursor */
    int           dispose, blend;  /* its fcTL dispose and blend ops */
    bool          interlaced;      /* the file is Adam7 interlaced */
    bool          opaque_rows;     /* libpng pads the alpha byte: no alpha channel,
                                    no tRNS */
    bool          streaming;
    bool          stream_open;     /* the read structure sits in the frame data */

    CancelCheckFn cancel;          /* [0..1] the predicate of the call in progress */
    void*         cancel_cookie;   /* [0..1] handed to it */
    bool          cancelled;

    bool          header_pending;  /* true: the stream sits on IHDR, header not read */

    char*         message;         /* [0..1] [owned] libpng's own text */
    Image         frame0;          /* [owned] the first frame, kept for the loop */
    Image         canvas;          /* [owned] everything painted up to cursor */
    Image         scratch;         /* [owned] a frame smaller than the canvas */
    png_bytep*    rows;            /* [0..h] [owned] row table of the frame read */
    pixel_bgra*   restore;           /* [0..restore_cap] [owned] the canvas copy a
                                     dispose-previous frame restores from */
    size_t        restore_cap;       /* pixels in restore */
    bool          restore_valid;
} PngCtx;

static void png_fail(png_structp png, png_const_charp message)
{
    PngCtx* c = (PngCtx*)png_get_error_ptr(png);
    if (c) {
        /* A cancelled read leaves the stream mid-chunk: the next frame starts
           it over from the file's beginning. */
        if (c->cancelled) c->stream_open = false;
        error_set(&c->message, "%s", message);
    }
    longjmp(png_jmpbuf(png), 1);
}

static void png_warn(png_structp png, png_const_charp message)
{
    PngCtx* c = (PngCtx*)png_get_error_ptr(png);
    if (c && !c->message) error_set(&c->message, "%s", message);
    (void)png;
}

/* One chunk read: a unit of work. */
static void png_read_bytes(png_structp png, png_bytep out, png_size_t count)
{
    PngCtx* c = (PngCtx*)png_get_io_ptr(png);
    app_assert(c != NULL);
    if (c->cancelled) return;
    if (c->cancel && c->cancel(c->cancel_cookie)) {
        c->cancelled = true;
        png_error(png, "the PNG load was cancelled");
        return;
    }
    if (count && source_read(&c->src, out, count) != count)
        png_error(png, "Read Error");   /* libpng's own wording for a short read */
}

static void png_release(PngCtx* c)
{
    app_assert(c != NULL);
    if (c->png) png_destroy_read_struct(&c->png, &c->info, NULL);
    source_close(&c->src);
    image_fini(&c->frame0);
    image_fini(&c->canvas);
    image_fini(&c->scratch);
    free(c->rows);
    free(c->restore);
    free(c->message);
    free(c);
}

/* (Re)start the stream: drop any read structure, rewind the handle, attach the
   read function. A fresh stream sits on IHDR, so its header is still to read. */
static void png_stream_start(PngCtx* c)
{
    if (c->png) png_destroy_read_struct(&c->png, &c->info, NULL);
    source_seek(&c->src, 0);

    c->png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (!c->png) { c->info = NULL; return; }

    c->info = png_create_info_struct(c->png);
    if (!c->info) { png_destroy_read_struct(&c->png, &c->info, NULL); return; }

    png_set_error_fn(c->png, c, png_fail, png_warn);
    png_set_read_fn(c->png, c, png_read_bytes);
    c->header_pending = true;
}

/* Header geometry plus the transform declarations that make every row exactly
   four bytes. The caller guards this with setjmp on the read structure. */
static bool png_read_header(PngCtx* c, LoaderInfo* info)
{
    png_read_info(c->png, c->info);

    c->w = (int)png_get_image_width(c->png, c->info);
    c->h = (int)png_get_image_height(c->png, c->info);
    c->frames = 1;
    c->loops  = 1;

#ifdef PNG_APNG_SUPPORTED
    png_uint_32 num_frames = 1, num_plays = 1;
    if (png_get_acTL(c->png, c->info, &num_frames, &num_plays)) {
        c->frames = (int)num_frames;
        c->loops  = (int)num_plays;
    }
    /* A hidden frame 0 is background only: it is painted, never delivered. */
    if (c->frames > 1 && png_get_first_frame_is_hidden(c->png, c->info))
        c->first_visible = 1;
#endif

    if (c->w <= 0 || c->h <= 0) {
        util_set_error("libpng read the image as %dx%d", c->w, c->h);
        return false;
    }

    int color     = png_get_color_type(c->png, c->info);
    int bit_depth = png_get_bit_depth(c->png, c->info);
    bool has_alpha = (color & PNG_COLOR_MASK_ALPHA) != 0;

    if (color == PNG_COLOR_TYPE_PALETTE)
        png_set_palette_to_rgb(c->png);

    if (color == PNG_COLOR_TYPE_GRAY && bit_depth < 8)
        png_set_expand_gray_1_2_4_to_8(c->png);

    if (png_get_valid(c->png, c->info, PNG_INFO_tRNS)) {
        png_set_tRNS_to_alpha(c->png);
        has_alpha = true;
    }

    if (bit_depth == 16) png_set_scale_16(c->png);   /* rounds, unlike strip_16 */
    png_set_gray_to_rgb(c->png);

    if (!has_alpha)
        png_set_add_alpha(c->png, 0xFF, PNG_FILLER_AFTER);

    c->opaque_rows = !has_alpha;

    png_set_bgr(c->png);                 /* rows arrive in the buffer's BGRA order */
    c->interlaced = png_get_interlace_type(c->png, c->info) != PNG_INTERLACE_NONE;
    png_set_interlace_handling(c->png);

    if (info) {
        info->width             = c->w;
        info->height            = c->h;
        info->frames            = c->frames - c->first_visible;
        info->loops             = c->loops;
    }

    c->header_pending = false;
    return true;
}

/* ---------------------------------------------------------------- compositing */

/* The buffer that holds the picture: a still has no canvas to build up. */
static Image* png_picture(PngCtx* c)
{
    return (c->frames == 1) ? &c->frame0 : &c->canvas;
}

static void png_clear_rect(PngCtx* c, int x, int y, int w, int h)
{
    Image* picture = png_picture(c);
    pixel_bgra* px = picture->bgra;
    for (int row = y; row < y + h; ++row)
        memset(px + (size_t)row * (size_t)c->w + (size_t)x,
               0, (size_t)w * sizeof(pixel_bgra));
    if (w > 0 && h > 0) image_set_alpha(picture, ALPHA_YES);   /* cleared pixels have alpha 0 */
}

/* Save the canvas under the frame about to be painted: dispose "previous"
   puts it back before the next frame. */
static bool png_snapshot_rect(PngCtx* c, int x, int y, int w, int h)
{
    size_t need = (size_t)w * (size_t)h;
    if (c->restore_cap < need) {
        free(c->restore);
        c->restore = (pixel_bgra*)heap_alloc(need * sizeof(pixel_bgra));
        if (!c->restore) {
            c->restore_cap = 0;
            util_set_error("out of memory for the disposal buffer");
            return false;
        }
        c->restore_cap = need;
    }
    pixel_bgra* picture = png_picture(c)->bgra;
    for (int row = 0; row < h; ++row)
        memcpy(c->restore + (size_t)row * (size_t)w,
               picture + (size_t)(y + row) * (size_t)c->w + (size_t)x,
               (size_t)w * sizeof(pixel_bgra));
    c->restore_valid = true;
    return true;
}

/* The disposal of the frame at cursor, applied before the next one is drawn. */
static void png_apply_disposal(PngCtx* c)
{
    if (c->cursor < 0) return;

    if (c->dispose == PNG_DISPOSE_OP_BACKGROUND) {
        png_clear_rect(c, c->fx, c->fy, c->fw, c->fh);
    } else if (c->dispose == PNG_DISPOSE_OP_PREVIOUS && c->restore_valid) {
        pixel_bgra* picture = png_picture(c)->bgra;
        for (int row = 0; row < c->fh; ++row)
            memcpy(picture + (size_t)(c->fy + row) * (size_t)c->w + (size_t)c->fx,
                   c->restore + (size_t)row * (size_t)c->fw,
                   (size_t)c->fw * sizeof(pixel_bgra));
        c->restore_valid = false;
        image_set_alpha(png_picture(c), ALPHA_UNKNOWN);   /* the saved canvas is whatever it was */
    }
}

/* "Over": the frame's pixel lands on the canvas pixel, alpha weighted. */
static void png_blend_over(pixel_bgra* dst, const pixel_bgra* src)
{
    pixel_bgra s = *src, d = *dst;
    int a = pixel_bgra_geta(s), b = pixel_bgra_geta(d);
    if (a == 255) { *dst = s; return; }

    int out = a + b * (255 - a) / 255;
    if (out <= 0) { *dst = 0; return; }

    int inv = 255 - a;
    *dst = pixel_bgra_of((pixel_bgra_getb(s) * a + pixel_bgra_getb(d) * b * inv / 255 + out / 2) / out,
                         (pixel_bgra_getg(s) * a + pixel_bgra_getg(d) * b * inv / 255 + out / 2) / out,
                         (pixel_bgra_getr(s) * a + pixel_bgra_getr(d) * b * inv / 255 + out / 2) / out,
                         out);
}

static void png_paint_rect(PngCtx* c, int x, int y, int w, int h,
                           const Image* frame, int blend)
{
    pixel_bgra* picture = png_picture(c)->bgra;
    const pixel_bgra* src_px = frame->bgra;
    for (int row = 0; row < h; ++row) {
        pixel_bgra* dst =
            picture + (size_t)(y + row) * (size_t)c->w + (size_t)x;
        const pixel_bgra* src = src_px + (size_t)row * (size_t)w;

        if (blend == PNG_BLEND_OP_SOURCE) {
            memcpy(dst, src, (size_t)w * sizeof(pixel_bgra));
        } else {
            for (int col = 0; col < w; ++col)
                png_blend_over(dst + col, src + col);
        }
    }
}

/* One frame's rows. An interlaced frame arrives pass by pass, with each pass
   filling only its own columns of the same rows. */
static bool png_read_frame_rows(PngCtx* c, int row_count)
{
    int passes = c->interlaced ? 7 : 1;

    for (int pass = 0; pass < passes; ++pass) {
        for (int y = 0; y < row_count; y += PNG_ROW_BLOCK) {
            if (c->cancel && c->cancel(c->cancel_cookie)) {
                c->cancelled = true;
                return false;
            }
            int n = row_count - y;
            if (n > PNG_ROW_BLOCK) n = PNG_ROW_BLOCK;
            png_read_rows(c->png, &c->rows[y], NULL, n);
        }
    }
    return true;
}

/* -1: cancelled. 0: failed (reason in c->message). 1: frame `index` is painted. */
static int png_paint(PngCtx* c, int index)
{
    if (!c->stream_open) {
        png_stream_start(c);
        if (!c->png) {
            util_set_error("libpng could not create a read structure");
            return 0;
        }
        c->stream_open = true;
    }

    if (setjmp(png_jmpbuf(c->png))) return c->cancelled ? -1 : 0;

    if (c->header_pending && !png_read_header(c, NULL)) return 0;

    png_uint_32 fw = (png_uint_32)c->w, fh = (png_uint_32)c->h;
    png_uint_32 fx = 0, fy = 0;
    png_uint_16 delay_num = 0, delay_den = 0;
    png_byte dispose = PNG_DISPOSE_OP_NONE, blend = PNG_BLEND_OP_SOURCE;

#ifdef PNG_READ_APNG_SUPPORTED
    if (index > 0) png_read_frame_head(c->png, c->info);

    /* Without an fcTL the frame is the whole image, with no delay. */
    png_get_next_frame_fcTL(c->png, c->info, &fw, &fh, &fx, &fy,
                            &delay_num, &delay_den, &dispose, &blend);
#endif

    Image* picture = png_picture(c);

    /* A frame covering the whole canvas with source blending replaces it: its
       rows are the picture. A smaller one lands on top of what is there. */
    bool whole = (fx == 0 && fy == 0 && fw == (png_uint_32)c->w &&
                  fh == (png_uint_32)c->h && blend == PNG_BLEND_OP_SOURCE);

    if (!image_reuse(picture, c->w, c->h,
                     whole && c->opaque_rows ? ALPHA_NO : ALPHA_UNKNOWN))
        return 0;
    if (!c->rows) {
        c->rows = (png_bytep*)heap_alloc((size_t)c->h * sizeof(png_bytep));
        if (!c->rows) {
            util_set_error("out of memory for the row table of a %dx%d PNG", c->w, c->h);
            return 0;
        }
    }

    if (dispose == PNG_DISPOSE_OP_PREVIOUS &&
        !png_snapshot_rect(c, (int)fx, (int)fy, (int)fw, (int)fh)) return 0;

    /* A frame smaller than the canvas is read into the scratch image first. */
    Image* frame = picture;

    if (!whole) {
        if (!image_reuse(&c->scratch, (int)fw, (int)fh,
                         c->opaque_rows ? ALPHA_NO : ALPHA_UNKNOWN))
            return 0;
        frame = &c->scratch;
    }

    for (int y = 0; y < (int)fh; ++y)
        c->rows[y] = (png_bytep)(frame->bgra + (size_t)y * (size_t)fw);

    if (!png_read_frame_rows(c, (int)fh)) return -1;

    /* The frame is complete; only now does it own its rectangle. */
    c->fx       = (int)fx;
    c->fy       = (int)fy;
    c->fw       = (int)fw;
    c->fh       = (int)fh;
    c->dispose  = (int)dispose;
    c->blend    = (int)blend;
    c->delay_ms = delay_den ? (int)((delay_num * 1000 + delay_den / 2) / delay_den) : 0;

    if (!whole) png_paint_rect(c, (int)fx, (int)fy, (int)fw, (int)fh, frame, (int)blend);

    return 1;
}

static bool png_composite_frames(PngCtx* c, int index)
{
    while (c->cursor < index) {
        if (c->cursor >= 0) png_apply_disposal(c);

        int r = png_paint(c, c->cursor + 1);
        if (r == 1) { ++c->cursor; continue; }
        if (r == 0 && c->message)
            util_set_error("libpng could not decode frame %d: %s",
                           c->cursor + 1 - c->first_visible, c->message);
        return false;
    }
    return true;
}

static void png_rewind(PngCtx* c)
{
    if (c->sequential) return;    /* the walk continues where the stream is */
    c->cursor        = -1;
    c->stream_open   = false;
    c->restore_valid = false;
    Image* picture = png_picture(c);
    if (image_is_valid(picture)) {
        memset(picture->bgra, 0, image_byte_count(picture));
        image_set_alpha(picture, ALPHA_YES);   /* a cleared canvas is fully transparent */
    }
}

/* The picture at cursor becomes `out`, exactly. */
static bool png_deliver(PngCtx* c, Image* out)
{
    return image_copy(out, png_picture(c));
}

/* --------------------------------------------------------------- entry points */

LoadStatus dec_png_open(ByteSource* src, const LoaderOptions* opts,
                        CancelCheckFn cancel, void* cancel_cookie,
                        LoaderCtx** ctx_out, LoaderInfo* info)
{
    app_assert(src != NULL);
    app_assert(ctx_out != NULL);
    if (!src->file) {
        util_set_error("the media stream is closed");
        return LOAD_ERROR;
    }
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    PngCtx* c = (PngCtx*)heap_alloc_zero(sizeof(PngCtx));
    if (!c) {
        util_set_error("out of memory for the libpng context");
        return LOAD_ERROR;
    }
    c->src = *src;
    c->app = opts ? opts->app : NULL;
    c->sequential = !source_seek(&c->src, 0);
    c->streaming  = (opts ? opts->stream_frames : true) && !c->sequential;
    c->cancel    = cancel;
    c->cancel_cookie = cancel_cookie;
    c->cursor    = -1;
    image_init(&c->frame0,  c->app);
    image_init(&c->canvas,  c->app);
    image_init(&c->scratch, c->app);

    png_stream_start(c);
    if (!c->png) {
        png_release(c);
        util_set_error("libpng could not create a read structure");
        return LOAD_ERROR;
    }
    c->stream_open = true;

    if (setjmp(png_jmpbuf(c->png))) {
        LoadStatus st = c->cancelled ? LOAD_CANCELLED : LOAD_ERROR;
        if (st == LOAD_ERROR)
            util_set_error("libpng could not read the header: %s",
                           c->message ? c->message : "unknown error");
        png_release(c);
        return st;
    }

    if (!png_read_header(c, info)) {
        png_release(c);
        return LOAD_ERROR;
    }

    info->can_seek = !c->sequential;
    *ctx_out = (LoaderCtx*)c;
    return LOAD_OK;
}

LoadStatus dec_png_load(LoaderCtx* ctx_, ThumbnailSinkFn sink, void* sink_cookie,
                        CancelCheckFn cancel, void* cancel_cookie)
{
    (void)sink;         /* a PNG carries no embedded preview, so the sink is
                           never called */
    (void)sink_cookie;

    PngCtx* c = (PngCtx*)ctx_;
    app_assert(c != NULL);

    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;
    c->cancelled     = false;

    if (!png_composite_frames(c, c->first_visible))
        return c->cancelled ? LOAD_CANCELLED : LOAD_ERROR;
    return LOAD_OK;
}

LoadStatus dec_png_first(LoaderCtx* ctx_, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie)
{
    PngCtx* c = (PngCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);

    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;
    c->cancelled     = false;

    /* The frame walk always starts at frame 0. */
    png_rewind(c);

    if (!png_composite_frames(c, c->first_visible))
        return c->cancelled ? LOAD_CANCELLED : LOAD_ERROR;

    if (c->frames > 1 && !image_copy(&c->frame0, &c->canvas)) return LOAD_ERROR;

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

LoadStatus dec_png_next(LoaderCtx* ctx_, Image* inout, FrameInfo* info,
                        CancelCheckFn cancel, void* cancel_cookie)
{
    PngCtx* c = (PngCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(inout != NULL);
    if (c->cursor + 1 >= c->frames) return LOAD_END;

    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;
    c->cancelled     = false;

    if (!png_composite_frames(c, c->cursor + 1))
        return c->cancelled ? LOAD_CANCELLED : LOAD_ERROR;

    if (!png_deliver(c, inout)) {
        util_set_error("out of memory for frame %d", c->cursor - c->first_visible);
        return LOAD_ERROR;
    }
    if (info) {
        info->index    = c->cursor - c->first_visible;
        info->delay_ms = c->delay_ms;
    }
    return LOAD_OK;
}

LoadStatus dec_png_seek(LoaderCtx* ctx_, int frame_index, Image* out, FrameInfo* info,
                        CancelCheckFn cancel, void* cancel_cookie)
{
    PngCtx* c = (PngCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);

    if (c->sequential) {
        util_set_error("the frames of a PNG without a re-windable handle "
                       "cannot be addressed by index");
        return LOAD_ERROR;
    }
    int visible = c->frames - c->first_visible;
    if (frame_index < 0 || frame_index >= visible) {
        util_set_error("frame %d is outside the %d frames", frame_index, visible);
        return LOAD_ERROR;
    }

    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;
    c->cancelled     = false;

    int target = frame_index + c->first_visible;

    if (c->stream_open && image_is_valid(png_picture(c)) && target >= c->cursor) {
        /* The walk is still running: continue forward from the cursor. */
        if (target > c->cursor && !png_composite_frames(c, target))
            return c->cancelled ? LOAD_CANCELLED : LOAD_ERROR;
    } else {
        png_rewind(c);
        if (!png_composite_frames(c, target))
            return c->cancelled ? LOAD_CANCELLED : LOAD_ERROR;
    }

    if (!png_deliver(c, out)) {
        util_set_error("out of memory for frame %d", frame_index);
        return LOAD_ERROR;
    }
    if (info) {
        info->index    = frame_index;
        info->delay_ms = c->delay_ms;
    }
    return LOAD_OK;
}

void dec_png_close(LoaderCtx* ctx_)
{
    png_release((PngCtx*)ctx_);
}
