#include "../definc.h"

#include "dec_rast.h"

#include <limits.h>
#include <string.h>

#include "../util.h"
#include "../image.h"
#include "../loader.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   Sun Raster (Sun bitmap): a 32-byte header of eight big-endian 32-bit fields,
   an optional colour map, then the pixel data of one picture. Rows top to
   bottom, each padded to a whole 16-bit word. A file can hold several such
   pictures one after the other; every picture is a frame of the same item,
   held forever. Types 4 (TIFF), 5 (IFF) and 65535 (experimental) are valid
   headers but their pixel data is not read. doc/decoders/rast.md.
   -------------------------------------------------------------------------- */

#define RAST_MAGIC        0x59A66A95u
#define RAST_HEADER_BYTES 32
#define RAST_MAX_MAP      768      /* 256 RGB triples */
#define RAST_ESCAPE       128
#define RAST_READ_BLOCK   4096

typedef struct RastPicture {
    long long   head_at;      /* offset of this picture's header */
    long long   data_at;      /* first byte of its pixel data */
    int         w, h;         /* the size the header declares */
    int         depth;        /* bits per pixel: 1, 4, 8, 24, 32 */
    int         type;         /* 0 old, 1 standard, 2 run-length, 3 RGB, 4 TIFF,
                               5 IFF, 65535 experimental */
    int         map_type;     /* 0 none, 1 RGB, 2 raw */
    int         map_len;      /* bytes of the map sitting before the pixels */
    size_t      row_bytes;    /* bytes of one padded pixel row */
    size_t      pixel_bytes;  /* row_bytes * h */
    unsigned char map[RAST_MAX_MAP];  /* [0..map_len] the map's bytes */
    int         map_entries;  /* entries the map holds: map_len / 3 for type 1 */
} RastPicture;

typedef struct RastCtx {
    ByteSource   src;         /* [owned] the handle the probe opened */
    Application* app;         /* [1..1] [const] the app its Images are booked on */
    bool         streaming;   /* LoaderOptions.stream_frames */
    unsigned char* data;      /* [1..1] [owned] the whole file: data_len bytes */
    size_t       data_len;
    RastPicture* pics;        /* [1..1] [owned] [0..frames] the pictures, in order */
    int          frames;
    Image        frame0;      /* [owned] frame 0, kept until handed over */
    int          cursor;      /* the picture frame0 holds; -1 before the first */
} RastCtx;

static unsigned be32(const unsigned char* p)
{
    return ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) |
           ((unsigned)p[2] << 8)  | (unsigned)p[3];
}

static const char* rast_type_name(int type)
{
    switch (type) {
        case 0:     return "old";
        case 1:     return "standard";
        case 2:     return "run-length encoded";
        case 3:     return "RGB";
        case 4:     return "TIFF";
        case 5:     return "IFF";
        case 65535: return "experimental";
        default:    return "unknown";
    }
}

/* Bytes of one pixel row: width * depth bits, rounded up to a 16-bit word. */
static size_t rast_row_bytes(int w, int depth)
{
    long long bits = (long long)w * (long long)depth;
    return (size_t)(((bits + 15) / 16) * 2);
}

/* The header at `h`: every field checked. false with the reason in
   util_last_error(). */
static bool rast_header_parse(const unsigned char* h, RastPicture* p)
{
    app_assert(h != NULL);
    app_assert(p != NULL);

    unsigned int w     = be32(h + 4);
    unsigned int ht    = be32(h + 8);
    unsigned int depth = be32(h + 12);
    unsigned int len   = be32(h + 16);
    unsigned int type  = be32(h + 20);
    unsigned int map_t = be32(h + 24);
    unsigned int map_l = be32(h + 28);

    if (w == 0 || w > (unsigned)INT_MAX) {
        util_set_error("the sun raster width is %u", w);
        return false;
    }
    if (ht == 0 || ht > (unsigned)INT_MAX) {
        util_set_error("the sun raster height is %u", ht);
        return false;
    }
    if (depth != 1 && depth != 4 && depth != 8 && depth != 24 && depth != 32) {
        util_set_error("the sun raster depth is %u; 1, 4, 8, 24 and 32 bits are read", depth);
        return false;
    }
    if (len > (unsigned)INT_MAX) {
        util_set_error("the sun raster pixel length is %u, past a signed 32-bit value", len);
        return false;
    }
    if (type != 0 && type != 1 && type != 2 && type != 3 &&
        type != 4 && type != 5 && type != 65535) {
        util_set_error("the sun raster type is %u; 0, 1, 2, 3, 4, 5 and 65535 are read", type);
        return false;
    }
    if (map_t != 0 && map_t != 1 && map_t != 2) {
        util_set_error("the sun raster colour map type is %u; 0, 1 and 2 are read", map_t);
        return false;
    }
    if (map_l > RAST_MAX_MAP) {
        util_set_error("the sun raster colour map is %u bytes; at most %d are read",
                       map_l, RAST_MAX_MAP);
        return false;
    }
    if (map_t == 1 && (map_l % 3) != 0) {
        util_set_error("the sun raster RGB colour map is %u bytes; it is stored as "
                       "three planes, so its length is a multiple of 3", map_l);
        return false;
    }
    if (map_t == 0 && map_l != 0) {
        util_set_error("the sun raster declares a colour map of %u bytes with map type 0", map_l);
        return false;
    }

    size_t row = rast_row_bytes((int)w, (int)depth);
    if ((size_t)w > SIZE_MAX / (size_t)ht / 4) {
        util_set_error("the sun raster picture is %ux%u: too many pixels to hold", w, ht);
        return false;
    }

    p->w          = (int)w;
    p->h          = (int)ht;
    p->depth      = (int)depth;
    p->type       = (int)type;
    p->map_type   = (int)map_t;
    p->map_len    = (int)map_l;
    p->row_bytes  = row;
    p->pixel_bytes= row * (size_t)ht;
    p->map_entries= map_t == 1 ? (int)(map_l / 3) : (int)map_l;
    memset(p->map, 0, sizeof p->map);
    return true;
}

/* The next run of the stream, advancing `at`. A byte other than `128` is a
   literal; `128` is an escape whose following byte is the run length minus one
   and whose byte after that is the value, `128 0` being a literal `128`.
   false when the stream ends mid-run. */
static bool rast_rle_run(const unsigned char* data, size_t len, long long* at,
                         size_t* out_count, unsigned char* out_value)
{
    app_assert(data != NULL);
    app_assert(at != NULL);
    app_assert(out_count != NULL);
    app_assert(out_value != NULL);

    if (*at >= (long long)len) return false;

    unsigned char b = data[(*at)++];
    if (b != RAST_ESCAPE) {
        *out_count = 1;
        *out_value = b;
        return true;
    }

    if (*at >= (long long)len) return false;

    unsigned char n = data[(*at)++];
    if (n == 0) {
        *out_count = 1;
        *out_value = RAST_ESCAPE;
        return true;
    }

    if (*at >= (long long)len) return false;

    *out_count = (size_t)n + 1;
    *out_value = data[(*at)++];
    return true;
}

/* The byte after the run-length stream of a picture: -1 when the stream ends
   before it produced `wanted` bytes. */
static long long rast_rle_end(const unsigned char* data, size_t len,
                              long long from, size_t wanted)
{
    long long  at      = from;
    size_t     produced = 0;
    size_t     count;
    unsigned char value;

    while (produced < wanted) {
        if (!rast_rle_run(data, len, &at, &count, &value)) return -1;
        produced += count;
    }
    return at;
}

/* Split the file into its pictures: a magic, its header, its map, its pixel
   data, then the next magic if one follows. Bytes between a picture's data and
   the next magic are skipped. */
static LoadStatus rast_walk(const unsigned char* data, size_t len,
                            RastPicture** out, int* out_count)
{
    app_assert(out != NULL);
    app_assert(out_count != NULL);
    *out       = NULL;
    *out_count = 0;

    Buf pics;
    buf_init(&pics);

    long long at = 0;
    while (at + RAST_HEADER_BYTES <= (long long)len) {
        /* Bytes between one picture's data and the next magic carry nothing. */
        while (at + RAST_HEADER_BYTES <= (long long)len &&
               be32(data + at) != RAST_MAGIC)
            ++at;
        if (at + RAST_HEADER_BYTES > (long long)len) break;

        RastPicture p;
        if (!rast_header_parse(data + at, &p)) {
            buf_free(&pics);
            return LOAD_ERROR;
        }

        long long map_end = at + RAST_HEADER_BYTES + p.map_len;
        if (map_end > (long long)len) {
            util_set_error("the colour map of sun raster picture %d runs past the end "
                           "of the file", *out_count);
            buf_free(&pics);
            return LOAD_ERROR;
        }
        if (p.map_len) memcpy(p.map, data + at + RAST_HEADER_BYTES, (size_t)p.map_len);

        p.head_at = at;
        p.data_at = map_end;
        buf_append(&pics, &p, sizeof p);
        ++*out_count;

        if (p.type == 2) {
            long long end = rast_rle_end(data, len, p.data_at, p.pixel_bytes);
            if (end < 0) break;   /* the stream runs out: nothing follows it */
            at = end;
        } else {
            at = p.data_at + (long long)p.pixel_bytes;
        }
    }

    if (*out_count == 0) {
        buf_free(&pics);
        if (len < RAST_HEADER_BYTES) {
            util_set_error("the sun raster file holds no picture: its header is shorter "
                           "than %d bytes", RAST_HEADER_BYTES);
        } else {
            util_set_error("the sun raster file holds no picture: no magic "
                           "59 A6 6A 95 at its start (the first bytes are %02x %02x %02x %02x)",
                           data[0], data[1], data[2], data[3]);
        }
        return LOAD_ERROR;
    }

    *out = (RastPicture*)buf_take(&pics);
    return LOAD_OK;
}

/* The pixel bytes of one picture into `px`, RLE-decoded when the type says so.
   false with the reason recorded; LOAD_CANCELLED when the predicate trips. */
static LoadStatus rast_picture_bytes(const RastPicture* p, const unsigned char* data,
                                     size_t len, unsigned char* px,
                                     CancelCheckFn cancel, void* cancel_cookie)
{
    app_assert(p != NULL);
    app_assert(px != NULL);

    if (p->type != 2) {
        if (p->data_at + (long long)p->pixel_bytes > (long long)len) {
            long long avail = (long long)len - p->data_at;
            if (avail < 0) avail = 0;
            util_set_error("the sun raster picture ends after %lld of its %d rows",
                           avail / (long long)p->row_bytes, p->h);
            return LOAD_ERROR;
        }
        memcpy(px, data + p->data_at, p->pixel_bytes);
        return LOAD_OK;
    }

    long long  at      = p->data_at;
    size_t     produced = 0;
    size_t     count;
    unsigned char value;

    while (produced < p->pixel_bytes) {
        if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;
        if (!rast_rle_run(data, len, &at, &count, &value)) {
            util_set_error("the sun raster run-length stream ends after %llu of its "
                           "%llu bytes", (unsigned long long)produced,
                           (unsigned long long)p->pixel_bytes);
            return LOAD_ERROR;
        }
        if (count > p->pixel_bytes - produced) count = p->pixel_bytes - produced;
        memset(px + produced, value, count);
        produced += count;
    }
    return LOAD_OK;
}

/* The `x`th index of a row of 1- or 4-bit pixels, most significant bit first. */
static unsigned rast_index(const unsigned char* row, int x, int depth)
{
    size_t      bit = (size_t)x * (size_t)depth;
    unsigned    v   = 0;
    for (int i = 0; i < depth; ++i)
        v = (v << 1) | (unsigned)((row[(bit + i) >> 3] >> (7 - ((bit + i) & 7))) & 1u);
    return v;
}

/* The colour an index maps to: the picture's map, or the ramp a mapless picture
   carries. Indices the depth cannot address are clamped to the last entry. */
static void rast_index_color(const RastPicture* p, unsigned idx, int* r, int* g, int* b)
{
    app_assert(p != NULL);
    app_assert(r != NULL); app_assert(g != NULL); app_assert(b != NULL);

    if (p->map_len == 0) {
        int v;
        if (p->depth == 1)      v = idx ? 0 : 255;   /* set bit black, clear white */
        else if (p->depth == 4) v = (int)(idx * 17); /* 0 black to 15 white */
        else                   v = (int)idx;         /* 8-bit gray as-is */
        *r = *g = *b = v;
        return;
    }

    if (idx >= (unsigned)p->map_entries) idx = (unsigned)p->map_entries - 1;

    if (p->map_type == 1) {
        int plane = p->map_len / 3;
        *r = p->map[idx];
        *g = p->map[idx + plane];
        *b = p->map[idx + 2 * plane];
    } else {
        *r = *g = *b = p->map[idx];
    }
}

/* Picture `index` into `out` as BGRA. */
static LoadStatus rast_picture_decode(RastCtx* c, int index, Image* out,
                                      CancelCheckFn cancel, void* cancel_cookie)
{
    app_assert(c != NULL);
    app_assert(out != NULL);

    if (index < 0 || index >= c->frames) {
        util_set_error("picture %d is out of range: the sun raster has %d pictures",
                       index, c->frames);
        return LOAD_ERROR;
    }

    const RastPicture* p = &c->pics[index];
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    if (p->type == 4 || p->type == 5 || p->type == 65535) {
        util_set_error("the sun raster picture %d is type %d (%s); that raster type "
                       "is not decoded", index, p->type, rast_type_name(p->type));
        return LOAD_ERROR;
    }

    unsigned char* px = (unsigned char*)heap_alloc(p->pixel_bytes);
    if (!px) {
        util_set_error("out of memory for the sun raster picture %dx%d", p->w, p->h);
        return LOAD_ERROR;
    }

    LoadStatus st = rast_picture_bytes(p, c->data, c->data_len, px, cancel, cancel_cookie);
    if (st != LOAD_OK) { free(px); return st; }

    unsigned char* bgra = (unsigned char*)heap_alloc((size_t)p->w * (size_t)p->h * 4);
    if (!bgra) {
        free(px);
        util_set_error("out of memory for the sun raster image %dx%d", p->w, p->h);
        return LOAD_ERROR;
    }

    int  first_alpha = 255;   /* the alpha of the first pixel of a 32-bit picture */
    bool uniform     = true;  /* every 32-bit pixel carries that same alpha */
    bool hidden_set  = false; /* a pixel with alpha 0 was seen */
    int  hidden_r = 0, hidden_g = 0, hidden_b = 0;   /* the colour of the first one */
    bool hidden_diff = false; /* two alpha-0 pixels carry different colours */

    for (int y = 0; y < p->h; ++y) {
        if (cancel && cancel(cancel_cookie)) {
            free(px);
            free(bgra);
            return LOAD_CANCELLED;
        }

        const unsigned char* row = px + (size_t)y * p->row_bytes;
        unsigned char* dst = bgra + ((size_t)y * (size_t)p->w) * 4;

        for (int x = 0; x < p->w; ++x) {
            int r = 0, g = 0, b = 0, a = 255;

            if (p->depth >= 24) {
                size_t at = (size_t)x * (size_t)p->depth / 8;
                if (p->depth == 32) {
                    if (p->type == 3) { r = row[at + 0]; g = row[at + 1]; b = row[at + 2]; }
                    else              { b = row[at + 0]; g = row[at + 1]; r = row[at + 2]; }
                    a = row[at + 3];
                    if (y == 0 && x == 0) first_alpha = a;
                    else if (a != first_alpha) uniform = false;
                    ++at;
                } else {
                    if (p->type == 3) { r = row[at]; g = row[at + 1]; b = row[at + 2]; }
                    else              { b = row[at]; g = row[at + 1]; r = row[at + 2]; }
                }

                if (p->depth == 32 && a == 0) {
                    if (!hidden_set) {
                        hidden_set = true;
                        hidden_r = r; hidden_g = g; hidden_b = b;
                    } else if (r != hidden_r || g != hidden_g || b != hidden_b) {
                        hidden_diff = true;
                    }
                }
            } else {
                unsigned idx = (p->depth == 8) ? row[x] : rast_index(row, x, p->depth);
                rast_index_color(p, idx, &r, &g, &b);
            }

            dst[x * 4]     = (unsigned char)b;
            dst[x * 4 + 1] = (unsigned char)g;
            dst[x * 4 + 2] = (unsigned char)r;
            dst[x * 4 + 3] = (unsigned char)a;
        }
    }

    free(px);

    /* A 32-bit picture's colour is followed by a byte the formats that write it use
       as the pixel's alpha, so its alpha is read as fully opaque when every pixel
       carries the same alpha or when the pixels the alpha hides differ in colour -
       colours that would be lost are meant to be seen. */
    alpha_state state = ALPHA_NO;
    if (p->depth == 32 && !uniform && !hidden_diff) {
        state = ALPHA_YES;
    } else if (p->depth == 32) {
        for (size_t i = 3; i < (size_t)p->w * (size_t)p->h * 4; i += 4)
            bgra[i] = 255;
    }

    if (!image_set(out, p->w, p->h, bgra, state)) return LOAD_ERROR;
    return LOAD_OK;
}

/* The whole file into c->data. 1: read; 0: failed; -1: cancelled. */
static int rast_read_all(RastCtx* c, CancelCheckFn cancel, void* cancel_cookie)
{
    Buf  bit;
    buf_init(&bit);

    unsigned char block[RAST_READ_BLOCK];
    size_t got, total = 0;

    while ((got = source_read(&c->src, block, sizeof block)) > 0) {
        if (cancel && cancel(cancel_cookie)) { buf_free(&bit); return -1; }
        if (!buf_reserve(&bit, total + got)) {
            buf_free(&bit);
            util_set_error("the sun raster file is too large to hold in memory");
            return 0;
        }
        buf_append(&bit, block, got);
        total += got;
    }

    if (total == 0) {
        buf_free(&bit);
        util_set_error("the sun raster file is empty");
        return 0;
    }

    c->data     = (unsigned char*)buf_take(&bit);
    c->data_len = total;
    return 1;
}

static void rast_release(RastCtx* c)
{
    app_assert(c != NULL);
    image_fini(&c->frame0);
    free(c->pics);
    free(c->data);
    source_close(&c->src);
    free(c);
}

/* ---------------------------------------------------------------- entry points */

LoadStatus dec_rast_open(ByteSource* src, const LoaderOptions* opts,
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

    RastCtx* c = (RastCtx*)heap_alloc_zero(sizeof(RastCtx));
    if (!c) {
        util_set_error("out of memory for the sun raster context");
        return LOAD_ERROR;
    }
    c->src       = *src;
    c->app       = opts ? opts->app : NULL;
    c->streaming = opts ? opts->stream_frames : true;
    c->cursor    = -1;
    image_init(&c->frame0, c->app);

    int st = rast_read_all(c, cancel, cancel_cookie);
    if (st == -1) { rast_release(c); return LOAD_CANCELLED; }
    if (st == 0)  { rast_release(c); return LOAD_ERROR; }

    RastPicture* pics = NULL;
    int count = 0;
    if (rast_walk(c->data, c->data_len, &pics, &count) != LOAD_OK) {
        rast_release(c);
        return LOAD_ERROR;
    }

    int widest = 0, tallest = 0;
    for (int i = 0; i < count; ++i) {
        if (pics[i].w > widest)  widest  = pics[i].w;
        if (pics[i].h > tallest) tallest = pics[i].h;
    }

    if (cancel && cancel(cancel_cookie)) {
        free(pics);
        rast_release(c);
        return LOAD_CANCELLED;
    }

    c->pics   = pics;
    c->frames = count;

    info->width    = widest;
    info->height   = tallest;
    info->frames   = count;
    info->loops    = 1;
    info->can_seek = true;   /* the pictures are in memory, so any of them is reachable */

    *ctx = (LoaderCtx*)c;
    return LOAD_OK;
}

LoadStatus dec_rast_first(LoaderCtx* ctx_, Image* out, bool last_call, FrameInfo* info,
                          CancelCheckFn cancel, void* cancel_cookie)
{
    RastCtx* c = (RastCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    if (c->cursor != 0 || !image_is_valid(&c->frame0)) {
        LoadStatus st = rast_picture_decode(c, 0, &c->frame0, cancel, cancel_cookie);
        if (st != LOAD_OK) return st;
        c->cursor = 0;
    }

    if (!loader_hand_over_frame(out, &c->frame0, last_call, c->streaming)) {
        util_set_error("out of memory for the first sun raster picture");
        return LOAD_ERROR;
    }

    if (info) {
        info->index    = 0;
        info->delay_ms = FRAME_DELAY_FOREVER;
    }
    return LOAD_OK;
}

LoadStatus dec_rast_next(LoaderCtx* ctx_, Image* inout, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie)
{
    RastCtx* c = (RastCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(inout != NULL);

    int index = c->cursor + 1;
    if (index >= c->frames) return LOAD_END;
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    LoadStatus st = rast_picture_decode(c, index, inout, cancel, cancel_cookie);
    if (st != LOAD_OK) return st;

    c->cursor = index;
    if (info) {
        info->index    = index;
        info->delay_ms = FRAME_DELAY_FOREVER;
    }
    return LOAD_OK;
}

LoadStatus dec_rast_seek(LoaderCtx* ctx_, int frame_index, Image* out, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie)
{
    RastCtx* c = (RastCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    LoadStatus st = rast_picture_decode(c, frame_index, out, cancel, cancel_cookie);
    if (st != LOAD_OK) return st;

    c->cursor = frame_index;
    if (info) {
        info->index    = frame_index;
        info->delay_ms = FRAME_DELAY_FOREVER;
    }
    return LOAD_OK;
}

void dec_rast_close(LoaderCtx* ctx_)
{
    rast_release((RastCtx*)ctx_);
}
