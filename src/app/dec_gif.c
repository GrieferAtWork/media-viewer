#include "definc.h"
//

#include "dec_gif.h"

#include <stdio.h>
#include <string.h>

#include "util.h"
#include "image.h"
#include "mediatype.h"

/* --------------------------------------------------------------------------
   The GIF decoder.

   open reads the header and walks every block, indexing each image descriptor
   by its file offset. Nothing is decompressed there, so the frame count, the
   delays and the loop count are known before a single pixel is decoded, and a
   frame can be reached directly.

   Frames composite onto the canvas: the logical screen as BGRA, alpha 0 where
   nothing has been painted. A transparent palette index writes nothing;
   disposal 2 clears the frame's region; disposal 3 restores the region from a
   scratch copy taken before the frame was painted. Disposal is applied before
   the next frame is painted, so a delivered frame shows exactly what it drew.
   next() continues from the canvas; first() and seek() rewind it and replay
   frames from the start, which makes any frame index reproducible.

   LZW codes arrive in sub-blocks of at most 255 bytes; reading one sub-block
   is a unit of work, and the cancel predicate is consulted at every one.
   -------------------------------------------------------------------------- */

#define GIF_CODE_BITS  12                          /* the format's own LZW ceiling */
#define GIF_DICT_SIZE  (1 << GIF_CODE_BITS)
#define GIF_PALETTE    256                         /* a colour table holds at most 256 entries */

enum {
    GIF_DISPOSE_UNSPECIFIED = 0,
    GIF_DISPOSE_LEAVE       = 1,
    GIF_DISPOSE_CLEAR       = 2,
    GIF_DISPOSE_RESTORE     = 3
};

typedef struct GifFrame {
    long long  offset;            /* file position of the image descriptor */
    int        x, y, w, h;        /* the frame's rectangle on the logical screen */
    int        delay_ms;
    int        transparent;       /* palette index, -1 when the frame has none */
    int        dispose;
    int        palette_entries;   /* entries in the palette this frame uses */
    bool       local_palette;
    bool       interlaced;
} GifFrame;

typedef struct GifCtx {
    char*           path;
    FILE*           file;
    int             w, h;         /* the logical screen */
    int             frames;
    int             loops;        /* 0 = forever, 1 = once */
    bool            streaming;
    int             cursor;       /* the frame the canvas currently holds, -1 when rewound */
    int             global_entries;
    unsigned char   palette[GIF_PALETTE * 3];
    Buf             index;        /* one GifFrame per image descriptor */
    Image           canvas;
    Image           frame0;

    unsigned char*  scratch;      /* disposal 3 save area */
    size_t          scratch_cap;
    int             scratch_x0, scratch_y0, scratch_x1, scratch_y1;
    bool            scratch_valid;

    CancelCheckFn   cancel;
    void*           cancel_cookie;
    bool            cancelled;
} GifCtx;

/* Interlaced GIFs paint four passes: rows 0,8,16... then 4,12,... then 2,6,...
   then the odd rows. */
static const int g_pass_start[4] = { 0, 4, 2, 1 };
static const int g_pass_step[4]  = { 8, 8, 4, 2 };

static const GifFrame* gif_frame(const GifCtx* c, int i)
{
    return (const GifFrame*)c->index.data + i;
}

/* -2: cancelled, -1: end of file. */
static int gif_byte(GifCtx* c)
{
    if (c->cancelled) return -2;
    if (c->cancel && c->cancel(c->cancel_cookie)) {
        c->cancelled = true;
        return -2;
    }
    return fgetc(c->file);
}

static bool gif_read(GifCtx* c, void* dst, size_t n)
{
    if (c->cancelled) return false;
    if (c->cancel && c->cancel(c->cancel_cookie)) {
        c->cancelled = true;
        return false;
    }
    return n == 0 || fread(dst, 1, n, c->file) == n;
}

static void gif_release(GifCtx* c)
{
    if (!c) return;
    if (c->file) fclose(c->file);
    buf_free(&c->index);
    image_free(&c->canvas);
    image_free(&c->frame0);
    free(c->scratch);
    free(c->path);
    free(c);
}

static void gif_frame_rect(const GifFrame* f, int w, int h, int* x0, int* y0, int* x1, int* y1)
{
    *x0 = f->x < 0 ? 0 : f->x;
    *y0 = f->y < 0 ? 0 : f->y;
    *x1 = f->x + f->w > w ? w : f->x + f->w;
    *y1 = f->y + f->h > h ? h : f->y + f->h;
}

/* ------------------------------------------------------------- header + index */

/* Walk the block stream, recording every image descriptor. */
static bool gif_index_frames(GifCtx* c)
{
    int delay      = 0;
    int dispose    = GIF_DISPOSE_UNSPECIFIED;
    int transparent = -1;
    unsigned char chunk[256];
    unsigned char local_palette[GIF_PALETTE * 3];

    for (;;) {
        long long pos   = _ftelli64(c->file);
        int marker      = gif_byte(c);
        if (c->cancelled) return false;
        if (marker < 0) {
            util_set_error("the GIF \"%s\" ends without a trailer", c->path);
            return false;
        }

        if (marker == 0x3B) break;               /* ';' - the trailer */

        if (marker == 0x21) {                    /* '!' - an extension */
            int label = gif_byte(c);
            if (label < 0) {
                util_set_error("the extension in the GIF \"%s\" is truncated", c->path);
                return false;
            }
            Buf data;
            buf_init(&data);
            for (;;) {
                int len = gif_byte(c);
                if (c->cancelled) { buf_free(&data); return false; }
                if (len < 0) {
                    util_set_error("the extension in the GIF \"%s\" is truncated", c->path);
                    buf_free(&data);
                    return false;
                }
                if (len == 0) break;
                if (!gif_read(c, chunk, (size_t)len)) {
                    util_set_error("the extension in the GIF \"%s\" is truncated", c->path);
                    buf_free(&data);
                    return false;
                }
                buf_append(&data, chunk, (size_t)len);
            }

            if (label == 0xF9 && data.len >= 4) {              /* graphic control */
                dispose    = (data.data[0] >> 2) & 7;
                delay      = (int)(data.data[1] | (data.data[2] << 8)) * 10;
                transparent = (data.data[0] & 1) ? (unsigned char)data.data[3] : -1;
            } else if (label == 0xFF && data.len >= 14 &&
                       memcmp(data.data, "NETSCAPE2.0", 11) == 0 &&
                       data.data[11] == 1) {              /* loop count */
                c->loops = data.data[12] | (data.data[13] << 8);
            }
            buf_free(&data);
            continue;
        }

        if (marker == 0x2C) {                    /* ',' - an image descriptor */
            unsigned char head[9];
            if (!gif_read(c, head, 9)) {
                util_set_error("the image descriptor in the GIF \"%s\" is truncated", c->path);
                return false;
            }

            GifFrame f;
            f.offset      = pos;
            f.x           = head[0] | (head[1] << 8);
            f.y           = head[2] | (head[3] << 8);
            f.w           = head[4] | (head[5] << 8);
            f.h           = head[6] | (head[7] << 8);
            f.interlaced  = (head[8] & 0x40) != 0;
            f.local_palette = (head[8] & 0x80) != 0;
            f.delay_ms    = delay;
            f.dispose     = dispose;
            f.transparent = transparent;
            f.palette_entries = f.local_palette ? (2 << (head[8] & 7)) : c->global_entries;
            if (f.palette_entries > GIF_PALETTE) f.palette_entries = GIF_PALETTE;

            if (f.w <= 0 || f.h <= 0) {
                util_set_error("the GIF \"%s\" has a %dx%d frame", c->path, f.w, f.h);
                return false;
            }
            if (f.palette_entries == 0) {
                util_set_error("the frame in the GIF \"%s\" has no color table", c->path);
                return false;
            }
            if (f.local_palette &&
                !gif_read(c, local_palette, (size_t)f.palette_entries * 3)) {
                util_set_error("the local palette of the GIF \"%s\" is truncated", c->path);
                return false;
            }

            int min_bits = gif_byte(c);
            if (c->cancelled) return false;
            if (min_bits < 0) {
                util_set_error("the frame data of the GIF \"%s\" is truncated", c->path);
                return false;
            }
            if (min_bits > GIF_CODE_BITS) {
                util_set_error("the GIF \"%s\" declares a %d-bit LZW code size", c->path, min_bits);
                return false;
            }

            for (;;) {                          /* skip the compressed stream */
                int len = gif_byte(c);
                if (c->cancelled) return false;
                if (len < 0) {
                    util_set_error("the frame data of the GIF \"%s\" is truncated", c->path);
                    return false;
                }
                if (len == 0) break;
                if (!gif_read(c, chunk, (size_t)len)) {
                    util_set_error("the frame data of the GIF \"%s\" is truncated", c->path);
                    return false;
                }
            }

            buf_append(&c->index, &f, sizeof(f));
            delay      = 0;
            dispose    = GIF_DISPOSE_UNSPECIFIED;
            transparent = -1;
            continue;
        }

        util_set_error("the GIF \"%s\" has an unexpected block byte 0x%02X", c->path, marker);
        return false;
    }

    c->frames = (int)(c->index.len / sizeof(GifFrame));
    if (c->frames == 0) {
        util_set_error("the GIF \"%s\" contains no image data", c->path);
        return false;
    }
    return true;
}

static bool gif_read_header(GifCtx* c, LoaderInfo* info)
{
    char magic[6];
    if (!gif_read(c, magic, 6)) {
        util_set_error("the GIF \"%s\" is shorter than its header", c->path);
        return false;
    }
    if (memcmp(magic, "GIF87a", 6) != 0 && memcmp(magic, "GIF89a", 6) != 0) {
        util_set_error("\"%s\" is not a GIF: it starts with \"%c%c%c%c%c%c\"",
                       c->path, magic[0], magic[1], magic[2], magic[3], magic[4], magic[5]);
        return false;
    }

    unsigned char screen[7];
    if (!gif_read(c, screen, 7)) {
        util_set_error("the screen descriptor of the GIF \"%s\" is truncated", c->path);
        return false;
    }
    c->w = screen[0] | (screen[1] << 8);
    c->h = screen[2] | (screen[3] << 8);
    if (c->w <= 0 || c->h <= 0) {
        util_set_error("the GIF \"%s\" declares a %dx%d screen", c->path, c->w, c->h);
        return false;
    }

    c->global_entries = (screen[4] & 0x80) ? (2 << (screen[4] & 7)) : 0;
    if (c->global_entries > GIF_PALETTE) c->global_entries = GIF_PALETTE;
    if (c->global_entries && !gif_read(c, c->palette, (size_t)c->global_entries * 3)) {
        util_set_error("the colour table of the GIF \"%s\" is truncated", c->path);
        return false;
    }
    c->loops = 1;

    if (!gif_index_frames(c)) return false;

    if (!image_alloc(&c->canvas, c->w, c->h)) {
        util_set_error("out of memory for the %dx%d canvas of \"%s\"", c->w, c->h, c->path);
        return false;
    }

    info->width  = c->w;
    info->height = c->h;
    info->frames = c->frames;
    info->loops  = c->loops;
    return true;
}

LoadStatus dec_gif_open(const char* path, const MediaProbe* probe, const LoaderOptions* opts,
                        CancelCheckFn cancel, void* cancel_cookie,
                        LoaderCtx** ctx, LoaderInfo* info)
{
    (void)probe;
    if (!path || !ctx || !info) return LOAD_ERROR;
    *ctx = NULL;

    FILE* file = file_open_read(path);
    if (!file) {
        util_set_error("the GIF \"%s\" could not be opened", path);
        return LOAD_ERROR;
    }

    GifCtx* c = (GifCtx*)heap_alloc_zero(sizeof(GifCtx));
    if (!c) {
        fclose(file);
        util_set_error("out of memory for the GIF context of \"%s\"", path);
        return LOAD_ERROR;
    }
    c->path          = heap_strdup(path);
    c->file          = file;
    c->streaming     = opts ? opts->stream_frames : true;
    c->cursor        = -1;
    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;
    buf_init(&c->index);
    image_init(&c->canvas);
    image_init(&c->frame0);

    if (!c->path || !gif_read_header(c, info)) {
        if (!c->path) util_set_error("out of memory for the GIF path \"%s\"", path);
        LoadStatus st = c->cancelled ? LOAD_CANCELLED : LOAD_ERROR;
        gif_release(c);
        return st;
    }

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
            util_set_error("the frame data of the GIF \"%s\" is truncated", c->path);
            return -1;
        }
        if (blen == 0) { r->ended = true; return 0; }
        if (!gif_read(c, r->block, (size_t)blen)) {
            util_set_error("the frame data of the GIF \"%s\" is truncated", c->path);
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
            if (st == -2) return false;                  /* cancelled */
            if (st == -1) return false;                  /* the message is already set */
            if (st == 0) break;                          /* the sub-blocks ended */
            if (code == l.clear_code) {
                l.code_size = min_bits + 1;
                l.next_code = l.eoi_code + 1;
                l.prev      = -1;
                continue;
            }
            if (code == l.eoi_code) break;
            if (code > l.next_code) {
                util_set_error("frame %d of the GIF \"%s\" uses LZW code %d, which the "
                               "dictionary has not defined", frame_index, c->path, code);
                return false;
            }

            if (l.prev < 0) {
                l.stack[l.stack_size++] = (unsigned char)code;
                l.first_byte = code;
                l.prev       = code;
            } else {
                int adj = code;
                if (adj == l.next_code) {              /* the code created by the previous pair */
                    l.stack[l.stack_size++] = (unsigned char)l.first_byte;
                    adj = l.prev;
                }
                while (adj >= l.clear_code) {
                    if (l.stack_size >= GIF_DICT_SIZE) {
                        util_set_error("frame %d of the GIF \"%s\" expands past the "
                                       "dictionary limit", frame_index, c->path);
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
            unsigned char* out = c->canvas.bgra + ((size_t)py * (size_t)c->w + (size_t)px) * 4;
            out[0] = pal[idx * 3 + 2];
            out[1] = pal[idx * 3 + 1];
            out[2] = pal[idx * 3 + 0];
            out[3] = 255;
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
        util_set_error("the GIF frame data of \"%s\" ends after %zu of %zu pixels "
                       "(LZW code size %d)", c->path, got, total, min_bits);
        return false;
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
            unsigned char* p = c->canvas.bgra + ((size_t)y * (size_t)c->w + (size_t)x0) * 4;
            memset(p, 0, (size_t)(x1 - x0) * 4);
        }
    } else if (f->dispose == GIF_DISPOSE_RESTORE &&
               c->scratch_valid && c->scratch_x0 == x0 && c->scratch_y0 == y0 &&
               c->scratch_x1 == x1 && c->scratch_y1 == y1) {
        for (int y = y0; y < y1; ++y) {
            memcpy(c->canvas.bgra + ((size_t)y * (size_t)c->w + (size_t)x0) * 4,
                   c->scratch + ((size_t)(y - y0) * (size_t)(x1 - x0)) * 4,
                   (size_t)(x1 - x0) * 4);
        }
    }
    c->scratch_valid = false;
}

static bool gif_paint(GifCtx* c, int index)
{
    const GifFrame* f = gif_frame(c, index);

    if (_fseeki64(c->file, f->offset, SEEK_SET) != 0) {
        util_set_error("the GIF \"%s\" cannot seek to frame %d", c->path, index);
        return false;
    }

    int marker = gif_byte(c);
    if (c->cancelled) return false;
    if (marker != 0x2C) {
        util_set_error("frame %d of the GIF \"%s\" has no image descriptor", index, c->path);
        return false;
    }

    unsigned char head[9];
    if (!gif_read(c, head, 9)) {
        util_set_error("the descriptor of frame %d of the GIF \"%s\" is truncated", index, c->path);
        return false;
    }

    unsigned char pal[GIF_PALETTE * 3];
    int entries = f->palette_entries;
    if (f->local_palette) {
        if (!gif_read(c, pal, (size_t)entries * 3)) {
            util_set_error("the local palette of frame %d of the GIF \"%s\" is truncated",
                           index, c->path);
            return false;
        }
    } else {
        memcpy(pal, c->palette, (size_t)entries * 3);
    }

    int min_bits = gif_byte(c);
    if (c->cancelled) return false;
    if (min_bits < 0 || min_bits > GIF_CODE_BITS) {
        util_set_error("frame %d of the GIF \"%s\" has no usable LZW code size", index, c->path);
        return false;
    }

    c->scratch_valid = false;
    if (f->dispose == GIF_DISPOSE_RESTORE) {
        int x0, y0, x1, y1;
        gif_frame_rect(f, c->w, c->h, &x0, &y0, &x1, &y1);
        if (x1 > x0 && y1 > y0) {
            size_t need = (size_t)(x1 - x0) * (size_t)(y1 - y0) * 4;
            if (c->scratch_cap < need) {
                free(c->scratch);
                c->scratch = heap_alloc(need);
                if (!c->scratch) {
                    c->scratch_cap = 0;
                    util_set_error("out of memory for the disposal buffer of \"%s\"", c->path);
                    return false;
                }
                c->scratch_cap = need;
            }
            for (int y = y0; y < y1; ++y)
                memcpy(c->scratch + ((size_t)(y - y0) * (size_t)(x1 - x0)) * 4,
                       c->canvas.bgra + ((size_t)y * (size_t)c->w + (size_t)x0) * 4,
                       (size_t)(x1 - x0) * 4);
            c->scratch_x0 = x0; c->scratch_y0 = y0;
            c->scratch_x1 = x1; c->scratch_y1 = y1;
            c->scratch_valid = true;
        }
    }

    if (!gif_decode_pixels(c, index, f, pal, entries, min_bits)) return false;

    /* The frame has been delivered as painted; its disposal takes effect
       before the next one is drawn. */
    return true;
}

static bool gif_composite(GifCtx* c, int index)
{
    while (c->cursor < index) {
        if (c->cursor >= 0) gif_apply_disposal(c, gif_frame(c, c->cursor));
        if (!gif_paint(c, c->cursor + 1)) return false;
        c->cursor = c->cursor + 1;
    }
    return true;
}

static void gif_rewind(GifCtx* c)
{
    c->cursor = -1;
    c->scratch_valid = false;
    if (image_is_valid(&c->canvas))
        memset(c->canvas.bgra, 0, image_byte_count(&c->canvas));
}

static bool buffer_has_alpha(const unsigned char* bgra, size_t pixels)
{
    for (size_t i = 3; i < pixels * 4; i += 4)
        if (bgra[i] < 255) return true;
    return false;
}

/* The canvas becomes `out`, exactly. */
static bool gif_deliver(GifCtx* c, Image* out)
{
    c->canvas.has_alpha = buffer_has_alpha(c->canvas.bgra, (size_t)c->w * (size_t)c->h);
    if (!image_reuse(out, c->w, c->h)) return false;
    memcpy(out->bgra, c->canvas.bgra, image_byte_count(&c->canvas));
    out->has_alpha = c->canvas.has_alpha;
    return true;
}

LoadStatus dec_gif_first(LoaderCtx* ctx_, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie)
{
    GifCtx* c = (GifCtx*)ctx_;
    if (!c || !out) return LOAD_ERROR;
    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;
    c->cancelled     = false;

    gif_rewind(c);
    if (!gif_composite(c, 0))
        return c->cancelled ? LOAD_CANCELLED : LOAD_ERROR;

    if (!gif_deliver(c, &c->frame0)) {
        util_set_error("out of memory for the first frame of \"%s\"", c->path);
        return LOAD_ERROR;
    }
    if (!loader_hand_over_frame(out, &c->frame0, last_call, c->streaming)) {
        util_set_error("out of memory for the first frame of \"%s\"", c->path);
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
    if (!c || !inout) return LOAD_ERROR;
    if (c->cursor + 1 >= c->frames) return LOAD_END;

    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;
    c->cancelled     = false;

    if (!gif_composite(c, c->cursor + 1))
        return c->cancelled ? LOAD_CANCELLED : LOAD_ERROR;

    if (!gif_deliver(c, inout)) {
        util_set_error("out of memory for frame %d of \"%s\"", c->cursor, c->path);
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
    if (!c || !out) return LOAD_ERROR;

    if (frame_index < 0 || frame_index >= c->frames) {
        util_set_error("frame %d is outside the %d frames of \"%s\"",
                       frame_index, c->frames, c->path);
        return LOAD_ERROR;
    }

    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;
    c->cancelled     = false;

    gif_rewind(c);
    if (!gif_composite(c, frame_index))
        return c->cancelled ? LOAD_CANCELLED : LOAD_ERROR;

    if (!gif_deliver(c, out)) {
        util_set_error("out of memory for frame %d of \"%s\"", frame_index, c->path);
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
