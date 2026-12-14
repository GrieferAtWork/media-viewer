#include "../definc.h"

#include "dec_pcx.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../util.h"
#include "../image.h"
#include "../loader.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   PCX (ZSoft PiCture eXchange): 128-byte header, run-length encoded scanlines
   stored plane by plane top-down, then an optional 0x0C marker followed by a
   256-colour palette. Everything is little endian. A file can hold several such
   pages: one after the other, or - in a .dcx - behind the container magic
   `B1 68 DE 3A` and an index of their offsets. Every page is a frame held
   forever, so playback never advances on its own. doc/decoders.md,
   doc/references/wikipedia.PCX.txt.
   -------------------------------------------------------------------------- */

#define PCX_HEADER_BYTES    128
#define PCX_PALETTE_MARKER  0x0C
#define PCX_PALETTE_BYTES   768        /* 256 RGB triples */
#define PCX_EGA_PALETTE_AT  16         /* 16 RGB triples inside the header */
#define PCX_READ_BLOCK      4096
#define PCX_DCX_MAGIC       0x3ADE68B1u   /* B1 68 DE 3A read little endian */

static unsigned le16(const unsigned char* p) { return (unsigned)(p[0] | (p[1] << 8)); }
static unsigned le32(const unsigned char* p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8) |
           ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24);
}

static bool pcx_is_dcx(const unsigned char* data, size_t len)
{
    return len >= 4 && le32(data) == PCX_DCX_MAGIC;
}

typedef struct PcxPage {
    long long head_at;    /* offset of the page's 128-byte header */
    long long data_at;    /* where its scanline data starts */
    long long data_len;   /* bytes the run-length stream occupies */
    long long pal_at;     /* the 0x0C palette marker; -1 when there is none */
    int w, h;             /* the page's own size */
    int planes;           /* 1..4 */
    int bits;             /* bits per plane */
    int stride;           /* bytes of one plane of one scanline */
} PcxPage;

typedef struct PcxCtx {
    ByteSource  src;      /* [owned] the handle the probe opened */
    Application* app;     /* [1..1] [const] the app its Images are booked on */
    unsigned char* data;  /* [1..1] [owned] the whole file: data_len bytes */
    size_t      data_len;
    PcxPage*    pages;    /* [1..1] [owned] [0..frames] the pages, in order */
    int         frames;
    bool        streaming;/* LoaderOptions.stream_frames */
    Image       frame0;   /* [owned] frame 0, kept until handed over */
    int         cursor;   /* the page frame0 holds; -1 before the first */
} PcxCtx;

/* The header of page `index`, read from `h` (PCX_HEADER_BYTES bytes). */
static LoadStatus pcx_header_parse(const unsigned char* h, PcxPage* out, int index)
{
    app_assert(h != NULL);
    app_assert(out != NULL);

    if (h[0] != 0x0A) {
        util_set_error("page %d of the PCX starts with %02x; the header byte is 0A", index, h[0]);
        return LOAD_ERROR;
    }
    if (h[1] > 5) {
        util_set_error("page %d of the PCX is version %d; 0 to 5 are read", index, h[1]);
        return LOAD_ERROR;
    }
    if (h[2] != 1) {
        util_set_error("page %d of the PCX encodes its pixels with method %d; only run-length encoding (1) is read",
                       index, h[2]);
        return LOAD_ERROR;
    }

    int bits = h[3];
    if (bits != 1 && bits != 2 && bits != 4 && bits != 8) {
        util_set_error("page %d of the PCX has %d bits per plane; 1, 2, 4 and 8 are read", index, bits);
        return LOAD_ERROR;
    }

    int planes = h[65];
    if (planes < 1 || planes > 4) {
        util_set_error("page %d of the PCX has %d color planes; 1 to 4 are read", index, planes);
        return LOAD_ERROR;
    }

    int xmin = (int)le16(h + 4), ymin = (int)le16(h + 6);
    int xmax = (int)le16(h + 8), ymax = (int)le16(h + 10);
    if (xmax < xmin || ymax < ymin) {
        util_set_error("page %d of the PCX ends at (%d,%d) before starting at (%d,%d)",
                       index, xmax, ymax, xmin, ymin);
        return LOAD_ERROR;
    }

    int stride = (int)le16(h + 66);
    long long row_bits = (long long)(xmax - xmin + 1) * bits;
    long long row_bytes = (row_bits + 7) / 8;
    if (stride < row_bytes) {
        util_set_error("page %d of the PCX declares %d bytes per plane of a scanline; "
                       "%d pixels at %d bits need %lld",
                       index, stride, xmax - xmin + 1, bits, row_bytes);
        return LOAD_ERROR;
    }

    out->w      = xmax - xmin + 1;
    out->h      = ymax - ymin + 1;
    out->planes = planes;
    out->bits   = bits;
    out->stride = stride;
    return LOAD_OK;
}

/* Walk the run-length stream of a page and report how many bytes it occupies.
   Stops at the end of the buffer: a stream that ends before its pixels are
   complete is a truncated page, which the decode of that page reports. */
static long long pcx_rle_length(const unsigned char* data, long long from, size_t file_len,
                                long long wanted)
{
    long long at      = from;
    long long produced = 0;

    while (produced < wanted && at < (long long)file_len) {
        unsigned char b = data[at++];
        if ((b & 0xC0) == 0xC0) {
            if (at >= (long long)file_len) break;   /* a run with no value byte */
            ++at;
            produced += (long long)(b & 0x3F);
        } else {
            produced += 1;
        }
    }
    return at - from;
}

/* One page starting at `at`: its header, the bytes its run-length stream
   occupies, and the palette that follows it (if any). */
static LoadStatus pcx_page_at(const unsigned char* data, size_t len, long long at,
                             int index, PcxPage* out)
{
    app_assert(data != NULL);
    app_assert(out != NULL);

    if (pcx_header_parse(data + at, out, index) != LOAD_OK) return LOAD_ERROR;

    out->head_at  = at;
    out->data_at  = at + PCX_HEADER_BYTES;
    out->pal_at   = -1;
    out->data_len = pcx_rle_length(data, out->data_at, len,
                                   (long long)out->planes * out->stride * out->h);

    long long after = out->data_at + out->data_len;
    if (after < (long long)len && data[after] == PCX_PALETTE_MARKER &&
        after + 1 + PCX_PALETTE_BYTES <= (long long)len) {
        out->pal_at = after;
    }
    return LOAD_OK;
}

/* Pages one after the other: a header, its data, its palette, then the next
   header if one follows. A header that does not parse ends the walk: what is
   left in the file is not a page. */
static LoadStatus pcx_page_walk_flat(const unsigned char* data, size_t len,
                                     Buf* pages, int* out_count)
{
    long long at = 0;
    while (at + PCX_HEADER_BYTES <= (long long)len) {
        if (data[at] != 0x0A) break;

        PcxPage p;
        if (pcx_page_at(data, len, at, *out_count, &p) != LOAD_OK) {
            if (*out_count == 0) return LOAD_ERROR;
            break;
        }

        buf_append(pages, &p, sizeof(p));
        ++*out_count;

        at = p.pal_at >= 0 ? p.pal_at + 1 + PCX_PALETTE_BYTES
                           : p.data_at + p.data_len;
    }
    return LOAD_OK;
}

/* A DCX: the magic, then one little-endian offset per embedded page ended by a
   zero entry, then the pages themselves. */
static LoadStatus pcx_page_walk_dcx(const unsigned char* data, size_t len,
                                    Buf* pages, int* out_count)
{
    long long at = 4;
    while (at + 4 <= (long long)len) {
        long long off = (long long)le32(data + at);
        at += 4;
        if (off == 0) break;

        if (off + PCX_HEADER_BYTES > (long long)len) {
            util_set_error("the DCX index points at offset %lld, past the end of the file", off);
            return LOAD_ERROR;
        }

        PcxPage p;
        if (pcx_page_at(data, len, off, *out_count, &p) != LOAD_OK) return LOAD_ERROR;

        buf_append(pages, &p, sizeof(p));
        ++*out_count;
    }

    if (*out_count == 0) {
        util_set_error("the DCX index lists no page");
        return LOAD_ERROR;
    }
    return LOAD_OK;
}

/* Split the file into its pages. */
static LoadStatus pcx_page_walk(const unsigned char* data, size_t len,
                                PcxPage** out, int* out_count)
{
    app_assert(out != NULL);
    app_assert(out_count != NULL);
    *out = NULL;
    *out_count = 0;

    Buf pages;
    buf_init(&pages);

    LoadStatus st = pcx_is_dcx(data, len) ? pcx_page_walk_dcx(data, len, &pages, out_count)
                                          : pcx_page_walk_flat(data, len, &pages, out_count);

    if (st != LOAD_OK) {
        buf_free(&pages);
        return LOAD_ERROR;
    }
    if (*out_count == 0) {
        buf_free(&pages);
        util_set_error("the PCX holds no page: its header is shorter than %d bytes",
                       PCX_HEADER_BYTES);
        return LOAD_ERROR;
    }

    *out = (PcxPage*)buf_take(&pages);
    return LOAD_OK;
}

/* The palette a page indexes into: its own 256-colour table when it carries one,
   otherwise the 16 RGB triples sitting in its header. */
static void pcx_page_palette(const PcxCtx* c, const PcxPage* p, unsigned char* pal)
{
    app_assert(c != NULL);
    app_assert(p != NULL);
    app_assert(pal != NULL);

    memset(pal, 0, PCX_PALETTE_BYTES);
    if (p->pal_at >= 0)
        memcpy(pal, c->data + p->pal_at + 1, PCX_PALETTE_BYTES);
    else
        memcpy(pal, c->data + p->head_at + PCX_EGA_PALETTE_AT, 16 * 3);
}

/* The `x`th value of one plane of a scanline: whole bytes at 8 bits, otherwise
   the `bits` bits of the pixel, most significant first. */
static unsigned int plane_value(const unsigned char* plane, int x, int bits)
{
    if (bits == 8) return plane[x];

    unsigned int v  = 0;
    size_t base     = (size_t)x * (size_t)bits;
    for (int i = 0; i < bits; ++i)
        v = (v << 1) | ((unsigned int)(plane[(base + i) / 8] >> (7 - ((base + i) % 8))) & 1u);
    return v;
}

/* The run-length stream of a page stopped before all its pixels were produced. */
static void pcx_truncated(int index, long long produced, long long needed)
{
    util_set_error("page %d of the PCX ends after %lld of its %lld scanline bytes",
                   index, produced, needed);
}

/* Decode page `index` into `out`. */
static LoadStatus pcx_page_decode(PcxCtx* c, int index, Image* out,
                                  CancelCheckFn cancel, void* cancel_cookie)
{
    app_assert(c != NULL);
    app_assert(out != NULL);

    if (index < 0 || index >= c->frames) {
        util_set_error("page %d is out of range: the PCX has %d pages", index, c->frames);
        return LOAD_ERROR;
    }

    const PcxPage* p = &c->pages[index];

    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    unsigned char pal[PCX_PALETTE_BYTES];
    pcx_page_palette(c, p, pal);

    /* One plane indexes a palette; three or four planes of 8 bits are true
       colour. Anything else stacks the planes of a pixel into one index. */
    bool indexed  = (p->planes * p->bits) <= 8;
    int  colors   = indexed ? 1 << (p->planes * p->bits) : 1;
    if (colors > 256) colors = 256;
    if (indexed && p->pal_at < 0 && colors > 16) colors = 16;  /* the header palette only */

    long long row_bytes  = (long long)p->planes * p->stride;
    unsigned char* row   = (unsigned char*)heap_alloc((size_t)row_bytes);
    if (!row) {
        util_set_error("out of memory for a PCX scanline");
        return LOAD_ERROR;
    }

    unsigned char* px = (unsigned char*)heap_alloc((size_t)p->w * (size_t)p->h * 4);
    if (!px) {
        free(row);
        util_set_error("out of memory for a %dx%d PCX page", p->w, p->h);
        return LOAD_ERROR;
    }

    long long at      = p->data_at;
    long long data_end = p->data_at + p->data_len;
    bool any_alpha = false;

    for (int y = 0; y < p->h; ++y) {
        if (cancel && cancel(cancel_cookie)) {
            free(row);
            free(px);
            return LOAD_CANCELLED;
        }

        long long filled = 0;
        while (filled < row_bytes) {
            if (at >= data_end) {
                free(row);
                free(px);
                pcx_truncated(index, filled, row_bytes * p->h);
                return LOAD_ERROR;
            }

            unsigned char b = c->data[at++];
            if ((b & 0xC0) == 0xC0) {
                if (at >= data_end) {
                    free(row);
                    free(px);
                    pcx_truncated(index, filled, row_bytes * p->h);
                    return LOAD_ERROR;
                }
                unsigned char value = c->data[at++];
                long long run = (long long)(b & 0x3F);
                if (run > row_bytes - filled) run = row_bytes - filled;
                for (long long i = 0; i < run; ++i) row[filled++] = value;
            } else {
                row[filled++] = b;
            }
        }

        unsigned char* dst = px + ((size_t)y * (size_t)p->w) * 4;
        for (int x = 0; x < p->w; ++x) {
            int r, g, b, a;

            if (indexed) {
                unsigned int idx = 0;
                for (int plane = 0; plane < p->planes; ++plane)
                    idx |= plane_value(row + (long long)plane * p->stride, x, p->bits)
                         << (plane * p->bits);
                if (idx >= (unsigned)colors) idx = (unsigned)colors - 1;

                r = pal[idx * 3];
                g = pal[idx * 3 + 1];
                b = pal[idx * 3 + 2];
                a = 255;
            } else {
                r = (int)plane_value(row,                     x, p->bits);
                g = (int)plane_value(row + (long long)p->stride, x, p->bits);
                b = (int)plane_value(row + (long long)2 * p->stride, x, p->bits);
                a = 255;
                if (p->planes == 4) {
                    a = (int)plane_value(row + (long long)3 * p->stride, x, p->bits);
                    if (a < 255) any_alpha = true;
                }
            }

            dst[x * 4]     = (unsigned char)b;
            dst[x * 4 + 1] = (unsigned char)g;
            dst[x * 4 + 2] = (unsigned char)r;
            dst[x * 4 + 3] = (unsigned char)a;
        }
    }

    free(row);

    alpha_state state = (p->planes == 4) ? (any_alpha ? ALPHA_YES : ALPHA_NO) : ALPHA_NO;
    if (!image_set(out, p->w, p->h, px, state)) {
        util_set_error("out of memory for the PCX page");
        return LOAD_ERROR;
    }
    return LOAD_OK;
}

static void pcx_release(PcxCtx* c)
{
    app_assert(c != NULL);
    image_fini(&c->frame0);
    free(c->pages);
    free(c->data);
    source_close(&c->src);
    free(c);
}

/* The whole file into c->data. 1: read; 0: failed; -1: cancelled. */
static int pcx_read_all(PcxCtx* c, CancelCheckFn cancel, void* cancel_cookie)
{
    Buf  bit;
    buf_init(&bit);

    unsigned char block[PCX_READ_BLOCK];
    size_t got, total = 0;

    while ((got = source_read(&c->src, block, sizeof block)) > 0) {
        if (cancel && cancel(cancel_cookie)) { buf_free(&bit); return -1; }
        if (!buf_reserve(&bit, total + got)) {
            buf_free(&bit);
            util_set_error("the PCX file is too large to hold in memory");
            return 0;
        }
        buf_append(&bit, block, got);
        total += got;
    }

    if (total == 0) {
        buf_free(&bit);
        util_set_error("the PCX file is empty");
        return 0;
    }

    c->data     = (unsigned char*)buf_take(&bit);
    c->data_len = total;
    return 1;
}

/* ---------------------------------------------------------------- entry points */

LoadStatus dec_pcx_open(ByteSource* src, const LoaderOptions* opts,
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

    PcxCtx* c = (PcxCtx*)heap_alloc_zero(sizeof(PcxCtx));
    if (!c) {
        util_set_error("out of memory for the PCX context");
        return LOAD_ERROR;
    }
    c->src       = *src;
    c->app       = opts ? opts->app : NULL;
    c->streaming = opts ? opts->stream_frames : true;
    c->cursor    = -1;
    image_init(&c->frame0, c->app);

    int st = pcx_read_all(c, cancel, cancel_cookie);
    if (st == -1) { pcx_release(c); return LOAD_CANCELLED; }
    if (st == 0)  { pcx_release(c); return LOAD_ERROR; }

    PcxPage* pages = NULL;
    int count = 0;
    if (pcx_page_walk(c->data, c->data_len, &pages, &count) != LOAD_OK) {
        pcx_release(c);
        return LOAD_ERROR;
    }

    int widest = 0, tallest = 0;
    for (int i = 0; i < count; ++i) {
        if (pages[i].w > widest)  widest  = pages[i].w;
        if (pages[i].h > tallest) tallest = pages[i].h;
    }

    if (cancel && cancel(cancel_cookie)) {
        free(pages);
        pcx_release(c);
        return LOAD_CANCELLED;
    }

    c->pages  = pages;
    c->frames = count;

    info->width    = widest;
    info->height   = tallest;
    info->frames   = count;
    info->loops    = 1;
    info->can_seek = true;   /* the pages are in memory, so any of them is reachable */

    *ctx = (LoaderCtx*)c;
    return LOAD_OK;
}

LoadStatus dec_pcx_first(LoaderCtx* ctx_, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie)
{
    PcxCtx* c = (PcxCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    if (c->cursor != 0 || !image_is_valid(&c->frame0)) {
        LoadStatus st = pcx_page_decode(c, 0, &c->frame0, cancel, cancel_cookie);
        if (st != LOAD_OK) return st;
        c->cursor = 0;
    }

    if (!loader_hand_over_frame(out, &c->frame0, last_call, c->streaming)) {
        util_set_error("out of memory for the first PCX page");
        return LOAD_ERROR;
    }

    if (info) {
        info->index    = 0;
        info->delay_ms = FRAME_DELAY_FOREVER;
    }
    return LOAD_OK;
}

LoadStatus dec_pcx_next(LoaderCtx* ctx_, Image* inout, FrameInfo* info,
                        CancelCheckFn cancel, void* cancel_cookie)
{
    PcxCtx* c = (PcxCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(inout != NULL);

    int index = c->cursor + 1;
    if (index >= c->frames) return LOAD_END;
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    LoadStatus st = pcx_page_decode(c, index, inout, cancel, cancel_cookie);
    if (st != LOAD_OK) return st;

    c->cursor = index;
    if (info) {
        info->index    = index;
        info->delay_ms = FRAME_DELAY_FOREVER;
    }
    return LOAD_OK;
}

LoadStatus dec_pcx_seek(LoaderCtx* ctx_, int frame_index, Image* out, FrameInfo* info,
                        CancelCheckFn cancel, void* cancel_cookie)
{
    PcxCtx* c = (PcxCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    LoadStatus st = pcx_page_decode(c, frame_index, out, cancel, cancel_cookie);
    if (st != LOAD_OK) return st;

    c->cursor = frame_index;
    if (info) {
        info->index    = frame_index;
        info->delay_ms = FRAME_DELAY_FOREVER;
    }
    return LOAD_OK;
}

void dec_pcx_close(LoaderCtx* ctx_)
{
    pcx_release((PcxCtx*)ctx_);
}
