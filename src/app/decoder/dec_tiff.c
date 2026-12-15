#include "../definc.h"

#include "dec_tiff.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <io.h>
#include <sys/stat.h>

#include "../../external/libtiff/include/tiffio.h"

#include "dec_raw.h"

#include "../util.h"
#include "../image.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   libtiff, delivering every page as 8-bit BGRA. The file is read through the
   handle the probe opened: libtiff's read/seek callbacks go to the ByteSource,
   so the cancel predicate is consulted at every read. Each directory of the
   file is a page; a page is a frame held forever, so playback never advances on
   its own. A file libtiff cannot read is handed to libraw, which covers the
   pages libtiff's RGBA reader rejects. doc/decoders.md.
   -------------------------------------------------------------------------- */

typedef struct TiffCtx {
    ByteSource    src;             /* [0..1] [owned] the handle the probe opened; NULL once libraw took the stream over */
    Application*  app;             /* [1..1] [const] the app its Images are booked on */
    TIFF*         tif;             /* [0..1] [owned] the open libtiff handle; NULL once libraw took the file over */
    LoaderCtx*    raw;             /* [0..1] [owned] the libraw sub-decoder every call goes through once it is open */
    char*         raw_error;       /* [0..1] [owned] the libtiff message of the page that sent the file to libraw; set when libraw cannot read it either */
    int           frames;          /* directories in the file, 1 for a still */
    bool          streaming;       /* LoaderOptions.stream_frames */
    int           cursor;          /* the page frame0 holds; -1 before the first */
    Image         frame0;          /* [owned] frame 0, kept until handed over */
    CancelCheckFn cancel;          /* [0..1] the predicate of the call in flight */
    void*         cancel_cookie;
    bool          cancelled;       /* the predicate answered inside libtiff's read */
    char*         library_error;   /* [0..1] [owned] the last message libtiff reported */
} TiffCtx;

static const char* tiff_lib_error(const TiffCtx* c, const char* fallback)
{
    return c->library_error ? c->library_error : fallback;
}

/* libtiff reports faults through these; the message is kept for the error view. */
static void tiff_note_error(thandle_t handle, const char* module, const char* fmt, va_list ap)
{
    TiffCtx* c = (TiffCtx*)handle;
    if (!c) return;
    char* text = heap_format_v(fmt, ap);
    free(c->library_error);
    c->library_error = text;
}

static void tiff_note_warning(thandle_t handle, const char* module, const char* fmt, va_list ap)
{
    (void)handle; (void)module; (void)fmt; (void)ap;
}

/* Bytes of the file behind the handle. */
static toff_t tiff_file_size(TiffCtx* c)
{
    if (!c->src.file) return 0;
    struct _stat st;
    if (_fstat(_fileno(c->src.file), &st) != 0) return 0;
    return (toff_t)st.st_size;
}

static tmsize_t tiff_read(thandle_t handle, void* dst, tmsize_t n)
{
    TiffCtx* c = (TiffCtx*)handle;
    if (n <= 0) return 0;
    if (c->cancel && c->cancel(c->cancel_cookie)) { c->cancelled = true; return 0; }
    return (tmsize_t)source_read(&c->src, dst, (size_t)n);
}

static tmsize_t tiff_write(thandle_t handle, void* src, tmsize_t n)
{
    (void)handle; (void)src; (void)n;
    return 0;   /* the viewer never writes */
}

static toff_t tiff_seek(thandle_t handle, toff_t offset, int whence)
{
    TiffCtx* c = (TiffCtx*)handle;
    if (c->cancel && c->cancel(c->cancel_cookie)) { c->cancelled = true; return (toff_t)-1; }

    long long target;
    switch (whence) {
        case SEEK_SET: target = (long long)offset; break;
        case SEEK_CUR: target = source_pos(&c->src) + (long long)offset; break;
        case SEEK_END: target = (long long)tiff_file_size(c) + (long long)offset; break;
        default:       return (toff_t)-1;
    }
    if (target < 0 || !source_seek(&c->src, target)) return (toff_t)-1;
    return (toff_t)target;
}

static toff_t tiff_size(thandle_t handle)
{
    return tiff_file_size((TiffCtx*)handle);
}

static int tiff_close(thandle_t handle)
{
    (void)handle;
    return 0;   /* the source is closed by the context, not by libtiff */
}

static void tiff_release(TiffCtx* c)
{
    app_assert(c != NULL);
    if (c->tif) TIFFClose(c->tif);
    if (c->raw) dec_raw_close(c->raw);
    source_close(&c->src);
    image_fini(&c->frame0);
    free(c->library_error);
    free(c->raw_error);
    free(c);
}

/* libtiff reads the directories of files it cannot rasterise - 12-bit samples,
   for instance - and libraw does read those. The stream is rewound and handed
   to libraw; every later call then goes through the sub-decoder.
   `tiff_error` is the message the failing libtiff call left in the error slot.
   When libraw fails too, that message is put back, so a failed attempt leaves no
   trace of libraw. Returns LOAD_OK once the sub-decoder is live. */
static LoadStatus tiff_take_raw(TiffCtx* c, const char* tiff_error, LoaderInfo* info,
                                CancelCheckFn cancel, void* cancel_cookie)
{
    app_assert(c != NULL);
    app_assert(tiff_error != NULL);
    if (c->raw) return LOAD_OK;

    char* tiff_message = heap_strdup(tiff_error);
    if (!tiff_message) return LOAD_ERROR;

    LoadStatus st = LOAD_ERROR;
    if (source_seek(&c->src, 0)) {
        LoaderOptions opts;
        opts.app          = c->app;
        opts.stream_frames = c->streaming;

        LoaderInfo raw_info;
        st = dec_raw_open(&c->src, &opts, cancel, cancel_cookie, &c->raw, &raw_info);
        memset(&c->src, 0, sizeof(c->src));   /* libraw owns the handle from here on */

        if (st == LOAD_OK) {
            if (c->tif) { TIFFClose(c->tif); c->tif = NULL; }
            c->frames = raw_info.frames;
            c->cursor = -1;
            if (info) *info = raw_info;
        } else {
            c->raw = NULL;
            free(c->raw_error);
            c->raw_error = tiff_message;      /* libtiff has no handle left either */
            tiff_message = NULL;
            if (st == LOAD_ERROR) util_set_error("%s", c->raw_error);
        }
    }

    free(tiff_message);
    return st;
}

/* libtiff has no handle left and libraw could not read the file either: every
   call reports the libtiff message that started the attempt. */
static LoadStatus tiff_dead_end(TiffCtx* c)
{
    app_assert(c != NULL);
    util_set_error("%s", c->raw_error ? c->raw_error : "the TIFF cannot be read");
    return LOAD_ERROR;
}

/* The declared size of directory `page`; false when it holds no geometry. */
static bool tiff_page_size(TiffCtx* c, int page, int* w, int* h)
{
    app_assert(c != NULL);
    app_assert(w != NULL);
    app_assert(h != NULL);

    if (c->cancel && c->cancel(c->cancel_cookie)) { c->cancelled = true; return false; }
    if (!TIFFSetDirectory(c->tif, (tdir_t)page)) return false;

    uint32_t wide = 0, high = 0;
    TIFFGetFieldDefaulted(c->tif, TIFFTAG_IMAGEWIDTH,  &wide);
    TIFFGetFieldDefaulted(c->tif, TIFFTAG_IMAGELENGTH, &high);
    if (wide == 0 || high == 0) return false;

    *w = (int)wide;
    *h = (int)high;
    return true;
}

/* Directory `page` as BGRA pixels in `out`. */
static LoadStatus tiff_page_decode(TiffCtx* c, int page, Image* out)
{
    app_assert(c != NULL);
    app_assert(out != NULL);

    if (c->cancel && c->cancel(c->cancel_cookie)) return LOAD_CANCELLED;

    int w = 0, h = 0;
    if (!tiff_page_size(c, page, &w, &h)) {
        if (c->cancelled) return LOAD_CANCELLED;
        util_set_error("libtiff could not read page %d of the TIFF: %s",
                       page, tiff_lib_error(c, "the directory holds no image size"));
        return LOAD_ERROR;
    }

    size_t pixels = (size_t)w * (size_t)h;
    uint32_t* raster = (uint32_t*)heap_alloc(pixels * 4);
    if (!raster) {
        util_set_error("out of memory for the TIFF page %dx%d", w, h);
        return LOAD_ERROR;
    }

    if (!TIFFReadRGBAImageOriented(c->tif, (uint32_t)w, (uint32_t)h, raster,
                                   ORIENTATION_TOPLEFT, 1)) {
        free(raster);
        if (c->cancelled) return LOAD_CANCELLED;
        util_set_error("libtiff could not decode the TIFF page: %s",
                       tiff_lib_error(c, "the page cannot be read as an image"));
        return LOAD_ERROR;
    }

    /* libtiff hands out R in the low byte; BGRA is the DIB order. */
    alpha_state opaque = ALPHA_NO;
    for (int y = 0; y < h; ++y) {
        if (c->cancel && c->cancel(c->cancel_cookie)) {
            free(raster);
            return LOAD_CANCELLED;
        }
        for (int x = 0; x < w; ++x) {
            size_t i = (size_t)y * (size_t)w + (size_t)x;
            uint32_t v = raster[i];
            uint32_t r = v & 0xFFu, g = (v >> 8) & 0xFFu, b = (v >> 16) & 0xFFu, a = (v >> 24) & 0xFFu;
            if (a < 255u) opaque = ALPHA_YES;
            raster[i] = b | (g << 8) | (r << 16) | (a << 24);
        }
    }

    if (!image_set(out, w, h, (unsigned char*)raster, opaque)) {
        util_set_error("out of memory for the TIFF page %dx%d", w, h);
        return LOAD_ERROR;
    }
    return LOAD_OK;
}

LoadStatus dec_tiff_open(ByteSource* src, const LoaderOptions* opts,
                         CancelCheckFn cancel, void* cancel_cookie,
                         LoaderCtx** ctx, LoaderInfo* info)
{
    app_assert(src != NULL);
    app_assert(ctx != NULL);
    app_assert(info != NULL);

    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    TiffCtx* c = (TiffCtx*)heap_alloc_zero(sizeof(TiffCtx));
    if (!c) {
        util_set_error("out of memory for the TIFF context");
        return LOAD_ERROR;
    }
    c->src       = *src;
    c->app       = opts ? opts->app : NULL;
    c->streaming = opts ? opts->stream_frames : true;
    c->cursor    = -1;
    c->cancel    = cancel;
    c->cancel_cookie = cancel_cookie;
    image_init(&c->frame0, c->app);

    /* Library messages reach the context instead of stderr. */
    TIFFSetErrorHandler(NULL);
    TIFFSetWarningHandler(NULL);
    TIFFSetErrorHandlerExt(tiff_note_error);
    TIFFSetWarningHandlerExt(tiff_note_warning);

    /* libtiff reads through the callbacks; NULL map/unmap means "no mapping". */
    c->tif = TIFFClientOpen("media", "r", (thandle_t)c,
                            tiff_read, tiff_write, tiff_seek, tiff_close, tiff_size,
                            NULL, NULL);
    if (!c->tif) {
        if (c->cancelled) {
            tiff_release(c);
            return LOAD_CANCELLED;
        }
        util_set_error("libtiff could not read the TIFF header: %s",
                       tiff_lib_error(c, "the file is not a TIFF"));
        if (tiff_take_raw(c, util_last_error(), info, cancel, cancel_cookie) == LOAD_OK) {
            *ctx = (LoaderCtx*)c;
            return LOAD_OK;
        }
        tiff_release(c);
        return LOAD_ERROR;
    }

    int dirs = (int)TIFFNumberOfDirectories(c->tif);
    if (dirs <= 0) {
        util_set_error("libtiff could not read the TIFF directories: %s",
                       tiff_lib_error(c, "the file holds no image directory"));
        if (tiff_take_raw(c, util_last_error(), info, cancel, cancel_cookie) == LOAD_OK) {
            *ctx = (LoaderCtx*)c;
            return LOAD_OK;
        }
        tiff_release(c);
        return LOAD_ERROR;
    }

    int widest = 0, tallest = 0;
    for (int i = 0; i < dirs; ++i) {
        int w = 0, h = 0;
        if (!tiff_page_size(c, i, &w, &h)) {
            if (c->cancelled) {
                tiff_release(c);
                return LOAD_CANCELLED;
            }
            util_set_error("libtiff could not read page %d of the TIFF: %s",
                           i, tiff_lib_error(c, "the directory holds no image size"));
            if (tiff_take_raw(c, util_last_error(), info, cancel, cancel_cookie) == LOAD_OK) {
                *ctx = (LoaderCtx*)c;
                return LOAD_OK;
            }
            tiff_release(c);
            return LOAD_ERROR;
        }
        if (w > widest)  widest  = w;
        if (h > tallest) tallest = h;
    }

    if (cancel && cancel(cancel_cookie)) {
        tiff_release(c);
        return LOAD_CANCELLED;
    }

    c->frames = dirs;

    info->width    = widest;
    info->height   = tallest;
    info->frames   = dirs;
    info->loops    = 1;
    info->can_seek = c->src.seekable;   /* pages are reached through the file's directories */

    *ctx = (LoaderCtx*)c;
    return LOAD_OK;
}

/* The page libtiff could not decode, decoded by a libraw sub-decoder opened in
   the same call. The error slot keeps the libtiff message whenever libraw fails
   in this call. */
static LoadStatus tiff_first_through_raw(TiffCtx* c, Image* out, bool last_call,
                                         FrameInfo* info,
                                         CancelCheckFn cancel, void* cancel_cookie)
{
    app_assert(c != NULL);
    app_assert(out != NULL);

    char* tiff_error = heap_strdup(util_last_error());
    if (!tiff_error) return LOAD_ERROR;

    LoadStatus st = tiff_take_raw(c, tiff_error, NULL, cancel, cancel_cookie);
    if (st == LOAD_OK) {
        st = dec_raw_first(c->raw, out, last_call, info, cancel, cancel_cookie);
        if (st == LOAD_ERROR) util_set_error("%s", tiff_error);
    }

    free(tiff_error);
    return st;
}

LoadStatus dec_tiff_first(LoaderCtx* ctx_, Image* out, bool last_call, FrameInfo* info,
                          CancelCheckFn cancel, void* cancel_cookie)
{
    TiffCtx* c = (TiffCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);
    c->cancel = cancel;
    c->cancel_cookie = cancel_cookie;
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;
    if (c->raw) return dec_raw_first(c->raw, out, last_call, info, cancel, cancel_cookie);
    if (!c->tif) return tiff_dead_end(c);

    if (c->cursor != 0 || !image_is_valid(&c->frame0)) {
        LoadStatus st = tiff_page_decode(c, 0, &c->frame0);
        if (st != LOAD_OK) {
            /* A single page libtiff cannot rasterise is handed to libraw in the
               same call; if libraw fails too, the libtiff message stands. */
            if (st == LOAD_ERROR && c->frames == 1)
                st = tiff_first_through_raw(c, out, last_call, info, cancel, cancel_cookie);
            return st;
        }
        c->cursor = 0;
    }

    if (!loader_hand_over_frame(out, &c->frame0, last_call, c->streaming)) {
        util_set_error("out of memory for the first TIFF page");
        return LOAD_ERROR;
    }

    if (info) {
        info->index    = 0;
        info->delay_ms = FRAME_DELAY_FOREVER;
    }
    return LOAD_OK;
}

LoadStatus dec_tiff_next(LoaderCtx* ctx_, Image* inout, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie)
{
    TiffCtx* c = (TiffCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(inout != NULL);
    c->cancel = cancel;
    c->cancel_cookie = cancel_cookie;

    if (c->raw) return LOAD_END;   /* libraw hands a single frame */
    if (!c->tif) return tiff_dead_end(c);

    int index = c->cursor + 1;
    if (index >= c->frames) return LOAD_END;

    LoadStatus st = tiff_page_decode(c, index, inout);
    if (st != LOAD_OK) return st;

    c->cursor = index;
    if (info) {
        info->index    = index;
        info->delay_ms = FRAME_DELAY_FOREVER;
    }
    return LOAD_OK;
}

LoadStatus dec_tiff_seek(LoaderCtx* ctx_, int frame_index, Image* out, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie)
{
    TiffCtx* c = (TiffCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);
    c->cancel = cancel;
    c->cancel_cookie = cancel_cookie;
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    if (c->raw) return dec_raw_first(c->raw, out, true, info, cancel, cancel_cookie);
    if (!c->tif) return tiff_dead_end(c);

    if (frame_index < 0 || frame_index >= c->frames) {
        util_set_error("TIFF page %d is out of range: the file has %d",
                       frame_index, c->frames);
        return LOAD_ERROR;
    }

    if (c->raw) return dec_raw_first(c->raw, out, true, info, cancel, cancel_cookie);

    LoadStatus st = tiff_page_decode(c, frame_index, out);
    if (st != LOAD_OK) return st;

    c->cursor = frame_index;
    if (info) {
        info->index    = frame_index;
        info->delay_ms = FRAME_DELAY_FOREVER;
    }
    return LOAD_OK;
}

void dec_tiff_close(LoaderCtx* ctx_)
{
    tiff_release((TiffCtx*)ctx_);
}
