#include "../definc.h"

#include "dec_gif.h"

#include <stdio.h>
#include <string.h>

#include "../util.h"
#include "../image.h"
#include "../pixel.h"    /* pixel_bgra */
#include "../mediatype.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
 * GIF: header, frame index, per-frame LZW (GIF87a/89a).

 * open reads the header; with a re-windable handle it records every image
 * descriptor by offset, so any frame can be painted on demand. Without one the
 * blocks are read in order and frames decode as the walk reaches them; the frame
 * count is unknown until the trailer.

 * Frames paint onto a logical-screen-sized canvas, which is the delivered image.
 * Disposal modes apply between frames and transparency is written as fully
 * transparent pixels, so the result is independent of visit order. doc/decoders/gif.md.
 * -------------------------------------------------------------------------- */

#define GIF_CODE_BITS 12
#define GIF_DICT_SIZE (1 << GIF_CODE_BITS)
#define GIF_PALETTE   256

/* A Graphic Control delay below GIF_MIN_DELAY_CS - and a frame with no graphic
 * control at all - carries no timing; the frame is held GIF_DEFAULT_DELAY_MS. */
#define GIF_MIN_DELAY_CS    2
#define GIF_DEFAULT_DELAY_MS 100

enum {
    GIF_DISPOSE_UNSPECIFIED = 0,
    GIF_DISPOSE_LEAVE       = 1,
    GIF_DISPOSE_CLEAR       = 2,
    GIF_DISPOSE_RESTORE     = 3
};

typedef struct GifFrame {
    long long offset;          /* file position of the image descriptor */
    int       x, y, w, h;
    int       delay_ms;        /* from the preceding graphic control block */
    int       transparent;     /* palette index, or -1 */
    int       dispose;
    int       palette_entries;
    bool      local_palette;
    bool      interlaced;
} GifFrame;

typedef struct GifCtx {
    ByteSource      src;             /* [owned] the handle the probe opened */
    Application*    app;             /* [1..1] [const] the app its Images are booked on */
    bool            sequential;      /* the handle cannot be re-wound */
    bool            pending_descriptor; /* the next frame's marker is read */
    int             w, h;            /* the logical screen */
    int             frames;          /* 0 while a sequential stream is read */
    int             loops;           /* 0 = forever, 1 = once */
    bool            streaming;
    int             cursor;          /* canvas holds this frame, -1 when rewound */
    int             pending_delay;   /* the delay in centiseconds before a frame, 0 when unset */
    int             pending_dispose;
    int             pending_transparent;
    int             global_entries;
    unsigned char   palette[GIF_PALETTE * 3];

    Buf             index;           /* [owned] the frames, in file order */
    Image           canvas;          /* [owned] what is painted onto the screen */
    Image           frame0;          /* [owned] kept while the animation is replayed */
    pixel_bgra*   scratch;           /* [0..scratch_cap] [owned] canvas snapshot for disposal 3 */
    size_t          scratch_cap;
    int             scratch_x0, scratch_y0, scratch_x1, scratch_y1;
    bool            scratch_valid;

    CancelCheckFn   cancel;          /* [0..1] the predicate of the call in progress */
    void*           cancel_cookie;   /* [0..1] handed to it */
    bool            cancelled;
} GifCtx;

static const int g_pass_start[4] = { 0, 4, 2, 1 };
static const int g_pass_step[4]  = { 8, 8, 4, 2 };

/* Centiseconds from a graphic control block; too small a value says nothing. */
static int gif_delay_ms(int delay_cs)
{
    return delay_cs >= GIF_MIN_DELAY_CS ? delay_cs * 10 : GIF_DEFAULT_DELAY_MS;
}

static const GifFrame* gif_frame(const GifCtx* c, int index)
{
    return (const GifFrame*)(c->index.data + (size_t)index * sizeof(GifFrame));
}

static int gif_byte(GifCtx* c)
{
    if (c->cancel && c->cancel(c->cancel_cookie)) { c->cancelled = true; return -2; }
    unsigned char ch;
    if (!source_read(&c->src, &ch, 1)) return -1;
    return (int)ch;
}

static bool gif_read(GifCtx* c, void* dst, size_t n)
{
    if (n == 0) return true;
    if (c->cancel && c->cancel(c->cancel_cookie)) { c->cancelled = true; return false; }
    return source_read(&c->src, dst, n) == n;
}

static void gif_release(GifCtx* c)
{
    app_assert(c != NULL);
    source_close(&c->src);
    buf_free(&c->index);
    image_fini(&c->canvas);
    image_fini(&c->frame0);
    free(c->scratch);
    free(c);
}

static void gif_frame_rect(const GifFrame* f, int screen_w, int screen_h,
                           int* x0, int* y0, int* x1, int* y1)
{
    *x0 = f->x < 0 ? 0 : f->x;
    *y0 = f->y < 0 ? 0 : f->y;
    *x1 = f->x + f->w; if (*x1 > screen_w) *x1 = screen_w;
    *y1 = f->y + f->h; if (*y1 > screen_h) *y1 = screen_h;
}

/* ------------------------------------------------------------- header + blocks */

/* One extension block at the current position. */
static bool gif_read_extension(GifCtx* c)
{
    int label = gif_byte(c);
    if (c->cancelled) return false;
    if (label < 0) {
        util_set_error("a GIF extension is truncated");
        return false;
    }

    Buf data;
    buf_init(&data);
    unsigned char chunk[256];
    for (;;) {
        int len = gif_byte(c);
        if (c->cancelled) { buf_free(&data); return false; }
        if (len < 0) {
            util_set_error("a GIF extension is truncated");
            buf_free(&data);
            return false;
        }
        if (len == 0) break;
        if (!gif_read(c, chunk, (size_t)len)) {
            buf_free(&data);
            util_set_error("a GIF extension is truncated");
            return false;
        }
        buf_append(&data, chunk, (size_t)len);
    }

    if (label == 0xF9 && data.len >= 4) {              /* graphic control */
        c->pending_dispose     = (data.data[0] >> 2) & 7;
        c->pending_delay       = data.data[1] | (data.data[2] << 8);   /* centiseconds */
        c->pending_transparent = (data.data[0] & 1) ? (unsigned char)data.data[3] : -1;
    } else if (label == 0xFF && data.len >= 14 &&
               memcmp(data.data, "NETSCAPE2.0", 11) == 0 &&
               data.data[11] == 1) {                  /* loop count */
        c->loops = data.data[12] | (data.data[13] << 8);
    }
    buf_free(&data);
    return true;
}

/* The geometry of the image descriptor at the current position, plus its palette. */
static bool gif_read_descriptor(GifCtx* c, GifFrame* f, unsigned char* pal)
{
    unsigned char head[9];
    if (!gif_read(c, head, 9)) {
        if (c->cancelled) return false;
        util_set_error("an image descriptor is truncated");
        return false;
    }

    f->x              = head[0] | (head[1] << 8);
    f->y              = head[2] | (head[3] << 8);
    f->w              = head[4] | (head[5] << 8);
    f->h              = head[6] | (head[7] << 8);
    f->interlaced     = (head[8] & 0x40) != 0;
    f->local_palette  = (head[8] & 0x80) != 0;
    f->palette_entries = f->local_palette ? (2 << (head[8] & 7)) : c->global_entries;
    if (f->palette_entries > GIF_PALETTE) f->palette_entries = GIF_PALETTE;

    if (f->w <= 0 || f->h <= 0) {
        util_set_error("the GIF declares a %dx%d frame", f->w, f->h);
        return false;
    }
    if (f->palette_entries == 0) {
        util_set_error("the GIF frame has no color table");
        return false;
    }

    if (f->local_palette) {
        if (!gif_read(c, pal, (size_t)f->palette_entries * 3)) {
            if (c->cancelled) return false;
            util_set_error("a local palette is truncated");
            return false;
        }
    } else {
        memcpy(pal, c->palette, (size_t)f->palette_entries * 3);
    }
    return true;
}

/* The block stream, frame by frame, without decoding. */
static bool gif_index_frames(GifCtx* c)
{
    GifFrame f;
    unsigned char pal[GIF_PALETTE * 3];
    unsigned char chunk[256];

    for (;;) {
        long long pos = source_pos(&c->src);
        int marker = gif_byte(c);
        if (c->cancelled) return false;
        if (marker < 0) {
            util_set_error("the GIF ends without a trailer");
            return false;
        }
        if (marker == 0x3B) break;                 /* ';' - the trailer */
        if (marker == 0x21) {                      /* '!' - an extension */
            if (!gif_read_extension(c)) return false;
            continue;
        }
        if (marker != 0x2C) {                      /* ',' - an image descriptor */
            util_set_error("the GIF has an unexpected block byte 0x%02X", marker);
            return false;
        }

        if (!gif_read_descriptor(c, &f, pal)) return false;
        f.offset      = pos;
        f.delay_ms    = gif_delay_ms(c->pending_delay);
        f.dispose     = c->pending_dispose;
        f.transparent = c->pending_transparent;

        int min_bits = gif_byte(c);
        if (c->cancelled) return false;
        if (min_bits < 0) {
            util_set_error("the frame data is truncated");
            return false;
        }
        if (min_bits > GIF_CODE_BITS) {
            util_set_error("the GIF declares a %d-bit LZW code size", min_bits);
            return false;
        }
        for (;;) {                                 /* skip the compressed stream */
            int len = gif_byte(c);
            if (c->cancelled) return false;
            if (len < 0) {
                util_set_error("the frame data is truncated");
                return false;
            }
            if (len == 0) break;
            if (!gif_read(c, chunk, (size_t)len)) {
                util_set_error("the frame data is truncated");
                return false;
            }
        }

        if (!buf_reserve(&c->index, c->index.len + sizeof(f))) {
            util_set_error("out of memory for the frame index");
            return false;
        }
        buf_append(&c->index, &f, sizeof(f));
        c->pending_delay       = 0;
        c->pending_dispose     = GIF_DISPOSE_UNSPECIFIED;
        c->pending_transparent = -1;
    }

    c->frames = (int)(c->index.len / sizeof(GifFrame));
    if (c->frames == 0) {
        util_set_error("the GIF contains no image data");
        return false;
    }
    return true;
}

/* A sequential handle has no trailer to walk to: stop at the first frame. */
static bool gif_open_sequential(GifCtx* c)
{
    for (;;) {                        /* extension blocks may pile up first */
        int marker = gif_byte(c);
        if (c->cancelled) return false;
        if (marker < 0) {
            util_set_error("the GIF ends without a trailer");
            return false;
        }
        if (marker == 0x2C) {                      /* the first frame follows */
            c->pending_descriptor = true;
            return true;
        }
        if (marker == 0x3B) {
            util_set_error("the GIF contains no image data");
            return false;
        }
        if (marker == 0x21) {
            if (!gif_read_extension(c)) return false;
            continue;
        }
        util_set_error("the GIF has an unexpected block byte 0x%02X", marker);
        return false;
    }
}

static bool gif_read_header(GifCtx* c, LoaderInfo* info)
{
    char magic[6];
    if (!gif_read(c, magic, 6)) {
        if (c->cancelled) return false;
        util_set_error("the GIF is shorter than its header");
        return false;
    }
    if (memcmp(magic, "GIF87a", 6) != 0 && memcmp(magic, "GIF89a", 6) != 0) {
        util_set_error("not a GIF: it starts with \"%c%c%c%c%c%c\"",
                       magic[0], magic[1], magic[2], magic[3], magic[4], magic[5]);
        return false;
    }

    unsigned char screen[7];
    if (!gif_read(c, screen, 7)) {
        if (c->cancelled) return false;
        util_set_error("the screen descriptor is truncated");
        return false;
    }
    c->w = screen[0] | (screen[1] << 8);
    c->h = screen[2] | (screen[3] << 8);
    if (c->w <= 0 || c->h <= 0) {
        util_set_error("the GIF declares a %dx%d screen", c->w, c->h);
        return false;
    }

    c->global_entries = (screen[4] & 0x80) ? (2 << (screen[4] & 7)) : 0;
    if (c->global_entries > GIF_PALETTE) c->global_entries = GIF_PALETTE;
    if (c->global_entries &&
        !gif_read(c, c->palette, (size_t)c->global_entries * 3)) {
        if (c->cancelled) return false;
        util_set_error("the colour table is truncated");
        return false;
    }
    c->loops               = 1;
    c->pending_delay       = 0;
    c->pending_dispose     = GIF_DISPOSE_UNSPECIFIED;
    c->pending_transparent = -1;

    if (c->sequential) {
        if (!gif_open_sequential(c)) return false;
        c->frames = 0;
    } else {
        if (!gif_index_frames(c)) return false;
    }

    /* A zeroed canvas has alpha 0 in every pixel. */
    if (!image_alloc(&c->canvas, c->w, c->h, ALPHA_YES)) return false;

    info->width  = c->w;
    info->height = c->h;
    info->frames = c->frames;
    info->loops  = c->loops;
    return true;
}

LoadStatus dec_gif_open(ByteSource* src, const LoaderOptions* opts,
                        CancelCheckFn cancel, void* cancel_cookie,
                        LoaderCtx** ctx, LoaderInfo* info)
{
    app_assert(src != NULL);
    app_assert(ctx != NULL);
    app_assert(info != NULL);
    if (!src->file) {
        util_set_error("the media stream is closed");
        return LOAD_ERROR;
    }
    *ctx = NULL;
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    GifCtx* c = (GifCtx*)calloc(1, sizeof(GifCtx));
    if (!c) {
        util_set_error("out of memory for the GIF context");
        return LOAD_ERROR;
    }

    source_move(&c->src, src);
    c->app        = opts ? opts->app : NULL;
    c->sequential = !source_seek(&c->src, 0);
    c->streaming  = (opts ? opts->stream_frames : true) && !c->sequential;
    c->cursor     = -1;
    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;
    buf_init(&c->index);
    image_init(&c->canvas, c->app);
    image_init(&c->frame0, c->app);

    if (!gif_read_header(c, info)) {
        LoadStatus st = c->cancelled ? LOAD_CANCELLED : LOAD_ERROR;
        gif_release(c);
        return st;
    }

    info->can_seek = !c->sequential;
    *ctx = (LoaderCtx*)c;
    return LOAD_OK;
}

/* ------------------------------------------------------------------- LZW */

typedef struct Lzw {
    unsigned short prefix[GIF_DICT_SIZE];
    unsigned char  suffix[GIF_DICT_SIZE];
    unsigned char  stack[GIF_DICT_SIZE];
    int            stack_size;
    int            code_size;
    int            clear_code;
    int            eoi_code;
    int            next_code;
    int            prev;
    int            first_byte;
    unsigned int   bitbuf;
    int            nbits;
} Lzw;

typedef struct LzwReader {
    unsigned char  block[256];
    int            pos, len;
    bool           ended;
} LzwReader;

/* 1: a byte is in *out; 0: the stream ended; -1: truncated; -2: cancelled. */
static int lzw_byte(GifCtx* c, LzwReader* r, int* out)
{
    while (r->pos >= r->len) {
        if (r->ended) return 0;
        int blen = gif_byte(c);
        if (blen == -2) return -2;
        if (blen == -1) {
            util_set_error("the frame data is truncated");
            return -1;
        }
        if (blen == 0) { r->ended = true; return 0; }
        if (!gif_read(c, r->block, (size_t)blen)) {
            util_set_error("the frame data is truncated");
            return -1;
        }
        r->pos = 0;
        r->len = blen;
    }
    *out = r->block[r->pos++];
    return 1;
}

/* Same statuses as lzw_byte: 1 when a code is in *out. */
static int lzw_code(GifCtx* c, LzwReader* r, Lzw* l, int* out)
{
    while (l->nbits < l->code_size) {
        int b;
        int st = lzw_byte(c, r, &b);
        if (st != 1) return st;
        l->bitbuf |= (unsigned int)b << l->nbits;
        l->nbits += 8;
    }
    *out = (int)(l->bitbuf & (unsigned int)((1u << l->code_size) - 1u));
    l->bitbuf >>= l->code_size;
    l->nbits -= l->code_size;
    return 1;
}

static bool gif_decode_pixels(GifCtx* c, int frame_index, const GifFrame* f,
                              const unsigned char* pal, int entries, int min_bits)
{
    Lzw l;
    memset(&l, 0, sizeof(l));
    l.code_size  = min_bits + 1;
    l.clear_code = 1 << min_bits;
    l.eoi_code   = l.clear_code + 1;
    l.next_code  = l.eoi_code + 1;
    l.prev       = -1;

    LzwReader r;
    memset(&r, 0, sizeof(r));

    int fx = 0, fy = 0, pass = 0, step = g_pass_step[0];
    size_t total = (size_t)f->w * (size_t)f->h;
    size_t got   = 0;

    while (got < total) {
        if (l.stack_size == 0) {
            int code;
            int st = lzw_code(c, &r, &l, &code);
            if (st != 1) return false;              /* the message is already set */
            if (st == 0) break;                     /* the sub-blocks ended */
            if (code == l.clear_code) {
                l.code_size = min_bits + 1;
                l.next_code = l.eoi_code + 1;
                l.prev      = -1;
                continue;
            }
            if (code == l.eoi_code) break;
            if (code > l.next_code) {
                util_set_error("frame %d uses LZW code %d, which the dictionary "
                               "has not defined", frame_index, code);
                return false;
            }

            if (l.prev < 0) {
                l.stack[l.stack_size++] = (unsigned char)code;
                l.first_byte = code;
                l.prev       = code;
            } else {
                int adj = code;
                if (adj == l.next_code) {          /* the code created by the previous pair */
                    l.stack[l.stack_size++] = (unsigned char)l.first_byte;
                    adj = l.prev;
                }
                while (adj >= l.clear_code) {
                    if (l.stack_size >= GIF_DICT_SIZE) {
                        util_set_error("frame %d expands past the dictionary limit",
                                       frame_index);
                        return false;
                    }
                    l.stack[l.stack_size++] = l.suffix[adj];
                    adj = l.prefix[adj];
                }
                l.first_byte = adj;
                l.stack[l.stack_size++] = (unsigned char)adj;

                if (l.next_code < GIF_DICT_SIZE) {
                    l.prefix[l.next_code] = (unsigned short)l.prev;
                    l.suffix[l.next_code] = (unsigned char)l.first_byte;
                    ++l.next_code;
                    if (l.next_code >= (1 << l.code_size) && l.code_size < GIF_CODE_BITS)
                        ++l.code_size;
                }
                l.prev = code;
            }
        }

        int idx = l.stack[--l.stack_size];
        ++got;

        int px = f->x + fx, py = f->y + fy;
        if (idx != f->transparent && px >= 0 && py >= 0 && px < c->w && py < c->h) {
            if (idx >= entries) idx = entries - 1;
            pixel_bgra* out = c->canvas.bgra + (size_t)py * (size_t)c->w + (size_t)px;
            *out = pixel_bgra_of(pal[idx * 3 + 2], pal[idx * 3 + 1],
                                 pal[idx * 3], 255);
        }

        if (++fx == f->w) {
            fx = 0;
            if (f->interlaced) {
                fy += step;
                while (fy >= f->h) {
                    if (++pass == 4) { fy = f->h; break; }
                    fy   = g_pass_start[pass];
                    step = g_pass_step[pass];
                }
            } else {
                ++fy;
            }
        }
    }

    if (got != total) {
        util_set_error("the frame data ends after %zu of %zu pixels "
                       "(LZW code size %d)", got, total, min_bits);
        return false;
    }

    /* The rest of this frame's compressed stream is consumed, so the cursor
     * sits on the following block marker. */
    while (!r.ended) {
        int blen = gif_byte(c);
        if (blen == -2) return false;
        if (blen < 0) {
            util_set_error("the frame data is truncated");
            return false;
        }
        if (blen == 0) break;
        if (!gif_read(c, r.block, (size_t)blen)) {
            util_set_error("the frame data is truncated");
            return false;
        }
    }
    return true;
}

/* ------------------------------------------------------------ compositing */

static void gif_apply_disposal(GifCtx* c, const GifFrame* f)
{
    int x0, y0, x1, y1;
    gif_frame_rect(f, c->w, c->h, &x0, &y0, &x1, &y1);
    if (x1 <= x0 || y1 <= y0) return;

    if (f->dispose == GIF_DISPOSE_CLEAR) {
        for (int y = y0; y < y1; ++y) {
            pixel_bgra* p = c->canvas.bgra + (size_t)y * (size_t)c->w + (size_t)x0;
            memset(p, 0, (size_t)(x1 - x0) * sizeof(pixel_bgra));
        }
        image_set_alpha(&c->canvas, ALPHA_YES);   /* the cleared rect has alpha 0 */
    } else if (f->dispose == GIF_DISPOSE_RESTORE &&
               c->scratch_valid && c->scratch_x0 == x0 && c->scratch_y0 == y0 &&
               c->scratch_x1 == x1 && c->scratch_y1 == y1) {
        size_t span = (size_t)(x1 - x0);
        for (int y = y0; y < y1; ++y) {
            memcpy(c->canvas.bgra + (size_t)y * (size_t)c->w + (size_t)x0,
                   c->scratch + (size_t)(y - y0) * span,
                   span * sizeof(pixel_bgra));
        }
        image_set_alpha(&c->canvas, ALPHA_UNKNOWN);
    }
    c->scratch_valid = false;
}

static bool gif_frame_is_whole_opaque(const GifCtx* c, const GifFrame* f);

/* Draw the frame at the current position onto the canvas. */
static LoadStatus gif_paint_here(GifCtx* c, const GifFrame* f,
                                 const unsigned char* pal, int index, int min_bits)
{
    c->scratch_valid = false;
    if (f->dispose == GIF_DISPOSE_RESTORE) {
        int x0, y0, x1, y1;
        gif_frame_rect(f, c->w, c->h, &x0, &y0, &x1, &y1);
        if (x1 > x0 && y1 > y0) {
            size_t need = (size_t)(x1 - x0) * (size_t)(y1 - y0);
            if (c->scratch_cap < need) {
                free(c->scratch);
                c->scratch = malloc(need * sizeof(pixel_bgra));
                if (!c->scratch) {
                    c->scratch_cap = 0;
                    util_set_error("out of memory for the disposal buffer");
                    return LOAD_ERROR;
                }
                c->scratch_cap = need;
            }
            size_t span = (size_t)(x1 - x0);
            for (int y = y0; y < y1; ++y)
                memcpy(c->scratch + (size_t)(y - y0) * span,
                       c->canvas.bgra + (size_t)y * (size_t)c->w + (size_t)x0,
                       span * sizeof(pixel_bgra));
            c->scratch_x0 = x0; c->scratch_y0 = y0;
            c->scratch_x1 = x1; c->scratch_y1 = y1;
            c->scratch_valid = true;
        }
    }

    if (!gif_decode_pixels(c, index, f, pal, f->palette_entries, min_bits))
        return c->cancelled ? LOAD_CANCELLED : LOAD_ERROR;

    /* A frame that fills the whole canvas with opaque pixels settles it; a
     * transparent index or a partial frame leaves pixels of the earlier canvas. */
    image_set_alpha(&c->canvas, gif_frame_is_whole_opaque(c, f) ? ALPHA_NO : ALPHA_UNKNOWN);
    return LOAD_OK;
}

/* Frame `index` reaches the canvas. */
static LoadStatus gif_paint(GifCtx* c, int index)
{
    GifFrame fresh;
    unsigned char pal[GIF_PALETTE * 3];

    if (c->sequential) {
        for (;;) {
            int marker;
            if (c->pending_descriptor) {
                marker = 0x2C;
                c->pending_descriptor = false;
            } else {
                marker = gif_byte(c);
                if (c->cancelled) return LOAD_CANCELLED;
                if (marker < 0) {
                    util_set_error("the GIF ends without a trailer");
                    return LOAD_ERROR;
                }
                if (marker == 0x3B) return LOAD_END;
                if (marker == 0x21) {
                    if (!gif_read_extension(c)) return c->cancelled ? LOAD_CANCELLED : LOAD_ERROR;
                    continue;
                }
                if (marker != 0x2C) {
                    util_set_error("the GIF has an unexpected block byte 0x%02X", marker);
                    return LOAD_ERROR;
                }
            }

            if (!gif_read_descriptor(c, &fresh, pal))
                return c->cancelled ? LOAD_CANCELLED : LOAD_ERROR;
            fresh.offset      = -1;
            fresh.delay_ms    = gif_delay_ms(c->pending_delay);
            fresh.dispose     = c->pending_dispose;
            fresh.transparent = c->pending_transparent;

            int min_bits = gif_byte(c);
            if (c->cancelled) return LOAD_CANCELLED;
            if (min_bits < 0 || min_bits > GIF_CODE_BITS) {
                util_set_error("frame %d has no usable LZW code size", index);
                return LOAD_ERROR;
            }
            if (!buf_reserve(&c->index, c->index.len + sizeof(fresh))) {
                util_set_error("out of memory for the frame index");
                return LOAD_ERROR;
            }
            buf_append(&c->index, &fresh, sizeof(fresh));
            c->frames = index + 1;
            c->pending_delay       = 0;
            c->pending_dispose     = GIF_DISPOSE_UNSPECIFIED;
            c->pending_transparent = -1;
            return gif_paint_here(c, gif_frame(c, index), pal, index, min_bits);
        }
    }

    const GifFrame* f = gif_frame(c, index);
    if (!source_seek(&c->src, f->offset)) {
        util_set_error("frame %d cannot be re-read", index);
        return LOAD_ERROR;
    }

    int marker = gif_byte(c);
    if (c->cancelled) return LOAD_CANCELLED;
    if (marker != 0x2C) {
        util_set_error("frame %d has no image descriptor", index);
        return LOAD_ERROR;
    }

    if (!gif_read_descriptor(c, &fresh, pal)) return c->cancelled ? LOAD_CANCELLED : LOAD_ERROR;

    int min_bits = gif_byte(c);
    if (c->cancelled) return LOAD_CANCELLED;
    if (min_bits < 0 || min_bits > GIF_CODE_BITS) {
        util_set_error("frame %d has no usable LZW code size", index);
        return LOAD_ERROR;
    }

    return gif_paint_here(c, f, pal, index, min_bits);
}

static LoadStatus gif_composite(GifCtx* c, int index)
{
    while (c->cursor < index) {
        if (c->cursor >= 0) gif_apply_disposal(c, gif_frame(c, c->cursor));
        LoadStatus st = gif_paint(c, c->cursor + 1);
        if (st != LOAD_OK) return st;
        c->cursor = c->cursor + 1;
    }
    return LOAD_OK;
}

/* A frame that covers the whole screen with opaque pixels carries its own
 * history: nothing painted before it survives. */
static bool gif_frame_is_whole_opaque(const GifCtx* c, const GifFrame* f)
{
    return f->x == 0 && f->y == 0 && f->w == c->w && f->h == c->h &&
           f->transparent < 0 && f->dispose != GIF_DISPOSE_RESTORE;
}

static void gif_rewind(GifCtx* c)
{
    c->cursor = -1;
    c->scratch_valid = false;
    if (image_is_valid(&c->canvas)) {
        memset(c->canvas.bgra, 0, image_byte_count(&c->canvas));
        image_set_alpha(&c->canvas, ALPHA_YES);   /* a cleared canvas is fully transparent */
    }
}

/* The canvas becomes `out`, exactly. */
static bool gif_deliver(GifCtx* c, Image* out)
{
    return image_copy(out, &c->canvas);
}

LoadStatus dec_gif_first(LoaderCtx* ctx_, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie)
{
    GifCtx* c = (GifCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);
    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;
    c->cancelled     = false;

    gif_rewind(c);
    LoadStatus st = gif_composite(c, 0);
    if (st == LOAD_END) {
        util_set_error("the GIF contains no image data");
        return LOAD_ERROR;
    }
    if (st != LOAD_OK) return st;

    if (!gif_deliver(c, &c->frame0)) {
        util_set_error("out of memory for the first frame");
        return LOAD_ERROR;
    }
    if (!loader_hand_over_frame(out, &c->frame0, last_call, c->streaming)) {
        util_set_error("out of memory for the first frame");
        return LOAD_ERROR;
    }

    if (info) {
        info->index    = 0;
        info->delay_ms = gif_frame(c, 0)->delay_ms;
    }
    return LOAD_OK;
}

LoadStatus dec_gif_next(LoaderCtx* ctx_, Image* inout, FrameInfo* info,
                        CancelCheckFn cancel, void* cancel_cookie)
{
    GifCtx* c = (GifCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(inout != NULL);
    if (!c->sequential && c->cursor + 1 >= c->frames) return LOAD_END;

    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;
    c->cancelled     = false;

    LoadStatus st = gif_composite(c, c->cursor + 1);
    if (st != LOAD_OK) return st;

    if (!gif_deliver(c, inout)) {
        util_set_error("out of memory for frame %d", c->cursor);
        return LOAD_ERROR;
    }
    if (info) {
        info->index    = c->cursor;
        info->delay_ms = gif_frame(c, c->cursor)->delay_ms;
    }
    return LOAD_OK;
}

LoadStatus dec_gif_seek(LoaderCtx* ctx_, int frame_index, Image* out, FrameInfo* info,
                        CancelCheckFn cancel, void* cancel_cookie)
{
    GifCtx* c = (GifCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);

    if (c->sequential) {
        util_set_error("the frames of a GIF without a re-windable handle "
                       "cannot be addressed by index");
        return LOAD_ERROR;
    }
    if (frame_index < 0 || frame_index >= c->frames) {
        util_set_error("frame %d is outside the %d frames", frame_index, c->frames);
        return LOAD_ERROR;
    }

    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;
    c->cancelled     = false;

    LoadStatus st;

    if (frame_index == c->cursor) {
        st = LOAD_OK;
    } else if (frame_index > c->cursor) {
        /* The stream already sits before the target: walk forward. */
        st = gif_composite(c, frame_index);
    } else if (gif_frame_is_whole_opaque(c, gif_frame(c, frame_index))) {
        /* Nothing earlier is visible: read the frame on its own. */
        gif_rewind(c);
        st = gif_paint(c, frame_index);
        if (st == LOAD_OK) c->cursor = frame_index;
    } else {
        gif_rewind(c);
        st = gif_composite(c, frame_index);
    }

    if (st != LOAD_OK) return st;

    if (!gif_deliver(c, out)) {
        util_set_error("out of memory for frame %d", frame_index);
        return LOAD_ERROR;
    }
    if (info) {
        info->index    = frame_index;
        info->delay_ms = gif_frame(c, frame_index)->delay_ms;
    }
    return LOAD_OK;
}

void dec_gif_close(LoaderCtx* ctx_)
{
    gif_release((GifCtx*)ctx_);
}
