#include "definc.h"
//

#include "dec_jpeg.h"

#include <errno.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>

#include <jpeglib.h>

#include "util.h"
#include "image.h"
#include "mediatype.h"

/* --------------------------------------------------------------------------
   The JPEG decoder: libjpeg, always delivering 8-bit RGBA.

   The output color space is left at the library's own choice, so a monochrome
   source arrives as one channel, an RGB or YCbCr source as three, and a CMYK
   source as four. widen_row turns those into four bytes per pixel, which is
   where the RGBA contract of every decoder is met. The default (integer,
   "slow") DCT is kept, so the reconstruction is libjpeg's reference one.

   Bytes come from the FILE handle through a source manager, and a refill of
   JPEG_READ_BUF bytes is the unit of work where the cancel predicate is
   consulted; rows are read in blocks of JPEG_ROW_BLOCK, checked before each
   block. A refill that returns FALSE ends the stream, and libjpeg names the
   unfinished scan in its own words. When the stop was a cancellation, the
   cancelled flag suppresses that text and the load returns LOAD_CANCELLED.

   libjpeg's error manager carries no jump buffer of its own, so the context
   embeds a jpeg_error_mgr whose error_exit longjmps into the context's own
   jmp_buf: a longjmp target the library never sees would be a wild jump.
   emit_message is replaced, so the library's warnings never reach stderr.
   -------------------------------------------------------------------------- */

#define JPEG_ROW_BLOCK 32
#define JPEG_READ_BUF  4096

typedef struct JpegCtx JpegCtx;

/* The error manager the library sees. pub must be the first member: libjpeg
   passes back the jpeg_error_mgr pointer it was handed. */
typedef struct JpegErr {
    struct jpeg_error_mgr pub;
    JpegCtx*              ctx;
    jmp_buf               jump;
} JpegErr;

/* The byte source. The FILE handle belongs to the context; this manager only
   borrows it, and its buffer is libjpeg's input window. */
typedef struct JpegSource {
    struct jpeg_source_mgr pub;
    JpegCtx*               ctx;
    JOCTET                 buffer[JPEG_READ_BUF];
} JpegSource;

typedef struct JpegCtx {
    char*         path;
    FILE*         file;
    struct jpeg_decompress_struct jpeg;
    JpegErr       err;
    JpegSource    src;

    int           w, h;            /* geometry from the SOF marker              */
    int           streaming;
    int           jpeg_open;       /* 1: a decompressor structure is live       */

    CancelCheckFn cancel;          /* the predicate of the call in progress     */
    void*         cancel_cookie;
    int           cancelled;

    int           frame0_released; /* 1: frame 0's buffer moved to a caller     */

    unsigned char* scratch;        /* one block of scanline rows, per decode    */

    char*         message;         /* libjpeg's own text, owned by the context  */
    Image         frame0;
} JpegCtx;

static void jpeg_fail(j_common_ptr cinfo)
{
    JpegErr* e = (JpegErr*)cinfo->err;
    JpegCtx* c = e->ctx;
    if (c && !c->cancelled) {
        char text[JMSG_LENGTH_MAX];
        cinfo->err->format_message(cinfo, text);
        error_set(&c->message, "%s", text);
    }
    longjmp(e->jump, 1);
}

/* Warnings are not shown; only a fatal error reaches the message slot. */
static int jpeg_silent(j_common_ptr cinfo, int msg_level)
{
    (void)cinfo;
    (void)msg_level;
    return 1;                    /* 0 would abort the decompression */
}

static void jpeg_init_source(j_decompress_ptr cinfo)
{
    JpegSource* s = (JpegSource*)cinfo->src;
    s->pub.next_input_byte = s->buffer;
    s->pub.bytes_in_buffer = 0;
}

/* One refill: a unit of work. FALSE ends the stream. */
static boolean jpeg_fill_input(j_decompress_ptr cinfo)
{
    JpegSource* s = (JpegSource*)cinfo->src;
    JpegCtx* c = s->ctx;

    if (c->cancelled) return FALSE;
    if (c->cancel && c->cancel(c->cancel_cookie)) {
        c->cancelled = 1;
        return FALSE;
    }
    size_t n = fread(s->buffer, 1, sizeof s->buffer, c->file);
    s->pub.next_input_byte = s->buffer;
    s->pub.bytes_in_buffer = n;
    return n != 0;
}

static void jpeg_skip_input(j_decompress_ptr cinfo, long num_bytes)
{
    JpegSource* s = (JpegSource*)cinfo->src;

    if (num_bytes <= (long)s->pub.bytes_in_buffer) {
        s->pub.next_input_byte += (size_t)num_bytes;
        s->pub.bytes_in_buffer -= (size_t)num_bytes;
        return;
    }
    num_bytes -= (long)s->pub.bytes_in_buffer;
    s->pub.bytes_in_buffer = 0;
    fseek(s->ctx->file, (long)num_bytes, SEEK_CUR);
}

/* The handle is the context's, so the source manager has nothing to close. */
static void jpeg_term_source(j_decompress_ptr cinfo)
{
    (void)cinfo;
}

/* Take the decompressor apart: a stream that is closed cleanly can be
   restarted from the top of the file by the next call. */
static void jpeg_end_stream(JpegCtx* c)
{
    if (c->jpeg_open) {
        jpeg_destroy_decompress(&c->jpeg);
        c->jpeg_open = 0;
    }
}

static void jpeg_release(JpegCtx* c)
{
    if (!c) return;
    if (c->jpeg_open) jpeg_destroy_decompress(&c->jpeg);
    free(c->scratch);
    if (c->file) fclose(c->file);
    image_free(&c->frame0);
    free(c->message);
    free(c->path);
    free(c);
}

/* (Re)start the stream: drop the decompressor, rewind the handle, attach the
   byte source, read the header. The caller guards this with setjmp. */
static int jpeg_stream_start(JpegCtx* c)
{
    jpeg_end_stream(c);
    if (fseek(c->file, 0, SEEK_SET) != 0) {
        error_set(&c->message, "could not rewind \"%s\"", c->path);
        return 0;
    }

    jpeg_std_error(&c->err.pub);
    c->err.pub.error_exit   = jpeg_fail;
    c->err.pub.emit_message = jpeg_silent;
    c->err.ctx              = c;

    c->jpeg.err = (struct jpeg_error_mgr*)&c->err;
    jpeg_create_decompress(&c->jpeg);

    c->src.ctx                   = c;
    c->src.pub.init_source       = jpeg_init_source;
    c->src.pub.fill_input_buffer = jpeg_fill_input;
    c->src.pub.skip_input_data   = jpeg_skip_input;
    c->src.pub.resync_to_restart = jpeg_resync_to_restart;
    c->src.pub.term_source       = jpeg_term_source;
    c->jpeg.src = (struct jpeg_source_mgr*)&c->src;

    c->jpeg_open = 1;

    if (jpeg_read_header(&c->jpeg, TRUE) != JPEG_HEADER_OK) {
        error_set(&c->message, "the JPEG header is not readable");
        return 0;
    }

    c->w = (int)c->jpeg.image_width;
    c->h = (int)c->jpeg.image_height;
    if (c->w <= 0 || c->h <= 0) {
        error_set(&c->message, "libjpeg read the JPEG as %dx%d", c->w, c->h);
        return 0;
    }
    return 1;
}

/* One libjpeg row becomes four bytes per pixel here. */
static void widen_row(unsigned char* dst, const JSAMPLE* src, int w, int comps)
{
    if (comps == 1) {
        for (int x = 0; x < w; ++x) {
            unsigned char v = (unsigned char)src[x];
            dst[x * 4 + 0] = v;
            dst[x * 4 + 1] = v;
            dst[x * 4 + 2] = v;
            dst[x * 4 + 3] = 255;
        }
    } else if (comps == 3) {
        for (int x = 0; x < w; ++x) {
            dst[x * 4 + 0] = (unsigned char)src[x * 3 + 0];
            dst[x * 4 + 1] = (unsigned char)src[x * 3 + 1];
            dst[x * 4 + 2] = (unsigned char)src[x * 3 + 2];
            dst[x * 4 + 3] = 255;
        }
    } else {
        /* A CMYK file stores ink the way Adobe writers do: a sample of 0 is
           full ink, 255 is bare paper, so each sample is already the ink-free
           part of its primary. The key sample scales all three channels down,
           which is what makes the key channel matter at all. */
        for (int x = 0; x < w; ++x) {
            unsigned int k = (unsigned int)src[x * 4 + 3];
            dst[x * 4 + 0] = (unsigned char)(((unsigned int)src[x * 4 + 0] * k) / 255u);
            dst[x * 4 + 1] = (unsigned char)(((unsigned int)src[x * 4 + 1] * k) / 255u);
            dst[x * 4 + 2] = (unsigned char)(((unsigned int)src[x * 4 + 2] * k) / 255u);
            dst[x * 4 + 3] = 255;
        }
    }
}

/* -1: cancelled. 0: failed (reason in c->message). 1: frame 0 is available. */
static int jpeg_frame0(JpegCtx* c, CancelCheckFn cancel, void* cancel_cookie)
{
    if (image_is_valid(&c->frame0)) return 1;
    if (cancel && cancel(cancel_cookie)) return -1;

    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;
    c->cancelled     = 0;
    c->scratch       = NULL;

    /* Every libjpeg call below can raise, so the guard is armed before the
       stream is touched: the jump lands here with the decompressor taken
       apart, the scratch rows freed and frame 0 empty. The scratch pointer
       lives in the context rather than in a local, because a longjmp leaves
       non-volatile locals indeterminate. */
    if (setjmp(c->err.jump)) {
        jpeg_end_stream(c);
        free(c->scratch);
        c->scratch = NULL;
        image_free(&c->frame0);
        return c->cancelled ? -1 : 0;
    }

    /* frame 0's buffer belongs to a caller now: the stream starts over. */
    if (c->frame0_released && !jpeg_stream_start(c)) return 0;
    if (!c->jpeg_open && !jpeg_stream_start(c)) return 0;

    jpeg_start_decompress(&c->jpeg);

    int out_w   = (int)c->jpeg.output_width;
    int out_h   = (int)c->jpeg.output_height;
    int comps   = c->jpeg.output_components;

    if (out_w <= 0 || out_h <= 0 || (comps != 1 && comps != 3 && comps != 4)) {
        error_set(&c->message, "libjpeg could not start a %dx%d decode: %d channels per pixel",
                  out_w, out_h, comps);
        jpeg_end_stream(c);
        return 0;
    }

    if (!image_reuse(&c->frame0, out_w, out_h)) {
        error_set(&c->message, "out of memory for a %dx%d JPEG", out_w, out_h);
        jpeg_end_stream(c);
        return 0;
    }

    size_t row_bytes = (size_t)comps * (size_t)out_w;
    c->scratch = (unsigned char*)heap_alloc((size_t)JPEG_ROW_BLOCK * row_bytes);
    if (!c->scratch) {
        error_set(&c->message, "out of memory for the scanlines of a %dx%d JPEG", out_w, out_h);
        jpeg_end_stream(c);
        return 0;
    }

    JSAMPROW rows[JPEG_ROW_BLOCK];
    for (int i = 0; i < JPEG_ROW_BLOCK; ++i) rows[i] = c->scratch + (size_t)i * row_bytes;

    int y = 0;
    while (y < out_h) {
        if (c->cancel && c->cancel(c->cancel_cookie)) {
            c->cancelled = 1;
            break;
        }
        int n = out_h - y;
        if (n > JPEG_ROW_BLOCK) n = JPEG_ROW_BLOCK;

        int got = jpeg_read_scanlines(&c->jpeg, rows, n);
        if (got == 0) {
            if (!c->cancelled)
                error_set(&c->message, "libjpeg stopped at row %d of %d", y, out_h);
            break;
        }
        for (int r = 0; r < got; ++r)
            widen_row(c->frame0.rgba + (size_t)(y + r) * (size_t)out_w * 4,
                      rows[r], out_w, comps);
        y += got;
    }

    free(c->scratch);
    c->scratch = NULL;

    if (!c->cancelled) jpeg_finish_decompress(&c->jpeg);
    jpeg_end_stream(c);

    if (c->cancelled) {
        image_free(&c->frame0);
        return -1;
    }
    if (y < out_h) {
        /* The scan ended before the image did: partial pixels are not pixels. */
        image_free(&c->frame0);
        if (!c->message)
            error_set(&c->message, "libjpeg stopped at row %d of %d", y, out_h);
        return 0;
    }
    return 1;
}

LoadStatus dec_jpeg_open(const char* path, const MediaProbe* probe,
                         const LoaderOptions* opts,
                         CancelCheckFn cancel, void* cancel_cookie,
                         LoaderCtx** ctx_out, LoaderInfo* info)
{
    (void)probe;                  /* the registry already matched the format  */
    if (!path || !ctx_out) return LOAD_ERROR;
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    FILE* file = file_open_read(path);
    if (!file) {
        util_set_error("could not open \"%s\": %s", path, strerror(errno));
        return LOAD_ERROR;
    }

    JpegCtx* c = (JpegCtx*)heap_alloc_zero(sizeof(JpegCtx));
    if (!c) {
        fclose(file);
        util_set_error("out of memory for the libjpeg context of \"%s\"", path);
        return LOAD_ERROR;
    }

    c->path      = heap_strdup(path);
    if (!c->path) {
        fclose(file);
        free(c);
        util_set_error("out of memory for the libjpeg context of \"%s\"", path);
        return LOAD_ERROR;
    }

    c->file      = file;
    c->streaming = opts ? opts->stream_frames : 1;
    image_init(&c->frame0);

    /* The predicate is installed before the first byte is read, so a header
       that spans several refills can be abandoned as it arrives. */
    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;

    if (cancel && cancel(cancel_cookie)) {
        jpeg_release(c);
        return LOAD_CANCELLED;
    }

    if (setjmp(c->err.jump)) {
        LoadStatus st = c->cancelled ? LOAD_CANCELLED : LOAD_ERROR;
        if (st == LOAD_ERROR)
            util_set_error("libjpeg could not read the header of \"%s\": %s",
                           path, c->message ? c->message : "unknown error");
        jpeg_release(c);
        return st;
    }

    if (!jpeg_stream_start(c)) {
        util_set_error("libjpeg could not read the header of \"%s\": %s",
                       path, c->message ? c->message : "unknown error");
        jpeg_release(c);
        return LOAD_ERROR;
    }

    if (info) {
        info->width             = c->w;
        info->height            = c->h;
        info->frames            = 1;      /* a JPEG carries one image        */
        info->loops             = 1;
        info->seekable          = 1;      /* the handle stays open and can be rewound */
        info->rasterize_at_zoom = 0;
    }

    *ctx_out = (LoaderCtx*)c;
    return LOAD_OK;
}

LoadStatus dec_jpeg_load(LoaderCtx* ctx_, ThumbnailSinkFn sink, void* sink_cookie,
                         CancelCheckFn cancel, void* cancel_cookie)
{
    (void)sink;         /* the image data is the only payload this decoder
                           reads, so the sink is never called */
    (void)sink_cookie;

    JpegCtx* c = (JpegCtx*)ctx_;
    if (!c) return LOAD_ERROR;

    int r = jpeg_frame0(c, cancel, cancel_cookie);
    if (r == -1) return LOAD_CANCELLED;
    if (!r) {
        util_set_error("libjpeg could not decode \"%s\": %s", c->path,
                       c->message ? c->message : "unknown error");
        return LOAD_ERROR;
    }
    return LOAD_OK;
}

LoadStatus dec_jpeg_first(LoaderCtx* ctx_, Image* out, int last_call, FrameInfo* info,
                          CancelCheckFn cancel, void* cancel_cookie)
{
    JpegCtx* c = (JpegCtx*)ctx_;
    if (!c || !out) return LOAD_ERROR;

    int r = jpeg_frame0(c, cancel, cancel_cookie);
    if (r == -1) return LOAD_CANCELLED;
    if (!r) {
        util_set_error("libjpeg could not decode \"%s\": %s", c->path,
                       c->message ? c->message : "unknown error");
        return LOAD_ERROR;
    }

    if (!loader_hand_over_frame(out, &c->frame0, last_call, c->streaming)) {
        util_set_error("out of memory for the first frame of \"%s\"", c->path);
        return LOAD_ERROR;
    }
    if (!image_is_valid(&c->frame0)) c->frame0_released = 1;

    if (info) {
        info->index    = 0;
        info->delay_ms = 0;
    }
    return LOAD_OK;
}

void dec_jpeg_close(LoaderCtx* ctx_)
{
    jpeg_release((JpegCtx*)ctx_);
}
