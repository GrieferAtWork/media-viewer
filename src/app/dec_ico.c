#include "definc.h"
//

#include "dec_ico.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../external/libpng/include/png.h"

#include "util.h"
#include "image.h"
#include "loader.h"
#include "stream.h"

/* --------------------------------------------------------------------------
   The icon decoder: .ico files.

   | part           | size                                   |
   |----------------|----------------------------------------|
   | header         | 6 bytes: 00 00, type, image count     |
   | directory      | 16 bytes per image: size, colours, bpp,
                      offset into the file, image length     |
   | images         | one per directory entry, in file order |

   Each entry is a frame. Its size comes from the directory, where 0 means 256;
   the image at the entry's offset is either a bare BITMAPINFOHEADER - whose
   declared height counts the rows of the 1-bit AND mask that follows the pixels
   - or a whole PNG.

   A frame holds forever: the delay of every entry is FRAME_DELAY_FOREVER. The
   viewer shows one until the user asks for another, so an icon has no play
   state and no clock.

   The handle the probe opened is the only one used. A re-windable handle is
   positioned by entry offset; one that cannot be re-wound is walked in file
   order.
   -------------------------------------------------------------------------- */

#define ICO_HEADER_BYTES 6
#define ICO_ENTRY_BYTES  16
#define ICO_READ_BLOCK   4096

static unsigned le16(const unsigned char* p) { return (unsigned)(p[0] | (p[1] << 8)); }
static unsigned le32(const unsigned char* p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8) |
           ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24);
}

static bool is_png_head(const unsigned char* p, size_t len)
{
    return len >= 8 && p[0] == 0x89 && p[1] == 'P' && p[2] == 'N' && p[3] == 'G';
}

typedef struct IcoEntry {
    int       w, h;    /* the image's size; 0 in the directory means 256 */
    long long at;      /* where the image starts in the file             */
    long long len;     /* how many bytes the image holds                 */
} IcoEntry;

typedef struct IcoCtx {
    ByteSource  src;
    bool        streaming;    /* LoaderOptions.stream_frames              */
    int         frames;
    IcoEntry*   entries;
    long long   read_to;      /* how far a sequential handle has been read*/
    Image       frame0;       /* frame 0, kept for the loop until handed over */
    int         cursor;       /* the frame frame0 holds; -1 before the first */
} IcoCtx;

/* BMP rows are padded to a whole 4 bytes. */
static int bmp_row_stride(int w, int bpp)
{
    return (int)(((long long)w * bpp + 31) / 32) * 4;
}

static size_t bmp_mask_stride(int w)
{
    return ((size_t)w + 31) / 32 * 4;
}

/* Bit `x` of mask row `row`: 1 means transparent. */
static bool mask_bit(const unsigned char* mask, int w, int row, int x)
{
    size_t stride = bmp_mask_stride(w);
    return (mask[row * stride + (size_t)(x / 8)] >> (7 - (x % 8))) & 1u;
}

/* Read the bytes of entry `index` into a heap buffer. */
static LoadStatus ico_read_entry(IcoCtx* c, int index, unsigned char** out,
                                 CancelCheckFn cancel, void* cancel_cookie)
{
    const IcoEntry* e = &c->entries[index];

    if (c->src.seekable) {
        if (!source_seek(&c->src, e->at)) {
            util_set_error("the icon entry at %lld cannot be reached", e->at);
            return LOAD_ERROR;
        }
    } else {
        if (e->at < c->read_to) {
            util_set_error("icon entry %d sits before the point already read", index);
            return LOAD_ERROR;
        }
        if (!source_skip(&c->src, (size_t)(e->at - c->read_to))) {
            util_set_error("the icon entry at %lld cannot be reached", e->at);
            return LOAD_ERROR;
        }
    }

    unsigned char* data = (unsigned char*)malloc((size_t)e->len);
    if (!data) {
        util_set_error("out of memory for icon frame %d", index);
        return LOAD_ERROR;
    }

    size_t got = 0;
    while (got < (size_t)e->len) {
        if (cancel && cancel(cancel_cookie)) {
            free(data);
            return LOAD_CANCELLED;
        }

        size_t want = (size_t)e->len - got;
        if (want > ICO_READ_BLOCK) want = ICO_READ_BLOCK;

        size_t read = source_read(&c->src, data + got, want);
        if (read == 0) break;
        got += read;
    }

    if (got != (size_t)e->len) {
        free(data);
        util_set_error("the icon entry at %lld is truncated (%llu of %lld bytes readable)",
                       e->at, (unsigned long long)got, e->len);
        return LOAD_ERROR;
    }

    c->read_to = e->at + e->len;
    *out = data;
    return LOAD_OK;
}

/* A PNG entry: libpng's simplified reader, straight into the BGRA layout. */
static LoadStatus ico_decode_png(const unsigned char* data, size_t len, Image* out)
{
    png_image image;
    memset(&image, 0, sizeof(image));
    image.version = PNG_IMAGE_VERSION;

    if (!png_image_begin_read_from_memory(&image, data, len)) {
        util_set_error("libpng could not read the icon entry: %s", image.message);
        return LOAD_ERROR;
    }

    if (image.width == 0 || image.height == 0) {
        util_set_error("the icon entry decodes to a %ux%u image",
                       (unsigned)image.width, (unsigned)image.height);
        return LOAD_ERROR;
    }

    size_t bytes = (size_t)image.width * (size_t)image.height * 4;
    unsigned char* px = (unsigned char*)malloc(bytes);
    if (!px) {
        util_set_error("out of memory for a %ux%u icon frame",
                       (unsigned)image.width, (unsigned)image.height);
        return LOAD_ERROR;
    }

    image.format = PNG_FORMAT_BGRA;
    if (!png_image_finish_read(&image, NULL, px, 0, NULL)) {
        free(px);
        util_set_error("libpng could not decode the icon entry: %s", image.message);
        return LOAD_ERROR;
    }

    return image_set(out, (int)image.width, (int)image.height, px) ? LOAD_OK : LOAD_ERROR;
}

/* A BMP entry: the BITMAPINFOHEADER has no 'BM' signature, so the image begins
   with the header itself. */
static LoadStatus ico_decode_bmp(const IcoEntry* e, const unsigned char* data,
                                 size_t len, Image* out)
{
    if (len < 40 || le32(data) != 40) {
        util_set_error("the icon entry at %lld has no 40-byte BITMAPINFOHEADER", e->at);
        return LOAD_ERROR;
    }

    unsigned comp = le32(data + 16);
    if (comp != 0) {
        util_set_error("the icon entry at %lld is compressed (type %u); only uncompressed entries are read",
                       e->at, comp);
        return LOAD_ERROR;
    }

    int bpp = (int)le16(data + 14);
    if (bpp != 4 && bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32) {
        util_set_error("the icon entry at %lld uses %d bits per pixel", e->at, bpp);
        return LOAD_ERROR;
    }

    int w = e->w, h = e->h;
    int declared = (int)le32(data + 8);
    bool top_down = declared < 0;
    int header_rows = top_down ? -declared : declared;

    /* The header's height counts the mask rows when a mask is present. */
    bool has_mask = header_rows == 2 * h;
    if (header_rows != h && header_rows != 2 * h) {
        util_set_error("the icon entry at %lld declares %d rows; the directory says %d",
                       e->at, header_rows, h);
        return LOAD_ERROR;
    }

    size_t pixels_at = 40;
    int colors = (int)le32(data + 32);
    if (bpp <= 8) {
        if (colors <= 0 || colors > (1 << bpp)) colors = 1 << bpp;
        pixels_at += (size_t)colors * 4;
    }

    size_t stride = (size_t)bmp_row_stride(w, bpp);
    size_t needed = pixels_at + stride * (size_t)h + (has_mask ? bmp_mask_stride(w) * (size_t)h : 0);
    if (len < needed) {
        util_set_error("the icon entry at %lld is too short for its %dx%d pixels (%llu bytes read, %llu needed)",
                       e->at, w, h, (unsigned long long)len, (unsigned long long)needed);
        return LOAD_ERROR;
    }

    unsigned char* px = (unsigned char*)malloc((size_t)w * (size_t)h * 4);
    if (!px) {
        util_set_error("out of memory for a %dx%d icon frame", w, h);
        return LOAD_ERROR;
    }

    const unsigned char* pal   = data + 40;
    const unsigned char* mask  = data + pixels_at + stride * (size_t)h;

    for (int y = 0; y < h; ++y) {
        /* A bottom-up BMP stores its first row at the image's bottom. */
        int src_row  = top_down ? y : h - 1 - y;
        const unsigned char* row = data + pixels_at + stride * (size_t)src_row;
        unsigned char* dst = px + ((size_t)y * (size_t)w) * 4;

        for (int x = 0; x < w; ++x) {
            int r, g, b, a;

            switch (bpp) {
                case 32:
                    b = row[x * 4];     g = row[x * 4 + 1];
                    r = row[x * 4 + 2]; a = row[x * 4 + 3];
                    break;
                case 24:
                    b = row[x * 3]; g = row[x * 3 + 1]; r = row[x * 3 + 2];
                    a = has_mask ? (mask_bit(mask, w, src_row, x) ? 0 : 255) : 255;
                    break;
                case 16: {
                    unsigned v = (unsigned)(row[x * 2] | (row[x * 2 + 1] << 8));
                    r = (int)(((v >> 10) & 31u) * 255u / 31u);
                    g = (int)(((v >> 5)  & 31u) * 255u / 31u);
                    b = (int)(( v        & 31u) * 255u / 31u);
                    a = has_mask ? (mask_bit(mask, w, src_row, x) ? 0 : 255) : 255;
                    break;
                }
                default: {   /* 8- and 4-bit indexed */
                    int idx;
                    if (bpp == 8) idx = row[x];
                    else          idx = (x & 1) ? (row[x / 2] & 15) : (row[x / 2] >> 4);
                    b = pal[idx * 4]; g = pal[idx * 4 + 1]; r = pal[idx * 4 + 2];
                    a = has_mask ? (mask_bit(mask, w, src_row, x) ? 0 : 255) : 255;
                    break;
                }
            }

            dst[x * 4]     = (unsigned char)b;
            dst[x * 4 + 1] = (unsigned char)g;
            dst[x * 4 + 2] = (unsigned char)r;
            dst[x * 4 + 3] = (unsigned char)a;
        }
    }

    return image_set(out, w, h, px) ? LOAD_OK : LOAD_ERROR;
}

static LoadStatus ico_decode(IcoCtx* c, int index, Image* out,
                             CancelCheckFn cancel, void* cancel_cookie)
{
    if (index < 0 || index >= c->frames) {
        util_set_error("icon frame %d is out of range: the file has %d", index, c->frames);
        return LOAD_ERROR;
    }

    unsigned char* data = NULL;
    LoadStatus st = ico_read_entry(c, index, &data, cancel, cancel_cookie);
    if (st != LOAD_OK) return st;

    const IcoEntry* e = &c->entries[index];
    st = is_png_head(data, (size_t)e->len)
       ? ico_decode_png(data, (size_t)e->len, out)
       : ico_decode_bmp(e, data, (size_t)e->len, out);

    free(data);
    return st;
}

/* ---------------------------------------------------------------- entry points */

LoadStatus dec_ico_open(ByteSource* src, const LoaderOptions* opts,
                        CancelCheckFn cancel, void* cancel_cookie,
                        LoaderCtx** ctx, LoaderInfo* info)
{
    app_assert(src != NULL);
    app_assert(ctx != NULL);
    app_assert(info != NULL);
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    unsigned char head[ICO_HEADER_BYTES];
    if (source_read(src, head, sizeof(head)) != sizeof(head)) {
        util_set_error("the icon header is shorter than %d bytes", ICO_HEADER_BYTES);
        return LOAD_ERROR;
    }

    if (head[0] || head[1]) {
        util_set_error("the icon header does not start with 00 00");
        return LOAD_ERROR;
    }

    int type = (int)le16(head + 2);
    if (type != 1) {
        util_set_error("the icon header type is %d; only icons (type 1) are read", type);
        return LOAD_ERROR;
    }

    int count = (int)le16(head + 4);
    if (count < 1) {
        util_set_error("the icon directory lists no images");
        return LOAD_ERROR;
    }

    size_t dir_len = (size_t)count * ICO_ENTRY_BYTES;
    unsigned char* dir = (unsigned char*)malloc(dir_len);
    if (!dir) {
        util_set_error("out of memory for the directory of a %d-entry icon", count);
        return LOAD_ERROR;
    }
    if (source_read(src, dir, dir_len) != dir_len) {
        free(dir);
        util_set_error("the directory of a %d-entry icon is incomplete", count);
        return LOAD_ERROR;
    }

    IcoEntry* entries = (IcoEntry*)calloc((size_t)count, sizeof(IcoEntry));
    if (!entries) {
        free(dir);
        util_set_error("out of memory for the directory of a %d-entry icon", count);
        return LOAD_ERROR;
    }

    int widest = 0, tallest = 0;
    for (int i = 0; i < count; ++i) {
        const unsigned char* d = dir + (size_t)i * ICO_ENTRY_BYTES;
        long long at  = (long long)le32(d + 12);
        long long len = (long long)le32(d + 8);

        if (at < ICO_HEADER_BYTES || len < 8) {
            free(entries);
            free(dir);
            util_set_error("icon entry %d points at %lld bytes starting at %lld", i, len, at);
            return LOAD_ERROR;
        }

        entries[i].w  = d[0] ? d[0] : 256;
        entries[i].h  = d[1] ? d[1] : 256;
        entries[i].at = at;
        entries[i].len = len;

        if (entries[i].w > widest)  widest  = entries[i].w;
        if (entries[i].h > tallest) tallest = entries[i].h;
    }

    if (cancel && cancel(cancel_cookie)) {
        free(entries);
        free(dir);
        return LOAD_CANCELLED;
    }

    IcoCtx* c = (IcoCtx*)calloc(1, sizeof(IcoCtx));
    if (!c) {
        free(entries);
        free(dir);
        util_set_error("out of memory for the icon context");
        return LOAD_ERROR;
    }

    c->src        = *src;
    c->streaming  = opts && opts->stream_frames;
    c->frames     = count;
    c->entries    = entries;
    c->read_to    = (long long)ICO_HEADER_BYTES + (long long)dir_len;
    c->cursor     = -1;
    image_init(&c->frame0);

    if (info) {
        info->width    = widest;
        info->height   = tallest;
        info->frames   = count;
        info->loops    = 1;
        info->can_seek = src->seekable;
    }

    free(dir);
    *ctx = (LoaderCtx*)c;
    return LOAD_OK;
}

LoadStatus dec_ico_first(LoaderCtx* ctx_, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie)
{
    IcoCtx* c = (IcoCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    if (c->cursor != 0 || !image_is_valid(&c->frame0)) {
        LoadStatus st = ico_decode(c, 0, &c->frame0, cancel, cancel_cookie);
        if (st != LOAD_OK) return st;
        c->cursor = 0;
    }

    if (!loader_hand_over_frame(out, &c->frame0, last_call, c->streaming)) {
        util_set_error("out of memory for the first icon frame");
        return LOAD_ERROR;
    }

    if (info) {
        info->index    = 0;
        info->delay_ms = FRAME_DELAY_FOREVER;
    }
    return LOAD_OK;
}

LoadStatus dec_ico_next(LoaderCtx* ctx_, Image* inout, FrameInfo* info,
                        CancelCheckFn cancel, void* cancel_cookie)
{
    IcoCtx* c = (IcoCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(inout != NULL);

    int index = c->cursor + 1;
    if (index >= c->frames) return LOAD_END;
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    LoadStatus st = ico_decode(c, index, inout, cancel, cancel_cookie);
    if (st != LOAD_OK) return st;

    c->cursor = index;
    if (info) {
        info->index    = index;
        info->delay_ms = FRAME_DELAY_FOREVER;
    }
    return LOAD_OK;
}

LoadStatus dec_ico_seek(LoaderCtx* ctx_, int frame_index, Image* out, FrameInfo* info,
                        CancelCheckFn cancel, void* cancel_cookie)
{
    IcoCtx* c = (IcoCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    LoadStatus st = ico_decode(c, frame_index, out, cancel, cancel_cookie);
    if (st != LOAD_OK) return st;

    c->cursor = frame_index;
    if (info) {
        info->index    = frame_index;
        info->delay_ms = FRAME_DELAY_FOREVER;
    }
    return LOAD_OK;
}

void dec_ico_close(LoaderCtx* ctx_)
{
    IcoCtx* c = (IcoCtx*)ctx_;
    app_assert(c != NULL);

    image_free(&c->frame0);
    free(c->entries);
    source_close(&c->src);
    free(c);
}
