#include "definc.h"
//

#include "dec_png.h"

#include <setjmp.h>
#include <stdio.h>
#include <string.h>

#include "../external/libpng/include/png.h"

#include "util.h"
#include "image.h"
#include "mediatype.h"

/* --------------------------------------------------------------------------
   The PNG decoder: libpng, always delivering 8-bit BGRA.

   Palette images and grayscale images are expanded to RGB, tRNS becomes a real
   alpha channel, and 16-bit channels are scaled down with rounding
   (png_set_scale_16 rounds with (V*255+32895)>>16). libpng's row size after
   those transforms is exactly 4 bytes per pixel,
   so the decoded rows land straight in the BGRA buffer: no scratch copy.

   Bytes come through a read function wrapping the FILE handle, so each chunk
   read is a unit of work where the cancel predicate is consulted; frames are
   additionally read in blocks of PNG_ROW_BLOCK rows, checked before every block.

   libpng reports failures by longjmp: every call that can fail is guarded by a
   setjmp on png_jmpbuf(png). A cancelled read sets the context's cancelled flag
   before the longjmp, which turns the library's "premature end of file" into
   LOAD_CANCELLED with no error text.
   -------------------------------------------------------------------------- */

#define PNG_ROW_BLOCK 32

typedef struct PngCtx {
    char*         path;
    FILE*         file;
    png_structp   png;
    png_infop     info;

    int           w, h;
    int           frames;          /* 1 for a still, the acTL count for an APNG */
    int           loops;           /* acTL num_plays: 0 = forever, 1 = once     */
    bool          streaming;
    bool          alpha;           /* the file carries a real alpha channel     */

    CancelCheckFn cancel;          /* the predicate of the call in progress      */
    void*         cancel_cookie;
    bool          cancelled;

    bool          header_pending;  /* true: the stream sits on IHDR, header not read */
    bool          frame0_released; /* true: frame 0's buffer moved to a caller    */

    char*         message;         /* libpng's own text, owned by the context    */
    Image         frame0;
} PngCtx;

static void png_fail(png_structp png, png_const_charp message)
{
    PngCtx* c = (PngCtx*)png_get_error_ptr(png);
    if (c && !c->cancelled) error_set(&c->message, "%s", message);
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
    if (!c || !c->file) {
        png_error(png, "the PNG stream is closed");
        return;
    }
    if (c->cancelled) return;
    if (c->cancel && c->cancel(c->cancel_cookie)) {
        c->cancelled = true;
        png_error(png, "the PNG load was cancelled");
        return;
    }
    if (count && fread(out, 1, count, c->file) != count)
        png_error(png, "Read Error");   /* libpng's own wording for a short read */
}

static void png_release(PngCtx* c)
{
    if (!c) return;
    if (c->png) png_destroy_read_struct(&c->png, &c->info, NULL);
    if (c->file) fclose(c->file);
    image_free(&c->frame0);
    free(c->message);
    free(c->path);
    free(c);
}

/* (Re)start the stream: drop any read structure, rewind the handle, attach the
   read function. A fresh stream sits on IHDR, so its header is still to read. */
static void png_stream_start(PngCtx* c)
{
    if (c->png) png_destroy_read_struct(&c->png, &c->info, NULL);
    if (c->file) fseek(c->file, 0, SEEK_SET);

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
#endif

    if (c->w <= 0 || c->h <= 0) {
        util_set_error("libpng read \"%s\" as %dx%d", c->path, c->w, c->h);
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

    png_set_bgr(c->png);                 /* rows arrive in the buffer's BGRA order */
    png_set_interlace_handling(c->png);
    c->alpha = has_alpha;

    if (info) {
        info->width             = c->w;
        info->height            = c->h;
        info->frames            = c->frames;
        info->loops             = c->loops;
    }

    c->header_pending = false;
    return true;
}

/* libpng's own text, phrased for the error view. */
static void png_report_failure(const PngCtx* c)
{
    util_set_error("libpng could not decode \"%s\": %s", c->path,
                   c->message ? c->message : "unknown error");
}

/* -1: cancelled. 0: failed (reason in c->message). 1: frame 0 is available. */
static int png_frame0(PngCtx* c, CancelCheckFn cancel, void* cancel_cookie)
{
    if (image_is_valid(&c->frame0)) return 1;
    if (!c->png) return 0;
    if (cancel && cancel(cancel_cookie)) return -1;

    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;
    c->cancelled     = false;

    /* frame 0's buffer belongs to a caller now: the stream starts over. */
    if (c->frame0_released) {
        png_stream_start(c);
        if (!c->png) {
            util_set_error("libpng could not create a read structure for \"%s\"", c->path);
            return 0;
        }
    }

    if (setjmp(png_jmpbuf(c->png))) return c->cancelled ? -1 : 0;

    if (c->header_pending && !png_read_header(c, NULL)) return 0;

    if (!image_reuse(&c->frame0, c->w, c->h)) {
        util_set_error("out of memory for a %dx%d PNG", c->w, c->h);
        return 0;
    }

    /* Rows land straight in the buffer, so the alpha flag is the file's own. */
    c->frame0.has_alpha = c->alpha;

    png_bytep* rows = (png_bytep*)heap_alloc((size_t)c->h * sizeof(png_bytep));
    if (!rows) {
        image_free(&c->frame0);
        util_set_error("out of memory for the row table of a %dx%d PNG", c->w, c->h);
        return 0;
    }
    for (int y = 0; y < c->h; ++y)
        rows[y] = c->frame0.bgra + (size_t)y * (size_t)c->w * 4;

    /* Row blocks are the granularity at which a running decode can be stopped. */
    for (int y = 0; y < c->h; y += PNG_ROW_BLOCK) {
        if (c->cancel && c->cancel(c->cancel_cookie)) {
            c->cancelled = true;
            break;
        }
        int n = c->h - y;
        if (n > PNG_ROW_BLOCK) n = PNG_ROW_BLOCK;
        png_read_rows(c->png, &rows[y], NULL, n);
    }
    free(rows);

    if (c->cancelled) {
        image_free(&c->frame0);
        return -1;
    }
    return 1;
}

LoadStatus dec_png_open(const char* path, const MediaProbe* probe,
                        const LoaderOptions* opts,
                        CancelCheckFn cancel, void* cancel_cookie,
                        LoaderCtx** ctx_out, LoaderInfo* info)
{
    (void)probe;
    if (!path || !ctx_out) return LOAD_ERROR;
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    FILE* file = file_open_read(path);
    if (!file) return LOAD_ERROR;

    PngCtx* c = (PngCtx*)heap_alloc_zero(sizeof(PngCtx));
    if (!c) {
        fclose(file);
        util_set_error("out of memory for the libpng context of \"%s\"", path);
        return LOAD_ERROR;
    }

    c->path      = heap_strdup(path);
    if (!c->path) {
        fclose(file);
        free(c);
        util_set_error("out of memory for the libpng context of \"%s\"", path);
        return LOAD_ERROR;
    }

    c->file      = file;
    c->streaming = opts ? opts->stream_frames : true;
    c->cancel    = cancel;
    c->cancel_cookie = cancel_cookie;
    image_init(&c->frame0);

    png_stream_start(c);
    if (!c->png) {
        png_release(c);
        util_set_error("libpng could not create a read structure");
        return LOAD_ERROR;
    }

    if (setjmp(png_jmpbuf(c->png))) {
        LoadStatus st = c->cancelled ? LOAD_CANCELLED : LOAD_ERROR;
        if (st == LOAD_ERROR)
            util_set_error("libpng could not read the header of \"%s\": %s",
                           path, c->message ? c->message : "unknown error");
        png_release(c);
        return st;
    }

    if (!png_read_header(c, info)) {
        png_release(c);
        return LOAD_ERROR;
    }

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
    if (!c) return LOAD_ERROR;

    int r = png_frame0(c, cancel, cancel_cookie);
    if (r == -1) return LOAD_CANCELLED;
    if (!r) {
        png_report_failure(c);
        return LOAD_ERROR;
    }
    return LOAD_OK;
}

LoadStatus dec_png_first(LoaderCtx* ctx_, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie)
{
    PngCtx* c = (PngCtx*)ctx_;
    if (!c || !out) return LOAD_ERROR;

    int r = png_frame0(c, cancel, cancel_cookie);
    if (r == -1) return LOAD_CANCELLED;
    if (!r) {
        png_report_failure(c);
        return LOAD_ERROR;
    }

    if (!loader_hand_over_frame(out, &c->frame0, last_call, c->streaming)) {
        util_set_error("out of memory for the first frame of \"%s\"", c->path);
        return LOAD_ERROR;
    }
    if (!image_is_valid(&c->frame0)) c->frame0_released = true;

    if (info) {
        info->index    = 0;
        info->delay_ms = 0;
    }
    return LOAD_OK;
}

void dec_png_close(LoaderCtx* ctx_)
{
    png_release((PngCtx*)ctx_);
}
