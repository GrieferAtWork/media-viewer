#include "../definc.h"

#include "dec_lerc.h"

#include <string.h>

/* liblerc.lib is linked statically, so Lerc_c_api.h's prototypes must stay
   plain: LERC_STATIC is what removes the dllimport decoration. The same define
   is passed to the library by src\external\liblerc\build.bat. */
#ifndef LERC_STATIC
#define LERC_STATIC
#endif
#include "../../external/liblerc/include/Lerc_c_api.h"

#include "../util.h"
#include "../image.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
    liblerc (Lerc 4.3.1): the file is read whole into memory, lerc_getBlobInfo
    reads the blob header and lerc_decode fills a raw array of the blob's own
    data type, which is turned into 8-bit BGRA. One blob is one image, so
    playback never advances on its own. doc/decoders.md.
    -------------------------------------------------------------------------- */

#define LERC_READ_BLOCK 4096

/* Data types of a blob's values (Lerc_types.h, DataType). */
enum LercDataType {
    LERC_DT_CHAR   = 0,
    LERC_DT_BYTE   = 1,
    LERC_DT_SHORT  = 2,
    LERC_DT_USHORT = 3,
    LERC_DT_INT    = 4,
    LERC_DT_UINT   = 5,
    LERC_DT_FLOAT  = 6,
    LERC_DT_DOUBLE = 7
};

/* The blob info array lerc_getBlobInfo fills (Lerc_types.h, InfoArrOrder). */
enum LercInfoField {
    LERC_INFO_VERSION     = 0,
    LERC_INFO_DATATYPE    = 1,
    LERC_INFO_DEPTH       = 2,
    LERC_INFO_COLS        = 3,
    LERC_INFO_ROWS        = 4,
    LERC_INFO_BANDS       = 5,
    LERC_INFO_VALID_PIXELS= 6,
    LERC_INFO_BLOB_SIZE   = 7,
    LERC_INFO_MASKS       = 8,
    LERC_INFO_DEPTH_AGAIN = 9,
    LERC_INFO_USES_NODATA = 10
};

/* Status codes (Lerc_types.h, ErrCode). */
enum LercErrCode {
    LERC_ERR_OK              = 0,
    LERC_ERR_FAILED          = 1,
    LERC_ERR_WRONG_PARAM     = 2,
    LERC_ERR_BUFFER_TOO_SMALL= 3,
    LERC_ERR_NAN             = 4,
    LERC_ERR_HAS_NO_DATA     = 5,
    LERC_ERR_DIMENSIONS      = 6
};

typedef struct LercCtx {
    ByteSource    src;            /* [owned] the handle the probe opened */
    Application*  app;            /* [1..1] [const] the app its Images are booked on */
    bool          streaming;      /* LoaderOptions.stream_frames */
    Image         frame0;         /* [owned] the decoded image, kept until handed over */
    CancelCheckFn cancel;         /* [0..1] the predicate of the call in flight */
    void*         cancel_cookie;
} LercCtx;

static void lerc_release(LercCtx* c)
{
    app_assert(c != NULL);
    source_close(&c->src);
    image_fini(&c->frame0);
    free(c);
}

static const char* lerc_status_text(lerc_status st)
{
    switch ((int)st) {
        case LERC_ERR_FAILED:           return "the blob is malformed or truncated";
        case LERC_ERR_WRONG_PARAM:      return "the blob header holds parameters liblerc cannot use";
        case LERC_ERR_BUFFER_TOO_SMALL: return "the blob's output buffer is too small";
        case LERC_ERR_NAN:              return "the blob carries NaN values";
        case LERC_ERR_HAS_NO_DATA:      return "the blob mixes valid and invalid values inside one pixel";
        case LERC_ERR_DIMENSIONS:       return "the blob's dimensions are too large";
        default:                        return "the blob is invalid";
    }
}

/* The whole file into `out`. 1: read; 0: failed (reason in the last-error slot);
   -1: cancelled. */
static int lerc_read_all(ByteSource* src, Buf* out,
                         CancelCheckFn cancel, void* cancel_cookie)
{
    unsigned char block[LERC_READ_BLOCK];
    size_t got   = 0;
    size_t total = 0;

    buf_init(out);
    while ((got = source_read(src, block, sizeof block)) > 0) {
        if (cancel && cancel(cancel_cookie)) { buf_free(out); return -1; }
        if (total + got > (size_t)0xFFFFFFFFu) {
            buf_free(out);
            util_set_error("the Lerc file is too large to decode");
            return 0;
        }
        if (!buf_reserve(out, total + got)) {
            buf_free(out);
            util_set_error("the Lerc file is too large to hold in memory");
            return 0;
        }
        buf_append(out, block, got);
        total += got;
    }

    if (total == 0) {
        buf_free(out);
        util_set_error("the Lerc file is empty");
        return 0;
    }
    return 1;
}

/* Bytes per value of a blob's data type. */
static size_t lerc_elem_size(unsigned int dt)
{
    switch (dt) {
        case LERC_DT_CHAR:  return sizeof(signed char);
        case LERC_DT_BYTE:  return sizeof(unsigned char);
        case LERC_DT_SHORT: return sizeof(short);
        case LERC_DT_USHORT:return sizeof(unsigned short);
        case LERC_DT_INT:   return sizeof(int);
        case LERC_DT_UINT:  return sizeof(unsigned int);
        case LERC_DT_FLOAT: return sizeof(float);
        case LERC_DT_DOUBLE:return sizeof(double);
        default:            return 0;
    }
}

/* One value of the decoded array as a double. */
static double lerc_value(const unsigned char* p, unsigned int dt)
{
    switch (dt) {
        case LERC_DT_CHAR:  return (double)*(const signed char*)p;
        case LERC_DT_BYTE:  return (double)*(const unsigned char*)p;
        case LERC_DT_SHORT: return (double)*(const short*)p;
        case LERC_DT_USHORT:return (double)*(const unsigned short*)p;
        case LERC_DT_INT:   return (double)*(const int*)p;
        case LERC_DT_UINT:  return (double)*(const unsigned int*)p;
        case LERC_DT_FLOAT: return (double)*(const float*)p;
        default:            return (double)*(const double*)p;
    }
}

/* 8 bits per sample: an 8-bit data type already is one (a signed char keeps its
   bit pattern); every wider type is scaled from the blob's own value range. */
static unsigned char lerc_sample(double v, double zMin, double zMax, unsigned int dt)
{
    if (dt == LERC_DT_CHAR || dt == LERC_DT_BYTE)
        return (unsigned char)(int)v;

    if (zMax <= zMin) return v > 0.0 ? 255 : 0;      /* a flat image: one value */

    double s = (v - zMin) * 255.0 / (zMax - zMin) + 0.5;
    if (s < 0.0)   s = 0.0;
    if (s > 255.0) s = 255.0;
    return (unsigned char)s;
}

/* Position of component `k` of pixel `px` in the decoded array: each band holds
   its own run of pixels, inside a pixel the depth values are adjacent. */
static size_t lerc_index(size_t px, int k, int depth, size_t pixels)
{
    return ((size_t)(k / depth) * pixels + px) * (size_t)depth + (size_t)(k % depth);
}

/* The value range of the decoded array, over the pixels its mask marks valid. */
static void lerc_data_range(const unsigned char* raw, size_t pixels, int values, int depth,
                            size_t elem, unsigned int dt,
                            const unsigned char* valid, int masks,
                            double* out_min, double* out_max)
{
    double lo = 0.0, hi = 0.0;
    bool seen = false;

    for (size_t px = 0; px < pixels; ++px) {
        bool marked_valid = true;
        for (int m = 0; m < masks; ++m)
            if (!valid[(size_t)m * pixels + px]) { marked_valid = false; break; }
        if (!marked_valid) continue;

        for (int k = 0; k < values; ++k) {
            double v = lerc_value(raw + lerc_index(px, k, depth, pixels) * elem, dt);
            if (!seen) { lo = hi = v; seen = true; }
            else if (v < lo) lo = v;
            else if (v > hi) hi = v;
        }
    }

    *out_min = lo;
    *out_max = hi;
}

/* The blob's values as a BGRA raster. */
static LoadStatus lerc_raster(const unsigned char* blob, size_t blob_size,
                              LercCtx* c, Image* out)
{
    app_assert(blob != NULL);
    app_assert(c != NULL);
    app_assert(out != NULL);

    unsigned int info[11];
    memset(info, 0, sizeof info);

    /* The data range is not requested: it is absent in older blobs, so the
       decoded values themselves set the scale. */
    lerc_status st = lerc_getBlobInfo(blob, (unsigned int)blob_size, info, NULL,
                                     (int)countof(info), 0);
    if (st != LERC_ERR_OK) {
        util_set_error("liblerc could not read the Lerc blob header: %s",
                       lerc_status_text(st));
        return LOAD_ERROR;
    }

    int cols  = (int)info[LERC_INFO_COLS];
    int rows  = (int)info[LERC_INFO_ROWS];
    int depth = (int)info[LERC_INFO_DEPTH];
    int bands = (int)info[LERC_INFO_BANDS];
    int masks = (int)info[LERC_INFO_MASKS];
    unsigned int dt = info[LERC_INFO_DATATYPE];

    if (cols <= 0 || rows <= 0) {
        util_set_error("liblerc read the Lerc image as %dx%d", cols, rows);
        return LOAD_ERROR;
    }
    if (depth <= 0 || bands <= 0 || masks < 0 || masks > bands) {
        util_set_error("liblerc read the Lerc blob with %d values per pixel in %d bands",
                       depth, bands);
        return LOAD_ERROR;
    }

    int values = depth * bands;
    if (values != 1 && values != 3 && values != 4) {
        util_set_error("liblerc read the Lerc image with %d values per pixel; 1, 3 and 4 are decoded",
                       values);
        return LOAD_ERROR;
    }

    size_t elem  = lerc_elem_size(dt);
    size_t pixels = (size_t)cols * (size_t)rows;
    if (elem == 0 || pixels > SIZE_MAX / (size_t)values / elem) {
        util_set_error("liblerc read the Lerc image as %dx%d with %d values per pixel",
                       cols, rows, values);
        return LOAD_ERROR;
    }

    if (c->cancel && c->cancel(c->cancel_cookie)) return LOAD_CANCELLED;

    unsigned char* raw = (unsigned char*)heap_alloc_zero(pixels * (size_t)values * elem);
    if (!raw) {
        util_set_error("out of memory for the Lerc image %dx%d", cols, rows);
        return LOAD_ERROR;
    }

    unsigned char* valid = NULL;
    if (masks > 0) {
        valid = (unsigned char*)heap_alloc_zero(pixels * (size_t)masks);
        if (!valid) {
            free(raw);
            util_set_error("out of memory for the Lerc image %dx%d", cols, rows);
            return LOAD_ERROR;
        }
    }

    st = lerc_decode(blob, (unsigned int)blob_size, masks, valid,
                     depth, cols, rows, bands, dt, raw);
    if (st != LERC_ERR_OK) {
        free(raw);
        free(valid);
        util_set_error("liblerc could not decode the Lerc blob: %s",
                       lerc_status_text(st));
        return LOAD_ERROR;
    }

    unsigned char* raster = (unsigned char*)heap_alloc(pixels * 4);
    if (!raster) {
        free(raw);
        free(valid);
        util_set_error("out of memory for the Lerc image %dx%d", cols, rows);
        return LOAD_ERROR;
    }

    /* The blob's own decoded values set the scale: a wider data type is mapped
       from its range to 0..255. */
    double comp_lo[4], comp_hi[4];
    lerc_data_range(raw, pixels, values, depth, elem, dt, valid, masks, comp_lo, comp_hi);

    alpha_state alpha = ALPHA_NO;

    for (int y = 0; y < rows; ++y) {
        if (c->cancel && c->cancel(c->cancel_cookie)) {
            free(raster);
            free(raw);
            free(valid);
            return LOAD_CANCELLED;
        }

        for (int x = 0; x < cols; ++x) {
            size_t px = (size_t)y * (size_t)cols + (size_t)x;
            double comp[4] = { 0.0, 0.0, 0.0, 0.0 };

            for (int k = 0; k < values; ++k)
                comp[k] = lerc_value(raw + lerc_index(px, k, depth, pixels) * elem, dt);

            bool valid_px = true;
            for (int m = 0; m < masks; ++m)
                if (!valid[(size_t)m * pixels + px]) { valid_px = false; break; }

            unsigned char r, g, b, a;
            if (values == 1) {
                r = g = b = lerc_sample(comp[0], comp_lo[0], comp_hi[0], dt);
                a = 255;
            } else {
                r = lerc_sample(comp[0], comp_lo[0], comp_hi[0], dt);
                g = lerc_sample(comp[1], comp_lo[1], comp_hi[1], dt);
                b = lerc_sample(comp[2], comp_lo[2], comp_hi[2], dt);
                a = (values == 4) ? lerc_sample(comp[3], comp_lo[3], comp_hi[3], dt) : 255;
            }
            if (!valid_px) { r = 0; g = 0; b = 0; a = 0; }

            if (a < 255) alpha = ALPHA_YES;

            size_t i = px * 4;
            raster[i]     = b;
            raster[i + 1] = g;
            raster[i + 2] = r;
            raster[i + 3] = a;
        }
    }

    free(raw);
    free(valid);

    if (!image_set(out, cols, rows, raster, alpha)) {
        util_set_error("out of memory for the Lerc image %dx%d", cols, rows);
        return LOAD_ERROR;
    }
    return LOAD_OK;
}

LoadStatus dec_lerc_open(ByteSource* src, const LoaderOptions* opts,
                         CancelCheckFn cancel, void* cancel_cookie,
                         LoaderCtx** ctx, LoaderInfo* info)
{
    app_assert(src != NULL);
    app_assert(ctx != NULL);
    app_assert(info != NULL);

    *ctx = NULL;
    memset(info, 0, sizeof(*info));

    LercCtx* c = (LercCtx*)heap_alloc_zero(sizeof(LercCtx));
    if (!c) {
        util_set_error("out of memory for the Lerc context");
        return LOAD_ERROR;
    }
    c->src           = *src;
    c->app           = opts ? opts->app : NULL;
    c->streaming     = opts ? opts->stream_frames : true;
    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;
    image_init(&c->frame0, c->app);

    if (cancel && cancel(cancel_cookie)) { lerc_release(c); return LOAD_CANCELLED; }

    Buf blob;
    int rd = lerc_read_all(&c->src, &blob, cancel, cancel_cookie);
    if (rd != 1) {
        lerc_release(c);
        return (rd == 0) ? LOAD_ERROR : LOAD_CANCELLED;
    }

    LoadStatus st = lerc_raster(blob.data, blob.len, c, &c->frame0);
    buf_free(&blob);
    if (st != LOAD_OK) { lerc_release(c); return st; }

    info->width    = c->frame0.w;
    info->height   = c->frame0.h;
    info->frames   = 1;
    info->loops    = 1;
    info->can_seek = c->src.seekable;

    *ctx = (LoaderCtx*)c;
    return LOAD_OK;
}

LoadStatus dec_lerc_first(LoaderCtx* ctx_, Image* out, bool last_call, FrameInfo* info,
                          CancelCheckFn cancel, void* cancel_cookie)
{
    LercCtx* c = (LercCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);
    c->cancel = cancel;
    c->cancel_cookie = cancel_cookie;
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    if (!loader_hand_over_frame(out, &c->frame0, last_call, c->streaming)) {
        util_set_error("out of memory for the first Lerc frame");
        return LOAD_ERROR;
    }

    if (info) {
        info->index    = 0;
        info->delay_ms = FRAME_DELAY_FOREVER;
    }
    return LOAD_OK;
}

void dec_lerc_close(LoaderCtx* ctx_)
{
    lerc_release((LercCtx*)ctx_);
}
