#include "definc.h"
//

#include "dec_jpeg.h"

#include <errno.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>

#include <jpeglib.h>

#include "util.h"
#include "image.h"
#include "mediatype.h"

/* --------------------------------------------------------------------------
   The JPEG decoder: libjpeg, always delivering 8-bit RGBA.

   The output color space is left at the library's own choice, so a monochrome
   source arrives as one channel, an RGB or YCbCr source as three, and a CMYK
   source as four. widen_row turns those into four bytes per pixel, which is
   where the RGBA contract of every decoder is met. The default (integer,
   "slow") DCT is kept, so the reconstruction is libjpeg's reference one.

   Bytes come from the FILE handle through a source manager, and a refill of
   JPEG_READ_BUF bytes is the unit of work where the cancel predicate is
   consulted; rows are read in blocks of JPEG_ROW_BLOCK, checked before each
   block. A refill that returns FALSE ends the stream, and libjpeg names the
   unfinished scan in its own words. When the stop was a cancellation, the
   cancelled flag suppresses that text and the load returns LOAD_CANCELLED.

   libjpeg's error manager carries no jump buffer of its own, so the context
   embeds a jpeg_error_mgr whose error_exit longjmps into the context's own
   jmp_buf: a longjmp target the library never sees would be a wild jump.
    emit_message is replaced, so warnings never reach stderr.

   An APP1 marker holding an EXIF block is kept while the header is read. If
   that block announces an embedded JPEG (Compression 6 with strip offsets and
   byte counts), the second image is decoded on its own, from memory, before
   the main pixels: it is handed to the thumbnail sink, so it can be shown while
   the rest of the file is still being read.
   -------------------------------------------------------------------------- */

#define JPEG_ROW_BLOCK 32
#define JPEG_READ_BUF  4096

typedef struct JpegCtx JpegCtx;

/* The error manager the library sees. pub must be the first member: libjpeg
   passes back the jpeg_error_mgr pointer it was handed. */
typedef struct JpegErr {
    struct jpeg_error_mgr pub;
    JpegCtx*              ctx;
    jmp_buf               jump;
} JpegErr;

/* The byte source. The FILE handle belongs to the context; this manager only
   borrows it, and its buffer is libjpeg's input window. */
typedef struct JpegSource {
    struct jpeg_source_mgr pub;
    JpegCtx*               ctx;
    JOCTET                 buffer[JPEG_READ_BUF];
} JpegSource;

typedef struct JpegCtx {
    char*         path;
    FILE*         file;
    struct jpeg_decompress_struct jpeg;
    JpegErr       err;
    JpegSource    src;

    int           w, h;            /* geometry from the SOF marker              */
    int           streaming;
    int           jpeg_open;       /* 1: a decompressor structure is live       */

    CancelCheckFn cancel;          /* the predicate of the call in progress     */
    void*         cancel_cookie;
    int           cancelled;

    int           frame0_released; /* 1: frame 0's buffer moved to a caller     */

    unsigned char* exif;           /* the APP1 TIFF block, if the file has one  */
    size_t        exif_len;

    unsigned char* scratch;        /* one block of scanline rows, per decode    */

    char*         message;         /* libjpeg's own text, owned by the context  */
    Image         frame0;
} JpegCtx;

static void jpeg_fail(j_common_ptr cinfo)
{
    JpegErr* e = (JpegErr*)cinfo->err;
    JpegCtx* c = e->ctx;
    if (c && !c->cancelled) {
        char text[JMSG_LENGTH_MAX];
        cinfo->err->format_message(cinfo, text);
        error_set(&c->message, "%s", text);
    }
    longjmp(e->jump, 1);
}

/* Warnings are not shown; only a fatal error reaches the message slot. */
static int jpeg_silent(j_common_ptr cinfo, int msg_level)
{
    (void)cinfo;
    (void)msg_level;
    return 1;                    /* 0 would abort the decompression */
}

static void jpeg_init_source(j_decompress_ptr cinfo)
{
    JpegSource* s = (JpegSource*)cinfo->src;
    s->pub.next_input_byte = s->buffer;
    s->pub.bytes_in_buffer = 0;
}

/* One refill: a unit of work. FALSE ends the stream. */
static boolean jpeg_fill_input(j_decompress_ptr cinfo)
{
    JpegSource* s = (JpegSource*)cinfo->src;
    JpegCtx* c = s->ctx;

    if (c->cancelled) return FALSE;
    if (c->cancel && c->cancel(c->cancel_cookie)) {
        c->cancelled = 1;
        return FALSE;
    }
    size_t n = fread(s->buffer, 1, sizeof s->buffer, c->file);
    s->pub.next_input_byte = s->buffer;
    s->pub.bytes_in_buffer = n;
    return n != 0;
}

static void jpeg_skip_input(j_decompress_ptr cinfo, long num_bytes)
{
    JpegSource* s = (JpegSource*)cinfo->src;

    if (num_bytes <= (long)s->pub.bytes_in_buffer) {
        s->pub.next_input_byte += (size_t)num_bytes;
        s->pub.bytes_in_buffer -= (size_t)num_bytes;
        return;
    }
    num_bytes -= (long)s->pub.bytes_in_buffer;
    s->pub.bytes_in_buffer = 0;
    fseek(s->ctx->file, (long)num_bytes, SEEK_CUR);
}

/* The handle is the context's, so the source manager has nothing to close. */
static void jpeg_term_source(j_decompress_ptr cinfo)
{
    (void)cinfo;
}

/* The APP1 payload is "Exif\0\0" followed by a TIFF. The TIFF is copied out so
   the preview can be read later, after the main stream has been taken apart. */
static void capture_exif(JpegCtx* c)
{
    for (jpeg_saved_marker_ptr m = c->jpeg.marker_list; m; m = m->next) {
        if (m->marker != JPEG_APP0 + 1) continue;
        if (m->data_length <= 6) continue;
        if (memcmp(m->data, "Exif\0\0", 6) != 0) continue;

        free(c->exif);
        c->exif     = NULL;
        c->exif_len = 0;

        c->exif = (unsigned char*)heap_alloc(m->data_length - 6);
        if (!c->exif) return;
        memcpy(c->exif, m->data + 6, m->data_length - 6);
        c->exif_len = (size_t)(m->data_length - 6);
        return;
    }
}

/* Take the decompressor apart: a stream that is closed cleanly can be
   restarted from the top of the file by the next call. */
static void jpeg_end_stream(JpegCtx* c)
{
    if (c->jpeg_open) {
        jpeg_destroy_decompress(&c->jpeg);
        c->jpeg_open = 0;
    }
}

static void jpeg_release(JpegCtx* c)
{
    if (!c) return;
    if (c->jpeg_open) jpeg_destroy_decompress(&c->jpeg);
    free(c->scratch);
    free(c->exif);
    if (c->file) fclose(c->file);
    image_free(&c->frame0);
    free(c->message);
    free(c->path);
    free(c);
}

/* (Re)start the stream: drop the decompressor, rewind the handle, attach the
   byte source, read the header. The caller guards this with setjmp. */
static int jpeg_stream_start(JpegCtx* c)
{
    jpeg_end_stream(c);
    if (fseek(c->file, 0, SEEK_SET) != 0) {
        error_set(&c->message, "could not rewind \"%s\"", c->path);
        return 0;
    }

    jpeg_std_error(&c->err.pub);
    c->err.pub.error_exit   = jpeg_fail;
    c->err.pub.emit_message = jpeg_silent;
    c->err.ctx              = c;

    c->jpeg.err = (struct jpeg_error_mgr*)&c->err;
    jpeg_create_decompress(&c->jpeg);

    c->src.ctx                   = c;
    c->src.pub.init_source       = jpeg_init_source;
    c->src.pub.fill_input_buffer = jpeg_fill_input;
    c->src.pub.skip_input_data   = jpeg_skip_input;
    c->src.pub.resync_to_restart = jpeg_resync_to_restart;
    c->src.pub.term_source       = jpeg_term_source;
    c->jpeg.src = (struct jpeg_source_mgr*)&c->src;

    c->jpeg_open = 1;

    /* The EXIF block is only reachable while the header is read: keeping the
       marker means the embedded preview survives the header pass. */
    jpeg_save_markers(&c->jpeg, JPEG_APP0 + 1, 65535);

    if (jpeg_read_header(&c->jpeg, TRUE) != JPEG_HEADER_OK) {
        /* A header abandoned by the cancel predicate is not a bad file, so it
           gets no error text: the caller reports the cancellation. */
        if (!c->cancelled)
            error_set(&c->message, "the JPEG header is not readable");
        return 0;
    }

    c->w = (int)c->jpeg.image_width;
    c->h = (int)c->jpeg.image_height;
    if (c->w <= 0 || c->h <= 0) {
        error_set(&c->message, "libjpeg read the JPEG as %dx%d", c->w, c->h);
        return 0;
    }

    capture_exif(c);
    return 1;
}

/* One libjpeg row becomes four bytes per pixel here. */
static void widen_row(unsigned char* dst, const JSAMPLE* src, int w, int comps)
{
    if (comps == 1) {
        for (int x = 0; x < w; ++x) {
            unsigned char v = (unsigned char)src[x];
            dst[x * 4 + 0] = v;
            dst[x * 4 + 1] = v;
            dst[x * 4 + 2] = v;
            dst[x * 4 + 3] = 255;
        }
    } else if (comps == 3) {
        for (int x = 0; x < w; ++x) {
            dst[x * 4 + 0] = (unsigned char)src[x * 3 + 0];
            dst[x * 4 + 1] = (unsigned char)src[x * 3 + 1];
            dst[x * 4 + 2] = (unsigned char)src[x * 3 + 2];
            dst[x * 4 + 3] = 255;
        }
    } else {
        /* A CMYK file stores ink the way Adobe writers do: a sample of 0 is
           full ink, 255 is bare paper, so each sample is already the ink-free
           part of its primary. The key sample scales all three channels down,
           which is what makes the key channel matter at all. */
        for (int x = 0; x < w; ++x) {
            unsigned int k = (unsigned int)src[x * 4 + 3];
            dst[x * 4 + 0] = (unsigned char)(((unsigned int)src[x * 4 + 0] * k) / 255u);
            dst[x * 4 + 1] = (unsigned char)(((unsigned int)src[x * 4 + 1] * k) / 255u);
            dst[x * 4 + 2] = (unsigned char)(((unsigned int)src[x * 4 + 2] * k) / 255u);
            dst[x * 4 + 3] = 255;
        }
    }
}

/* ------------------------------------------------------- the embedded preview

   The EXIF TIFF is read with explicit bounds: every value is fetched only when
   the bytes for it are inside the block, so a malformed preview cannot read past
   it. A directory describes a thumbnail when it announces Compression 6 and
   gives the offset and byte count of the JPEG it points at. The thumbnail lives
   in the first IFD, in the next IFD, or in the Exif sub-IFD - all three are
   tried. */

typedef struct Tiff {
    const unsigned char* d;
    size_t               len;
    int                  big_endian;
} Tiff;

static int tiff_u16(const Tiff* t, size_t at, unsigned int* out)
{
    if (at + 2 > t->len) return 0;
    *out = t->big_endian ? ((unsigned int)t->d[at] << 8) | t->d[at + 1]
                         : ((unsigned int)t->d[at + 1] << 8) | t->d[at];
    return 1;
}

static int tiff_u32(const Tiff* t, size_t at, size_t* out)
{
    if (at + 4 > t->len) return 0;
    unsigned int a = t->d[at], b = t->d[at + 1], c = t->d[at + 2], d = t->d[at + 3];
    if (t->big_endian) *out = ((size_t)a << 24) | ((size_t)b << 16) | ((size_t)c << 8) | d;
    else               *out = ((size_t)d << 24) | ((size_t)c << 16) | ((size_t)b << 8) | a;
    return 1;
}

static int ifd_embedded_jpeg(const Tiff* t, size_t ifd_at, size_t* out_off, size_t* out_len)
{
    unsigned int count;
    if (!tiff_u16(t, ifd_at, &count) || count > 256) return 0;

    unsigned int compression = 0;
    size_t off = 0, len = 0;
    int have_off = 0, have_len = 0;

    for (unsigned int i = 0; i < count; ++i) {
        size_t entry = ifd_at + 2 + (size_t)i * 12;
        unsigned int tag, type;
        if (!tiff_u16(t, entry, &tag) || !tiff_u16(t, entry + 2, &type)) return 0;

        unsigned int value;
        if (type == 1) {                        /* one SHORT in the first two bytes */
            if (!tiff_u16(t, entry + 8, &value)) return 0;
        } else if (type == 4) {                 /* one LONG in the first four bytes  */
            size_t wide;
            if (!tiff_u32(t, entry + 8, &wide) || wide > 0xffffffffu) return 0;
            value = (unsigned int)wide;
        } else {
            continue;                           /* stored elsewhere: not a thumbnail */
        }

        if (tag == 0x0103)      compression = value;
        else if (tag == 0x0111) { off   = value; have_off = 1; }
        else if (tag == 0x0117) { len   = value; have_len = 1; }
    }

    if (compression != 6 || !have_off || !have_len) return 0;
    if (off >= t->len || len > t->len - off) return 0;
    *out_off = off;
    *out_len = len;
    return 1;
}

static int exif_preview_location(const unsigned char* data, size_t len,
                                 size_t* out_off, size_t* out_len)
{
    Tiff t; t.d = data; t.len = len; t.big_endian = 0;

    if (len < 8) return 0;
    if (data[0] == 'M' && data[1] == 'M') t.big_endian = 1;
    else if (data[0] != 'I' || data[1] != 'I') return 0;

    unsigned int magic;
    if (!tiff_u16(&t, 2, &magic) || magic != 42) return 0;

    size_t ifd0;
    if (!tiff_u32(&t, 4, &ifd0) || ifd0 + 2 > len) return 0;

    size_t candidates[3];
    int n = 0;
    candidates[n++] = ifd0;

    unsigned int count;
    if (tiff_u16(&t, ifd0, &count) && count <= 256) {
        size_t next_at = ifd0 + 2 + (size_t)count * 12;
        size_t next;
        if (n < 3 && tiff_u32(&t, next_at, &next) && next > 0 && next + 2 < len)
            candidates[n++] = next;

        for (unsigned int i = 0; i < count && n < 3; ++i) {
            size_t entry = ifd0 + 2 + (size_t)i * 12;
            unsigned int tag, type;
            if (!tiff_u16(&t, entry, &tag) || !tiff_u16(&t, entry + 2, &type)) break;
            if (tag == 0x8769 && type == 4) {
                size_t sub;
                if (tiff_u32(&t, entry + 8, &sub) && sub > 0 && sub + 2 < len)
                    candidates[n++] = sub;
            }
        }
    }

    for (int i = 0; i < n; ++i)
        if (ifd_embedded_jpeg(&t, candidates[i], out_off, out_len)) return 1;

    return 0;
}

typedef struct PreviewErr {
    struct jpeg_error_mgr pub;
    jmp_buf               jump;
    int                   cancelled;
} PreviewErr;

static void preview_fail(j_common_ptr cinfo)
{
    PreviewErr* e = (PreviewErr*)cinfo->err;
    longjmp(e->jump, 1);
}

static int preview_silent(j_common_ptr cinfo, int msg_level)
{
    (void)cinfo; (void)msg_level;
    return 1;
}

/* The state the jump handler needs is kept off the stack, so a longjmp out of
   the decoder still reaches the buffers the decode allocated. */
typedef struct PreviewDecode {
    Image          px;
    unsigned char* scratch;
    int            cancelled;
} PreviewDecode;

/* -1 cancelled, 0 nothing usable, 1: *out holds the preview pixels. */
static int jpeg_preview_from_exif(JpegCtx* c, Image* out,
                                  CancelCheckFn cancel, void* cancel_cookie)
{
    if (!c->exif || c->exif_len < 8) return 0;

    size_t off, len;
    if (!exif_preview_location(c->exif, c->exif_len, &off, &len)) return 0;

    PreviewDecode* pd = (PreviewDecode*)heap_alloc_zero(sizeof(PreviewDecode));
    if (!pd) return 0;
    image_init(&pd->px);

    struct jpeg_decompress_struct jpeg;
    PreviewErr err;
    err.cancelled = 0;
    jpeg.err = jpeg_std_error(&err.pub);
    err.pub.error_exit   = preview_fail;
    err.pub.emit_message = preview_silent;

    if (setjmp(err.jump)) {
        jpeg_destroy_decompress(&jpeg);
        free(pd->scratch);
        image_free(&pd->px);
        free(pd);
        return err.cancelled ? -1 : 0;
    }
    jpeg_create_decompress(&jpeg);

    jpeg_mem_src(&jpeg, c->exif + off, (unsigned long)len);

    if (jpeg_read_header(&jpeg, TRUE) != JPEG_HEADER_OK) {
        jpeg_destroy_decompress(&jpeg);
        free(pd);
        return 0;
    }
    if (cancel && cancel(cancel_cookie)) {
        jpeg_destroy_decompress(&jpeg);
        free(pd);
        return -1;
    }

    jpeg_start_decompress(&jpeg);

    int w = (int)jpeg.output_width, h = (int)jpeg.output_height;
    int comps = (int)jpeg.output_components;
    if (w <= 0 || h <= 0 || (comps != 1 && comps != 3 && comps != 4)) {
        jpeg_destroy_decompress(&jpeg);
        free(pd);
        return 0;
    }

    size_t row_bytes = (size_t)comps * (size_t)w;
    pd->scratch = (unsigned char*)heap_alloc(row_bytes * JPEG_ROW_BLOCK);
    if (!pd->scratch || !image_alloc(&pd->px, w, h)) {
        jpeg_destroy_decompress(&jpeg);
        free(pd->scratch);
        image_free(&pd->px);
        free(pd);
        return 0;
    }

    JSAMPROW rows[JPEG_ROW_BLOCK];
    for (int i = 0; i < JPEG_ROW_BLOCK; ++i)
        rows[i] = (JSAMPROW)(pd->scratch + (size_t)i * row_bytes);

    int y = 0;
    while (y < h) {
        if (cancel && cancel(cancel_cookie)) { pd->cancelled = 1; break; }

        int block = h - y;
        if (block > JPEG_ROW_BLOCK) block = JPEG_ROW_BLOCK;

        int got = jpeg_read_scanlines(&jpeg, rows, (JSAMPLE)block);
        if (got == 0) break;

        for (int r = 0; r < got; ++r)
            widen_row(pd->px.rgba + (size_t)(y + r) * (size_t)w * 4, rows[r], w, comps);
        y += got;
    }

    jpeg_destroy_decompress(&jpeg);
    free(pd->scratch);

    if (pd->cancelled) { image_free(&pd->px); free(pd); return -1; }
    if (y < h)         { image_free(&pd->px); free(pd); return 0; }

    *out = pd->px;
    free(pd);
    return 1;
}

/* -1: cancelled. 0: failed (reason in c->message). 1: frame 0 is available. */
static int jpeg_frame0(JpegCtx* c, CancelCheckFn cancel, void* cancel_cookie)
{
    if (image_is_valid(&c->frame0)) return 1;
    if (cancel && cancel(cancel_cookie)) return -1;

    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;
    c->cancelled     = 0;
    c->scratch       = NULL;

    /* Every libjpeg call below can raise, so the guard is armed before the
       stream is touched: the jump lands here with the decompressor taken
       apart, the scratch rows freed and frame 0 empty. The scratch pointer
       lives in the context rather than in a local, because a longjmp leaves
       non-volatile locals indeterminate. */
    if (setjmp(c->err.jump)) {
        jpeg_end_stream(c);
        free(c->scratch);
        c->scratch = NULL;
        image_free(&c->frame0);
        return c->cancelled ? -1 : 0;
    }

    /* frame 0's buffer belongs to a caller now: the stream starts over. */
    if (c->frame0_released && !jpeg_stream_start(c)) return 0;
    if (!c->jpeg_open && !jpeg_stream_start(c)) return 0;

    jpeg_start_decompress(&c->jpeg);

    int out_w   = (int)c->jpeg.output_width;
    int out_h   = (int)c->jpeg.output_height;
    int comps   = c->jpeg.output_components;

    if (out_w <= 0 || out_h <= 0 || (comps != 1 && comps != 3 && comps != 4)) {
        error_set(&c->message, "libjpeg could not start a %dx%d decode: %d channels per pixel",
                  out_w, out_h, comps);
        jpeg_end_stream(c);
        return 0;
    }

    if (!image_reuse(&c->frame0, out_w, out_h)) {
        error_set(&c->message, "out of memory for a %dx%d JPEG", out_w, out_h);
        jpeg_end_stream(c);
        return 0;
    }

    size_t row_bytes = (size_t)comps * (size_t)out_w;
    c->scratch = (unsigned char*)heap_alloc((size_t)JPEG_ROW_BLOCK * row_bytes);
    if (!c->scratch) {
        error_set(&c->message, "out of memory for the scanlines of a %dx%d JPEG", out_w, out_h);
        jpeg_end_stream(c);
        return 0;
    }

    JSAMPROW rows[JPEG_ROW_BLOCK];
    for (int i = 0; i < JPEG_ROW_BLOCK; ++i) rows[i] = c->scratch + (size_t)i * row_bytes;

    int y = 0;
    while (y < out_h) {
        if (c->cancel && c->cancel(c->cancel_cookie)) {
            c->cancelled = 1;
            break;
        }
        int n = out_h - y;
        if (n > JPEG_ROW_BLOCK) n = JPEG_ROW_BLOCK;

        int got = jpeg_read_scanlines(&c->jpeg, rows, n);
        if (got == 0) {
            if (!c->cancelled)
                error_set(&c->message, "libjpeg stopped at row %d of %d", y, out_h);
            break;
        }
        for (int r = 0; r < got; ++r)
            widen_row(c->frame0.rgba + (size_t)(y + r) * (size_t)out_w * 4,
                      rows[r], out_w, comps);
        y += got;
    }

    free(c->scratch);
    c->scratch = NULL;

    if (!c->cancelled) jpeg_finish_decompress(&c->jpeg);
    jpeg_end_stream(c);

    if (c->cancelled) {
        image_free(&c->frame0);
        return -1;
    }
    if (y < out_h) {
        /* The scan ended before the image did: partial pixels are not pixels. */
        image_free(&c->frame0);
        if (!c->message)
            error_set(&c->message, "libjpeg stopped at row %d of %d", y, out_h);
        return 0;
    }
    return 1;
}

LoadStatus dec_jpeg_open(const char* path, const MediaProbe* probe,
                         const LoaderOptions* opts,
                         CancelCheckFn cancel, void* cancel_cookie,
                         LoaderCtx** ctx_out, LoaderInfo* info)
{
    (void)probe;                  /* the registry already matched the format  */
    if (!path || !ctx_out) return LOAD_ERROR;
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    FILE* file = file_open_read(path);
    if (!file) {
        util_set_error("could not open \"%s\": %s", path, strerror(errno));
        return LOAD_ERROR;
    }

    JpegCtx* c = (JpegCtx*)heap_alloc_zero(sizeof(JpegCtx));
    if (!c) {
        fclose(file);
        util_set_error("out of memory for the libjpeg context of \"%s\"", path);
        return LOAD_ERROR;
    }

    c->path      = heap_strdup(path);
    if (!c->path) {
        fclose(file);
        free(c);
        util_set_error("out of memory for the libjpeg context of \"%s\"", path);
        return LOAD_ERROR;
    }

    c->file      = file;
    c->streaming = opts ? opts->stream_frames : 1;
    image_init(&c->frame0);

    /* The predicate is installed before the first byte is read, so a header
       that spans several refills can be abandoned as it arrives. */
    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;

    if (cancel && cancel(cancel_cookie)) {
        jpeg_release(c);
        return LOAD_CANCELLED;
    }

    if (setjmp(c->err.jump)) {
        LoadStatus st = c->cancelled ? LOAD_CANCELLED : LOAD_ERROR;
        if (st == LOAD_ERROR)
            util_set_error("libjpeg could not read the header of \"%s\": %s",
                           path, c->message ? c->message : "unknown error");
        jpeg_release(c);
        return st;
    }

    if (!jpeg_stream_start(c)) {
        if (c->cancelled) {
            jpeg_release(c);
            return LOAD_CANCELLED;
        }
        util_set_error("libjpeg could not read the header of \"%s\": %s",
                       path, c->message ? c->message : "unknown error");
        jpeg_release(c);
        return LOAD_ERROR;
    }

    if (info) {
        info->width             = c->w;
        info->height            = c->h;
        info->frames            = 1;      /* a JPEG carries one image        */
        info->loops             = 1;
        info->seekable          = 1;      /* the handle stays open and can be rewound */
        info->rasterize_at_zoom = 0;
    }

    *ctx_out = (LoaderCtx*)c;
    return LOAD_OK;
}

LoadStatus dec_jpeg_load(LoaderCtx* ctx_, ThumbnailSinkFn sink, void* sink_cookie,
                         CancelCheckFn cancel, void* cancel_cookie)
{
    JpegCtx* c = (JpegCtx*)ctx_;
    if (!c) return LOAD_ERROR;

    /* The EXIF preview is handed over before the main pixels: it is small,
       complete, and already in the header the decompressor kept. */
    if (sink) {
        Image thumb; image_init(&thumb);
        int p = jpeg_preview_from_exif(c, &thumb, cancel, cancel_cookie);
        if (p == -1) return LOAD_CANCELLED;
        if (p == 1) {
            sink(sink_cookie, &thumb);   /* the sink owns the buffer afterwards */
            image_init(&thumb);
        }
    }

    int r = jpeg_frame0(c, cancel, cancel_cookie);
    if (r == -1) return LOAD_CANCELLED;
    if (!r) {
        util_set_error("libjpeg could not decode \"%s\": %s", c->path,
                       c->message ? c->message : "unknown error");
        return LOAD_ERROR;
    }
    return LOAD_OK;
}

LoadStatus dec_jpeg_first(LoaderCtx* ctx_, Image* out, int last_call, FrameInfo* info,
                          CancelCheckFn cancel, void* cancel_cookie)
{
    JpegCtx* c = (JpegCtx*)ctx_;
    if (!c || !out) return LOAD_ERROR;

    int r = jpeg_frame0(c, cancel, cancel_cookie);
    if (r == -1) return LOAD_CANCELLED;
    if (!r) {
        util_set_error("libjpeg could not decode \"%s\": %s", c->path,
                       c->message ? c->message : "unknown error");
        return LOAD_ERROR;
    }

    if (!loader_hand_over_frame(out, &c->frame0, last_call, c->streaming)) {
        util_set_error("out of memory for the first frame of \"%s\"", c->path);
        return LOAD_ERROR;
    }
    if (!image_is_valid(&c->frame0)) c->frame0_released = 1;

    if (info) {
        info->index    = 0;
        info->delay_ms = 0;
    }
    return LOAD_OK;
}

void dec_jpeg_close(LoaderCtx* ctx_)
{
    jpeg_release((JpegCtx*)ctx_);
}
