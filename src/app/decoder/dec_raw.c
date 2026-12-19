#include "../definc.h"

#include "dec_raw.h"

#include <string.h>

/* LibRaw's C API (doc/API-C.html). LIBRAW_NODLL: the library is built as a
   static object by src\external\libraw\build.bat, so the API symbols carry no
   dllexport/dllimport decoration. */
#define LIBRAW_NODLL
#include "../../external/libraw/include/libraw.h"

#include "../util.h"
#include "../image.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   LibRaw, delivering the processed image as 8-bit BGRA. The file is read into
   memory in RAW_READ_BLOCK blocks - LibRaw seeks around inside it while it
   parses the metadata - and the cancel predicate is checked between blocks and
   from LibRaw's progress callback during postprocessing. open identifies the
   file and reports its size, load decodes the embedded bitmap preview, first
   unpacks the raw plane and runs LibRaw's dcraw-style postprocessing over it.
   doc/decoders/raw.md.
   -------------------------------------------------------------------------- */

#define RAW_READ_BLOCK 4096

/* The cancel predicate, handed to LibRaw's progress callback. */
typedef struct RawCancel {
    CancelCheckFn check;        /* [0..1] */
    void*         cookie;       /* [0..1] [const] handed to check */
} RawCancel;

typedef struct RawCtx {
    ByteSource      src;        /* [owned] the handle the probe opened */
    Application*    app;        /* [1..1] [const] the app its Images are booked on */
    unsigned char*  data;       /* [1..1] [owned] the file: data_len bytes */
    size_t          data_len;
    libraw_data_t*  raw;        /* [1..1] [owned] the LibRaw instance */
    RawCancel       cancel;     /* the predicate the progress callback asks */
    int             w, h;       /* the size LibRaw read from the header */
    bool            unpacked;   /* unpack() has run on this instance */
    bool            streaming;  /* LoaderOptions.stream_frames */
    Image           frame0;     /* [owned] the decoded image until it is handed over */
} RawCtx;

/* LibRaw calls this 10-50 times while dcraw_process works. Returning non-zero
   stops the processing: dcraw_process then reports LIBRAW_CANCELLED_BY_CALLBACK
   and frees everything it had allocated. */
static int raw_progress_cb(void* data, enum LibRaw_progress stage,
                           int iteration, int expected)
{
    const RawCancel* rc = (const RawCancel*)data;
    app_assert(rc != NULL);
    if (rc->check && rc->check(rc->cookie)) return 1;
    return 0;
}

static void raw_release(RawCtx* c)
{
    app_assert(c != NULL);
    if (c->raw) libraw_close(c->raw);
    source_close(&c->src);
    image_fini(&c->frame0);
    free(c->data);
    free(c);
}

/* The whole file into c->data. 1: read; 0: failed (reason in the last-error
   slot); -1: cancelled. */
static int raw_read_all(RawCtx* c, CancelCheckFn cancel, void* cancel_cookie)
{
    Buf  bit;
    buf_init(&bit);

    unsigned char block[RAW_READ_BLOCK];
    size_t  got;
    size_t  total = 0;

    while ((got = source_read(&c->src, block, sizeof block)) > 0) {
        if (cancel && cancel(cancel_cookie)) { buf_free(&bit); return -1; }
        if (!buf_reserve(&bit, total + got)) {
            buf_free(&bit);
            util_set_error("the raw file is too large to hold in memory");
            return 0;
        }
        buf_append(&bit, block, got);
        total += got;
    }

    if (total == 0) {
        buf_free(&bit);
        util_set_error("the raw file is empty");
        return 0;
    }

    c->data     = (unsigned char*)buf_take(&bit);
    c->data_len = total;
    return 1;
}

static void raw_report(const char* stage, int code)
{
    util_set_error("libraw %s: %s (%d)", stage, libraw_strerror(code), code);
}

/* Any call into LibRaw that can be cut short asks this predicate: the progress
   callback returns non-zero as soon as the loader wants the decode stopped. */
static void raw_hook(RawCtx* c, CancelCheckFn cancel, void* cancel_cookie)
{
    app_assert(c != NULL);
    app_assert(c->raw != NULL);
    c->cancel.check  = cancel;
    c->cancel.cookie = cancel_cookie;
    libraw_set_progress_handler(c->raw, raw_progress_cb, &c->cancel);
}

/* Three bytes per pixel into a four-channel BGRA buffer. `rgb` points inside a
   LibRaw image block and stays owned by the caller.
   Returns NULL when the allocation fails. */
static unsigned char* rgb_to_bgra(const unsigned char* rgb, size_t pixels)
{
    unsigned char* bgra = (unsigned char*)heap_alloc(pixels * 4);
    if (!bgra) return NULL;

    for (size_t i = 0; i < pixels; ++i) {
        bgra[i * 4]     = rgb[i * 3 + 2];   /* B */
        bgra[i * 4 + 1] = rgb[i * 3 + 1];   /* G */
        bgra[i * 4 + 2] = rgb[i * 3];       /* R */
        bgra[i * 4 + 3] = 255;              /* raw files carry no alpha */
    }
    return bgra;
}

/* ---------------------------------------------------------------- entry points */

LoadStatus dec_raw_open(ByteSource* src, const LoaderOptions* opts,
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

    RawCtx* c = (RawCtx*)heap_alloc_zero(sizeof(RawCtx));
    if (!c) {
        util_set_error("out of memory for the libraw context");
        return LOAD_ERROR;
    }
    c->src       = *src;
    c->app       = opts ? opts->app : NULL;
    c->streaming = opts ? opts->stream_frames : true;
    image_init(&c->frame0, c->app);

    int st = raw_read_all(c, cancel, cancel_cookie);
    if (st == -1) { raw_release(c); return LOAD_CANCELLED; }
    if (st == 0)  { raw_release(c); return LOAD_ERROR; }

    c->raw = libraw_init(LIBRAW_OPTIONS_NO_DATAERR_CALLBACK);
    if (!c->raw) {
        util_set_error("libraw could not start up");
        raw_release(c);
        return LOAD_ERROR;
    }

    raw_hook(c, cancel, cancel_cookie);

    int code = libraw_open_buffer(c->raw, c->data, c->data_len);
    if (code == LIBRAW_CANCELLED_BY_CALLBACK) {
        raw_release(c);
        return LOAD_CANCELLED;
    }
    if (code != LIBRAW_SUCCESS) {
        raw_report("could not read the raw file", code);
        raw_release(c);
        return LOAD_ERROR;
    }

    c->w = libraw_get_iwidth(c->raw);
    c->h = libraw_get_iheight(c->raw);
    if (c->w <= 0 || c->h <= 0) {
        util_set_error("libraw read the raw image as %dx%d", c->w, c->h);
        raw_release(c);
        return LOAD_ERROR;
    }

    info->width    = c->w;
    info->height   = c->h;
    info->frames   = 1;
    info->loops    = 1;
    info->can_seek = false;   /* a raw file carries a single frame */

    *ctx = (LoaderCtx*)c;
    return LOAD_OK;
}

LoadStatus dec_raw_load(LoaderCtx* ctx_, ThumbnailSinkFn sink, void* sink_cookie,
                        CancelCheckFn cancel, void* cancel_cookie)
{
    RawCtx* c = (RawCtx*)ctx_;
    app_assert(c != NULL);

    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    raw_hook(c, cancel, cancel_cookie);

    /* A preview is a bonus: a file without one, or one whose preview LibRaw
       hands back as JPEG, simply has no thumbnail to show. */
    int code = libraw_unpack_thumb(c->raw);
    if (code == LIBRAW_CANCELLED_BY_CALLBACK) return LOAD_CANCELLED;
    if (code != LIBRAW_SUCCESS) return LOAD_OK;

    libraw_processed_image_t* thumb = libraw_dcraw_make_mem_thumb(c->raw, &code);
    if (!thumb) {
        if (code == LIBRAW_CANCELLED_BY_CALLBACK) return LOAD_CANCELLED;
        return LOAD_OK;
    }

    int  w      = thumb->width;
    int  h      = thumb->height;
    bool bitmap = thumb->type == LIBRAW_IMAGE_BITMAP && thumb->bits == 8 &&
                  (thumb->colors == 1 || thumb->colors == 3);

    if (sink && w > 0 && h > 0 && bitmap) {
        unsigned char* bgra = rgb_to_bgra(thumb->data, (size_t)w * (size_t)h);
        Image im;
        image_init(&im, c->app);
        if (!bgra) {
            libraw_dcraw_clear_mem(thumb);
            util_set_error("out of memory for the raw preview");
            return LOAD_ERROR;
        }
        if (!image_set(&im, w, h, bgra, ALPHA_NO)) {
            libraw_dcraw_clear_mem(thumb);
            return LOAD_ERROR;
        }
        sink(sink_cookie, &im);
    }

    libraw_dcraw_clear_mem(thumb);
    return LOAD_OK;
}

LoadStatus dec_raw_first(LoaderCtx* ctx_, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie)
{
    RawCtx* c = (RawCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);

    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    raw_hook(c, cancel, cancel_cookie);

    if (!c->unpacked) {
        int code = libraw_unpack(c->raw);
        if (code == LIBRAW_CANCELLED_BY_CALLBACK) return LOAD_CANCELLED;
        if (code != LIBRAW_SUCCESS) {
            raw_report("could not unpack the raw file", code);
            return LOAD_ERROR;
        }
        c->unpacked = true;
    }

    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    int code = libraw_dcraw_process(c->raw);
    if (code == LIBRAW_CANCELLED_BY_CALLBACK) return LOAD_CANCELLED;
    if (code != LIBRAW_SUCCESS) {
        raw_report("could not process the raw image", code);
        return LOAD_ERROR;
    }

    libraw_processed_image_t* img = libraw_dcraw_make_mem_image(c->raw, &code);
    if (!img) {
        if (code == LIBRAW_CANCELLED_BY_CALLBACK) return LOAD_CANCELLED;
        raw_report("could not read the processed raw image", code);
        return LOAD_ERROR;
    }

    int w = img->width;
    int h = img->height;
    size_t pixels = (size_t)w * (size_t)h;
    unsigned char* bgra = rgb_to_bgra(img->data, pixels);
    libraw_dcraw_clear_mem(img);

    if (!bgra) {
        util_set_error("out of memory for the raw image");
        return LOAD_ERROR;
    }

    if (!image_set(&c->frame0, w, h, bgra, ALPHA_NO)) return LOAD_ERROR;

    if (!loader_hand_over_frame(out, &c->frame0, last_call, c->streaming)) {
        util_set_error("out of memory for the first frame");
        return LOAD_ERROR;
    }

    if (info) {
        info->index    = 0;
        info->delay_ms = 0;
    }
    return LOAD_OK;
}

void dec_raw_close(LoaderCtx* ctx_)
{
    raw_release((RawCtx*)ctx_);
}
