#include "../definc.h"

#include "dec_sgi.h"

#include <limits.h>
#include <string.h>

#include "../util.h"
#include "../image.h"
#include "../pixel.h"    /* pixel_bgra */
#include "../loader.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
 * Silicon Graphics Image (SGI, "RGB"): a 512-byte header, then one picture.
 * Every multi-byte value - header fields, samples, run-length tokens - is big
 * endian. The planes follow one another (never interleaved): plane 0 red,
 * plane 1 green, plane 2 blue, plane 3 alpha. Inside a plane the scanlines run
 * bottom row first, samples left to right. Samples are unsigned; a 2-byte
 * sample is reduced to 8 bits by integer division by 257. doc/decoders/sgi.md.
 * -------------------------------------------------------------------------- */

#define SGI_HEADER_BYTES  512
#define SGI_MAGIC         0x01DA
#define SGI_TOKEN_MASK    0x7F      /* sample count of a run-length token */
#define SGI_TOKEN_LITERAL 0x80      /* set: the samples follow the token */
#define SGI_MAX_RUN       127       /* a token counts at most this many samples */
#define SGI_NAME_BYTES    80        /* the image name at offset 24 */

typedef struct SgiHead {
    int storage;      /* 0 uncompressed, 1 run-length encoded */
    int bpc;          /* bytes per sample: 1 or 2 */
    int dim;          /* 1, 2 or 3 */
    int width;        /* xsize */
    int height;       /* ysize, or 1 when dim is 1 */
    int planes;       /* zsize for dim 3, one plane for dim 1 and 2 */
} SgiHead;

typedef struct SgiCtx {
    ByteSource       src;         /* [owned] the handle the probe opened */
    Application*     app;         /* [1..1] [const] the app its Images are booked on */
    bool             streaming;   /* LoaderOptions.stream_frames */
    SgiHead          head;        /* [const] the checked header */
    long long        first_block; /* 512 for a plain picture; 512 + 8 * planes * height
                                   * for a run-length one */
    unsigned char*   block;       /* [1..1] [owned] one scanline's run-length bytes */
    size_t           block_cap;   /* 4 * width + 10 */
    Image            frame0;      /* [owned] the picture, kept until handed over */
    bool            decoded;      /* frame0 holds the picture */
} SgiCtx;

static unsigned be16(const unsigned char* p)
{
    return ((unsigned)p[0] << 8) | (unsigned)p[1];
}

static unsigned be32(const unsigned char* p)
{
    return ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) |
           ((unsigned)p[2] << 8)  | (unsigned)p[3];
}

/* A 2-byte sample is unsigned and runs from 0 to 65535; dividing by 257 maps
 * both ends onto 0 and 255. */
static unsigned char sgi_sample(const unsigned char* p, int bpc)
{
    app_assert(p != NULL);
    app_assert(bpc == 1 || bpc == 2);
    if (bpc == 1) return p[0];
    return (unsigned char)(be16(p) / 257u);
}

/* The 512-byte header, checked field by field. false with the reason in the
 * thread's last error. */
static bool sgi_head_parse(const unsigned char* h, SgiHead* out)
{
    app_assert(h != NULL);
    app_assert(out != NULL);

    if (be16(h) != SGI_MAGIC) {
        util_set_error("the sgi magic is %02x %02x; 01 DA is expected at the start",
                       h[0], h[1]);
        return false;
    }

    int storage = h[2];
    if (storage != 0 && storage != 1) {
        util_set_error("the sgi storage method is %d; 0 (uncompressed) and 1 "
                       "(run-length encoded) are read", storage);
        return false;
    }

    int bpc = h[3];
    if (bpc != 1 && bpc != 2) {
        util_set_error("the sgi sample size is %d bytes; 1 and 2 are read", bpc);
        return false;
    }

    int dim = (int)be16(h + 4);
    if (dim != 1 && dim != 2 && dim != 3) {
        util_set_error("the sgi dimension is %d; 1, 2 and 3 are read", dim);
        return false;
    }

    int xsize = (int)be16(h + 6);
    int ysize = (int)be16(h + 8);
    int zsize = (int)be16(h + 10);

    unsigned colormap = be32(h + 104);
    if (colormap != 0) {
        util_set_error("the sgi pixel kind is %u; only plain pixel data (0) is read - "
                       "%u (dithered packed RGB), 2 (palette indices) and 3 (palette only) "
                       "are not", colormap, colormap);
        return false;
    }

    int planes;
    if (dim == 3) {
        if (zsize != 1 && zsize != 3 && zsize != 4) {
            util_set_error("the sgi picture declares %d planes; 1, 3 and 4 are read", zsize);
            return false;
        }
        planes = zsize;
    } else {
        if (zsize != 1) {
            util_set_error("the sgi picture of dimension %d declares %d planes; "
                           "it holds one plane", dim, zsize);
            return false;
        }
        planes = 1;
    }

    if (xsize == 0) {
        util_set_error("the sgi width is 0");
        return false;
    }
    if (ysize == 0 && dim != 1) {
        util_set_error("the sgi height is 0");
        return false;
    }

    out->storage = storage;
    out->bpc     = bpc;
    out->dim     = dim;
    out->width   = xsize;
    out->height  = dim == 1 ? 1 : ysize;
    out->planes  = planes;
    return true;
}

/* One scanline's run-length bytes decoded into `samples`, exactly `width` of
 * them. false with the reason recorded. */
static bool sgi_rle_scanline(const unsigned char* block, size_t len, int bpc, int width,
                             unsigned char* samples)
{
    app_assert(block != NULL);
    app_assert(samples != NULL);

    size_t at = 0;
    int filled = 0;

    while (filled < width) {
        unsigned token;
        if (bpc == 1) {
            if (at >= len) {
                util_set_error("the sgi scanline ends after %d of its %d samples: "
                               "its %u bytes are used up", filled, width, (unsigned)len);
                return false;
            }
            token = block[at++];
        } else {
            if (at + 2 > len) {
                util_set_error("the sgi scanline ends after %d of its %d samples: its "
                               "%u bytes hold no token left", filled, width, (unsigned)len);
                return false;
            }
            token = be16(block + at);
            at += 2;
        }

        unsigned count = token & SGI_TOKEN_MASK;
        bool literal   = (token & SGI_TOKEN_LITERAL) != 0;

        if (count == 0) {
            util_set_error("the sgi scanline ends after %d of its %d samples: a "
                           "terminator follows", filled, width);
            return false;
        }
        if (count > (unsigned)(width - filled)) {
            util_set_error("the sgi scanline runs %u samples at sample %d, past its "
                           "%d samples", count, filled, width);
            return false;
        }

        if (literal) {
            size_t need = (size_t)count * (size_t)bpc;
            if (at + need > len) {
                util_set_error("the sgi scanline's literal run of %u samples at sample %d "
                               "runs past its %u bytes", count, filled, (unsigned)len);
                return false;
            }
            for (unsigned i = 0; i < count; ++i)
                samples[filled++] = sgi_sample(block + at + (size_t)i * (size_t)bpc, bpc);
            at += need;
        } else {
            if (at + (size_t)bpc > len) {
                util_set_error("the sgi scanline's run of %u samples at sample %d has no "
                               "value inside its %u bytes", count, filled, (unsigned)len);
                return false;
            }
            unsigned char value = sgi_sample(block + at, bpc);
            at += (size_t)bpc;
            for (unsigned i = 0; i < count; ++i)
                samples[filled++] = value;
        }
    }

    return true;   /* the rest of the block carries nothing */
}

/* Plane `plane`, scanline `row` (0 = the bottom row) of `samples` onto the BGRA
 * raster. */
static void sgi_put_row(pixel_bgra* px, int w, int h, int plane, int row,
                        const unsigned char* samples, bool* any_alpha)
{
    app_assert(px != NULL);
    app_assert(samples != NULL);
    app_assert(any_alpha != NULL);

    pixel_bgra* line = px + (size_t)(h - 1 - row) * (size_t)w;

    for (int x = 0; x < w; ++x) {
        pixel_bgra* p = line + x;
        unsigned char v = samples[x];

        switch (plane) {
            case 0: *p = pixel_bgra_of(v, v, v, 255); break;   /* red: gray until
                                                                * the rest arrives */
            case 1: *p = pixel_bgra_withg(*p, v); break;
            case 2: *p = pixel_bgra_withb(*p, v); break;
            default:
                *p = pixel_bgra_witha(*p, v);
                if (v < 255) *any_alpha = true;
                break;
        }
    }
}

/* A plain scanline reduced to one byte per sample, in place: sample x is read
 * from bytes 2x and 2x+1 before byte x is written. */
static void sgi_row_samples(unsigned char* row, int bpc, int width)
{
    app_assert(row != NULL);
    if (bpc == 1) return;
    for (int x = 0; x < width; ++x)
        row[x] = sgi_sample(row + (size_t)x * 2, 2);
}

/* The plain pixel data onto `*px_out`, which is allocated here. */
static LoadStatus sgi_decode_plain(SgiCtx* c, pixel_bgra** px_out, bool* any_alpha,
                                   CancelCheckFn cancel, void* cancel_cookie)
{
    app_assert(px_out != NULL);
    app_assert(any_alpha != NULL);

    const SgiHead* hd = &c->head;
    size_t row_bytes = (size_t)hd->width * (size_t)hd->bpc;
    long long rows   = (long long)hd->planes * (long long)hd->height;

    unsigned char* row = (unsigned char*)malloc(row_bytes);
    if (!row) {
        util_set_error("out of memory for one sgi scanline");
        return LOAD_ERROR;
    }

    /* The first scanline is read before the raster is allocated: a header may
     * declare a picture far larger than the file behind it. */
    if (source_read(&c->src, row, row_bytes) < row_bytes) {
        free(row);
        util_set_error("the sgi picture ends after 0 of its %lld scanlines", rows);
        return LOAD_ERROR;
    }
    sgi_row_samples(row, hd->bpc, hd->width);

    pixel_bgra* px = (pixel_bgra*)malloc((size_t)hd->width * (size_t)hd->height * sizeof(pixel_bgra));
    if (!px) {
        free(row);
        util_set_error("out of memory for the sgi picture of %dx%d", hd->width, hd->height);
        return LOAD_ERROR;
    }

    sgi_put_row(px, hd->width, hd->height, 0, 0, row, any_alpha);

    for (long long r = 1; r < rows; ++r) {
        if (cancel && cancel(cancel_cookie)) {
            free(row);
            free(px);
            return LOAD_CANCELLED;
        }
        if (source_read(&c->src, row, row_bytes) < row_bytes) {
            free(row);
            free(px);
            util_set_error("the sgi picture ends after %lld of its %lld scanlines", r, rows);
            return LOAD_ERROR;
        }
        sgi_row_samples(row, hd->bpc, hd->width);
        sgi_put_row(px, hd->width, hd->height, (int)(r / hd->height), (int)(r % hd->height),
                    row, any_alpha);
    }

    free(row);
    *px_out = px;
    return LOAD_OK;
}

/* The run-length tables and blocks onto `*px_out`. Each scanline is read at
 * its own offset: the blocks are not ordered, need not be adjacent and may
 * share bytes. */
static LoadStatus sgi_decode_rle(SgiCtx* c, pixel_bgra** px_out, bool* any_alpha,
                                 CancelCheckFn cancel, void* cancel_cookie)
{
    app_assert(px_out != NULL);
    app_assert(any_alpha != NULL);

    const SgiHead* hd = &c->head;
    long long rows = (long long)hd->planes * (long long)hd->height;

    if (!c->src.seekable) {
        util_set_error("the run-length scanlines of an sgi picture sit at offsets "
                       "that a stream which cannot be re-wound cannot reach");
        return LOAD_ERROR;
    }

    size_t table_bytes = (size_t)rows * 8;
    unsigned char* tables = (unsigned char*)malloc(table_bytes);
    if (!tables) {
        util_set_error("out of memory for the sgi scanline tables");
        return LOAD_ERROR;
    }

    if (source_read(&c->src, tables, table_bytes) < table_bytes) {
        free(tables);
        util_set_error("the sgi scanline tables are shorter than %u bytes",
                       (unsigned)table_bytes);
        return LOAD_ERROR;
    }

    pixel_bgra* px = (pixel_bgra*)malloc((size_t)hd->width * (size_t)hd->height * sizeof(pixel_bgra));
    if (!px) {
        free(tables);
        util_set_error("out of memory for the sgi picture of %dx%d", hd->width, hd->height);
        return LOAD_ERROR;
    }

    long long max_len = 4LL * hd->width + 10;
    unsigned char* samples = (unsigned char*)malloc((size_t)hd->width);
    if (!samples) {
        free(tables);
        free(px);
        util_set_error("out of memory for one sgi scanline");
        return LOAD_ERROR;
    }

    for (long long r = 0; r < rows; ++r) {
        if (cancel && cancel(cancel_cookie)) {
            free(tables);
            free(samples);
            free(px);
            return LOAD_CANCELLED;
        }

        long long offset = (long long)be32(tables + (size_t)r * 4);
        long long length = (long long)be32(tables + (size_t)rows * 4 + (size_t)r * 4);
        int plane = (int)(r / hd->height);
        int row   = (int)(r % hd->height);

        if (offset < c->first_block) {
            free(tables); free(samples); free(px);
            util_set_error("the sgi scanline %d of plane %d starts at offset %lld, "
                           "before the compressed data at %lld", row, plane,
                           offset, c->first_block);
            return LOAD_ERROR;
        }
        if (length <= 0 || length > max_len) {
            free(tables); free(samples); free(px);
            util_set_error("the sgi scanline %d of plane %d is %lld bytes; a row of "
                           "%d samples uses at most %lld", row, plane, length,
                           hd->width, max_len);
            return LOAD_ERROR;
        }
        if (!source_seek(&c->src, offset)) {
            free(tables); free(samples); free(px);
            util_set_error("the sgi scanline %d of plane %d starts at offset %lld, "
                           "past the end of the file", row, plane, offset);
            return LOAD_ERROR;
        }
        if (source_read(&c->src, c->block, (size_t)length) < (size_t)length) {
            free(tables); free(samples); free(px);
            util_set_error("the sgi scanline %d of plane %d starts at offset %lld and "
                           "runs past the end of the file", row, plane, offset);
            return LOAD_ERROR;
        }

        if (!sgi_rle_scanline(c->block, (size_t)length, hd->bpc, hd->width, samples)) {
            free(tables); free(samples); free(px);
            return LOAD_ERROR;
        }
        sgi_put_row(px, hd->width, hd->height, plane, row, samples, any_alpha);
    }

    free(tables);
    free(samples);
    *px_out = px;
    return LOAD_OK;
}

/* The whole picture into `out`. false with the reason recorded; LOAD_CANCELLED
 * when the predicate trips. */
static LoadStatus sgi_decode(SgiCtx* c, Image* out, CancelCheckFn cancel, void* cancel_cookie)
{
    app_assert(c != NULL);
    app_assert(out != NULL);

    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    pixel_bgra* px = NULL;
    bool any_alpha = false;

    LoadStatus st = (c->head.storage == 0) ? sgi_decode_plain(c, &px, &any_alpha, cancel, cancel_cookie)
                                           : sgi_decode_rle(c, &px, &any_alpha, cancel, cancel_cookie);
    if (st != LOAD_OK) return st;

    alpha_state state = any_alpha ? ALPHA_YES : ALPHA_NO;
    if (!image_set(out, c->head.width, c->head.height, px, state)) {
        util_set_error("out of memory for the sgi picture of %dx%d",
                       c->head.width, c->head.height);
        return LOAD_ERROR;
    }
    return LOAD_OK;
}

static void sgi_release(SgiCtx* c)
{
    app_assert(c != NULL);
    image_fini(&c->frame0);
    free(c->block);
    source_close(&c->src);
    free(c);
}

/* ---------------------------------------------------------------- entry points */

LoadStatus dec_sgi_open(ByteSource* src, const LoaderOptions* opts,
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

    unsigned char head[SGI_HEADER_BYTES];
    size_t got = source_read(src, head, sizeof head);
    if (got == 0) {
        util_set_error("the sgi file is empty");
        return LOAD_ERROR;
    }
    if (got < sizeof head) {
        util_set_error("the sgi header is shorter than %d bytes: %u are readable",
                       SGI_HEADER_BYTES, (unsigned)got);
        return LOAD_ERROR;
    }

    SgiHead hd;
    if (!sgi_head_parse(head, &hd)) return LOAD_ERROR;

    SgiCtx* c = (SgiCtx*)calloc(1, sizeof(SgiCtx));
    if (!c) {
        util_set_error("out of memory for the sgi context");
        return LOAD_ERROR;
    }
    source_move(&c->src, src);
    c->app       = opts ? opts->app : NULL;
    c->streaming = opts ? opts->stream_frames : true;
    c->head      = hd;
    c->first_block = SGI_HEADER_BYTES +
                     (hd.storage == 1 ? 8LL * hd.planes * hd.height : 0LL);
    c->block_cap   = (size_t)hd.width * 4 + 10;
    c->block       = (unsigned char*)malloc(c->block_cap);
    image_init(&c->frame0, c->app);

    if (!c->block) {
        sgi_release(c);
        util_set_error("out of memory for one sgi scanline");
        return LOAD_ERROR;
    }

    info->width    = hd.width;
    info->height   = hd.height;
    info->frames   = 1;
    info->loops    = 1;
    info->can_seek = c->src.seekable;

    *ctx = (LoaderCtx*)c;
    return LOAD_OK;
}

LoadStatus dec_sgi_first(LoaderCtx* ctx_, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie)
{
    SgiCtx* c = (SgiCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    if (!c->decoded || !image_is_valid(&c->frame0)) {
        /* The header read in open left the stream at the pixel data; a handle
         * that can be re-wound is put back there. */
        if (c->src.seekable && !source_seek(&c->src, SGI_HEADER_BYTES)) {
            util_set_error("the sgi picture's pixel data at byte %d cannot be reached",
                           SGI_HEADER_BYTES);
            return LOAD_ERROR;
        }
        LoadStatus st = sgi_decode(c, &c->frame0, cancel, cancel_cookie);
        if (st != LOAD_OK) return st;
        c->decoded = true;
    }

    if (!loader_hand_over_frame(out, &c->frame0, last_call, c->streaming)) {
        util_set_error("out of memory for the first sgi picture");
        return LOAD_ERROR;
    }

    if (info) {
        info->index    = 0;
        info->delay_ms = FRAME_DELAY_FOREVER;
    }
    return LOAD_OK;
}

void dec_sgi_close(LoaderCtx* ctx_)
{
    sgi_release((SgiCtx*)ctx_);
}
