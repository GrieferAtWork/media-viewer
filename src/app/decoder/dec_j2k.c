#include "../definc.h"

#include "dec_j2k.h"

#include <io.h>
#include <string.h>

/* libopenjp2.lib is linked statically, so openjpeg.h's prototypes stay plain:
   OPJ_STATIC is what drops the dllimport decoration. The same define is passed
   to the library by src\external\libopenjpeg\build.bat. */
#ifndef OPJ_STATIC
#define OPJ_STATIC
#endif
#include "../../external/libopenjpeg/include/openjpeg.h"

#include "../util.h"
#include "../image.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   libopenjpeg (OpenJPEG 2.5.4): the codestream - a bare J2K stream, or the
   content of a JP2 container's 'jp2c' box - is read through a stream laid
   over the handle the probe opened; the decoded components become an 8-bit
   BGRA raster. One codestream is one image, so playback never advances on its
   own. doc/decoders.md.
   -------------------------------------------------------------------------- */

#define J2K_READ_BLOCK 4096

/* Start of codestream: the two-byte SOC marker every J2K stream carries. */
static const unsigned char J2K_SOC[2] = { 0xFF, 0x4F };

typedef struct J2kCtx {
    ByteSource    src;            /* [owned] the handle the probe opened */
    Application*  app;            /* [1..1] [const] the app its Images are booked on */
    bool          streaming;      /* LoaderOptions.stream_frames */
    Image         frame0;         /* [owned] the decoded image, kept until handed over */
    CancelCheckFn cancel;         /* [0..1] the predicate of the call in flight */
    void*         cancel_cookie;

    long long     codestream;     /* [1..1] [const] file offset the codestream starts at */
    unsigned char peek[8];        /* [1..1] the bytes read while locating it */
    size_t        peek_len;       /* [0..8] how many of them the stream still owes */
    size_t        peek_pos;       /* [0..peek_len] how many of them have been handed out */
    bool          cancelled;      /* the read callback cut the stream short */
    char          message[256];   /* [1..1] the last message the error handler saw */
} J2kCtx;

static void j2k_release(J2kCtx* c)
{
    app_assert(c != NULL);
    source_close(&c->src);
    image_fini(&c->frame0);
    free(c);
}

static void j2k_error_cb(const char* msg, void* client_data)
{
    J2kCtx* c = (J2kCtx*)client_data;
    if (!c || !msg) return;

    /* OpenJPEG's messages carry their own newline. */
    size_t n = strlen(msg);
    while (n && (msg[n - 1] == '\n' || msg[n - 1] == '\r')) --n;
    if (n == 0) return;
    if (n > sizeof(c->message) - 1) n = sizeof(c->message) - 1;
    memcpy(c->message, msg, n);
    c->message[n] = '\0';
}

/* The stream libopenjpeg reads through: the bytes read before the codestream
   was located, then the handle itself. The read callback signals the end of
   the stream with -1; a true cancel predicate ends it the same way and marks
   the context so the failure is reported as a cancel. */
static OPJ_SIZE_T j2k_stream_read(void* buffer, OPJ_SIZE_T count, void* client_data)
{
    J2kCtx* c = (J2kCtx*)client_data;
    if (c->cancel && c->cancel(c->cancel_cookie)) {
        c->cancelled = true;
        return (OPJ_SIZE_T)-1;
    }

    size_t got = 0;
    if (c->peek_pos < c->peek_len) {
        size_t n = c->peek_len - c->peek_pos;
        if (n > (size_t)count) n = (size_t)count;
        memcpy((unsigned char*)buffer, c->peek + c->peek_pos, n);
        c->peek_pos += n;
        got += n;
    }
    if (got < (size_t)count)
        got += source_read(&c->src, (unsigned char*)buffer + got, (size_t)count - got);

    if (got == 0) return (OPJ_SIZE_T)-1;   /* end of stream */
    return (OPJ_SIZE_T)got;
}

static OPJ_OFF_T j2k_stream_skip(OPJ_OFF_T count, void* client_data)
{
    J2kCtx* c = (J2kCtx*)client_data;
    if (c->cancel && c->cancel(c->cancel_cookie)) {
        c->cancelled = true;
        return 0;
    }
    if (count <= 0) return 0;

    /* source_skip moves a re-windable handle without touching its bytes; the
       bytes still owed from the peek have to be handed out first. */
    OPJ_OFF_T skipped = 0;
    while (skipped < count && c->peek_pos < c->peek_len) {
        ++c->peek_pos;
        ++skipped;
    }
    if (skipped < count && !source_skip(&c->src, (size_t)(count - skipped)))
        return (OPJ_OFF_T)-1;      /* libopenjpeg reads -1 as the stream ending */
    return count;
}

static OPJ_BOOL j2k_stream_seek(OPJ_OFF_T offset, void* client_data)
{
    J2kCtx* c = (J2kCtx*)client_data;
    if (c->cancel && c->cancel(c->cancel_cookie)) {
        c->cancelled = true;
        return OPJ_FALSE;
    }
    /* Only set for a re-windable handle. The stream begins at the codestream,
       so libopenjpeg's offsets are that offset plus the file's. */
    return source_seek(&c->src, c->codestream + (long long)offset) ? OPJ_TRUE : OPJ_FALSE;
}

/* One decoded sample of a component as an 8-bit value: a signed component is
   biased into its unsigned range, and a wider precision is scaled down. */
static unsigned char j2k_sample(const opj_image_comp_t* comp, OPJ_INT32 value)
{
    long long maxv = (1LL << comp->prec) - 1;
    long long v    = value;

    if (comp->sgnd) v += (1LL << (comp->prec - 1));
    if (v < 0) v = 0;
    if (v > maxv) v = maxv;

    return (unsigned char)((v * 255 + maxv / 2) / maxv);
}

/* The sample of `comp` covering the picture pixel (x, y): a component with
   XRsiz/YSiz above 1 stores one value per block of pixels. */
static OPJ_INT32 j2k_component_sample(const opj_image_t* image,
                                      const opj_image_comp_t* comp, int x, int y)
{
    OPJ_UINT32 gx = image->x0 + (OPJ_UINT32)x;
    OPJ_UINT32 gy = image->y0 + (OPJ_UINT32)y;

    OPJ_UINT32 sx = (gx - comp->x0) / (comp->dx ? comp->dx : 1);
    OPJ_UINT32 sy = (gy - comp->y0) / (comp->dy ? comp->dy : 1);

    if (sx >= comp->w) sx = comp->w - 1;
    if (sy >= comp->h) sy = comp->h - 1;

    return comp->data[(size_t)sy * comp->w + sx];
}

/* The 0..255 value of component `index` at picture pixel (x, y). */
static unsigned char j2k_pixel(const opj_image_t* image, int index, int x, int y)
{
    return j2k_sample(&image->comps[index],
                      j2k_component_sample(image, &image->comps[index], x, y));
}

static LoadStatus j2k_decode(J2kCtx* c, opj_codec_t* codec, opj_stream_t* stream,
                            opj_image_t** image)
{
    app_assert(c != NULL);
    app_assert(codec != NULL);
    app_assert(stream != NULL);
    app_assert(image != NULL);
    app_assert(*image == NULL);   /* opj_read_header allocates the image */

    if (c->cancel && c->cancel(c->cancel_cookie)) { c->cancelled = true; return LOAD_CANCELLED; }

    if (!opj_read_header(stream, codec, image)) {
        if (c->cancelled) return LOAD_CANCELLED;
        util_set_error("libopenjpeg could not read the JPEG 2000 header: %s",
                       c->message[0] ? c->message : "the header is not readable");
        return LOAD_ERROR;
    }

    opj_image_t* img = *image;
    int w = (int)(img->x1 - img->x0);
    int h = (int)(img->y1 - img->y0);
    if (w <= 0 || h <= 0 || (size_t)w > SIZE_MAX / (size_t)h / 4) {
        util_set_error("libopenjpeg read the JPEG 2000 image as %dx%d", w, h);
        return LOAD_ERROR;
    }

    if (img->numcomps != 1 && img->numcomps != 3 && img->numcomps != 4) {
        util_set_error("libopenjpeg decoded %u components; 1, 3 and 4 are read",
                       (unsigned)img->numcomps);
        return LOAD_ERROR;
    }

    if (c->cancel && c->cancel(c->cancel_cookie)) { c->cancelled = true; return LOAD_CANCELLED; }

    if (!opj_decode(codec, stream, img)) {
        if (c->cancelled) return LOAD_CANCELLED;
        util_set_error("libopenjpeg could not decode the image: %s",
                       c->message[0] ? c->message : "the codestream is not readable");
        return LOAD_ERROR;
    }

    unsigned char* raster = (unsigned char*)heap_alloc((size_t)w * (size_t)h * 4);
    if (!raster) {
        util_set_error("out of memory for the JPEG 2000 image %dx%d", w, h);
        return LOAD_ERROR;
    }

    const opj_image_comp_t* alpha = (img->numcomps == 4) ? &img->comps[3] : NULL;
    alpha_state state = alpha ? ALPHA_UNKNOWN : ALPHA_NO;

    for (int y = 0; y < h; ++y) {
        if (c->cancel && c->cancel(c->cancel_cookie)) {
            free(raster);
            c->cancelled = true;
            return LOAD_CANCELLED;
        }

        for (int x = 0; x < w; ++x) {
            unsigned char r, g, b, a;

            if (img->numcomps == 1) {
                r = g = b = j2k_pixel(img, 0, x, y);
                a = 255;
            } else {
                r = j2k_pixel(img, 0, x, y);
                g = j2k_pixel(img, 1, x, y);
                b = j2k_pixel(img, 2, x, y);
                a = alpha ? j2k_pixel(img, 3, x, y) : 255;
            }

            if (a < 255) state = ALPHA_YES;

            size_t i = ((size_t)y * (size_t)w + (size_t)x) * 4;
            raster[i]     = b;
            raster[i + 1] = g;
            raster[i + 2] = r;
            raster[i + 3] = a;
        }
    }

    if (!image_set(&c->frame0, w, h, raster, state)) {
        util_set_error("out of memory for the JPEG 2000 image %dx%d", w, h);
        return LOAD_ERROR;
    }
    return LOAD_OK;
}

/* Locate the codestream: a bare one starts with the SOC marker, a container
   (JP2, JPF, JPM, MJ2) keeps it in the body of its first 'jp2c' box. On
   success the handle sits on the first byte of the codestream; a handle that
   cannot be re-wound gets the bytes read while searching handed back to it. */
static bool j2k_find_codestream(J2kCtx* c)
{
    static const long long J2K_MAX_BOXES = 64;

    unsigned char hdr[8];
    if (source_read(&c->src, hdr, sizeof(hdr)) < sizeof(hdr)) return false;

    if (memcmp(hdr, J2K_SOC, sizeof(J2K_SOC)) == 0) {
        c->codestream = 0;
        if (c->src.seekable) {
            if (!source_seek(&c->src, 0)) return false;
            c->peek_len = 0;
        } else {
            memcpy(c->peek, hdr, sizeof(c->peek));
            c->peek_len = sizeof(c->peek);
        }
        c->peek_pos = 0;
        return true;
    }

    long long offset  = 0;
    size_t  hdr_size  = sizeof(hdr);

    for (long long i = 0; i < J2K_MAX_BOXES; ++i) {
        long long length = ((long long)hdr[0] << 24) | ((long long)hdr[1] << 16) |
                           ((long long)hdr[2] << 8)  | (long long)hdr[3];

        /* A box of size 1 carries its real size in the 8 bytes after the type. */
        if (length == 1) {
            unsigned char ext[8];
            if (source_read(&c->src, ext, sizeof(ext)) < sizeof(ext)) return false;
            length   = ((long long)ext[0] << 56) | ((long long)ext[1] << 48) |
                       ((long long)ext[2] << 40) | ((long long)ext[3] << 32) |
                       ((long long)ext[4] << 24) | ((long long)ext[5] << 16) |
                       ((long long)ext[6] << 8)  | (long long)ext[7];
            hdr_size = sizeof(hdr) + sizeof(ext);
        }

        if (hdr[4] == 'j' && hdr[5] == 'p' && hdr[6] == '2' && hdr[7] == 'c') {
            c->codestream = offset + (long long)hdr_size;   /* the handle is on it */
            c->peek_len   = 0;
            c->peek_pos   = 0;
            return true;
        }

        if (length < (long long)hdr_size) return false;

        offset += length;
        if (!source_skip(&c->src, (size_t)(length - (long long)hdr_size))) return false;

        hdr_size = sizeof(hdr);
        if (source_read(&c->src, hdr, hdr_size) < hdr_size) return false;
    }
    return false;
}

LoadStatus dec_j2k_open(ByteSource* src, const LoaderOptions* opts,
                        CancelCheckFn cancel, void* cancel_cookie,
                        LoaderCtx** ctx, LoaderInfo* info)
{
    app_assert(src != NULL);
    app_assert(ctx != NULL);
    app_assert(info != NULL);

    *ctx = NULL;
    memset(info, 0, sizeof(*info));

    J2kCtx* c = (J2kCtx*)heap_alloc_zero(sizeof(J2kCtx));
    if (!c) {
        util_set_error("out of memory for the JPEG 2000 context");
        return LOAD_ERROR;
    }
    c->src           = *src;
    c->app           = opts ? opts->app : NULL;
    c->streaming     = opts ? opts->stream_frames : true;
    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;
    image_init(&c->frame0, c->app);

    if (cancel && cancel(cancel_cookie)) { j2k_release(c); return LOAD_CANCELLED; }

    if (!j2k_find_codestream(c)) {
        util_set_error("the JPEG 2000 file carries no codestream");
        j2k_release(c);
        return LOAD_ERROR;
    }

    opj_codec_t* codec = opj_create_decompress(OPJ_CODEC_J2K);
    if (!codec) {
        util_set_error("libopenjpeg could not create a decompressor");
        j2k_release(c);
        return LOAD_ERROR;
    }
    opj_set_error_handler(codec, j2k_error_cb, c);

    opj_dparameters_t params;
    opj_set_default_decoder_parameters(&params);
    if (!opj_setup_decoder(codec, &params)) {
        util_set_error("libopenjpeg could not set up the decompressor: %s",
                       c->message[0] ? c->message : "unknown error");
        opj_destroy_codec(codec);
        j2k_release(c);
        return LOAD_ERROR;
    }

    opj_stream_t* stream = opj_stream_create(J2K_READ_BLOCK,
                                            c->src.seekable ? OPJ_TRUE : OPJ_FALSE);
    if (!stream) {
        util_set_error("libopenjpeg could not create a stream");
        opj_destroy_codec(codec);
        j2k_release(c);
        return LOAD_ERROR;
    }
    opj_stream_set_user_data(stream, c, NULL);
    opj_stream_set_read_function(stream, j2k_stream_read);
    opj_stream_set_skip_function(stream, j2k_stream_skip);
    if (c->src.seekable) opj_stream_set_seek_function(stream, j2k_stream_seek);

    /* libopenjpeg is handed the codestream only, so its stream length is the
       part of the file from the codestream onwards. */
    long long size = c->src.file ? _filelengthi64(_fileno(c->src.file)) : 0;
    if (size > c->codestream)
        opj_stream_set_user_data_length(stream, (OPJ_UINT64)(size - c->codestream));

    /* opj_read_header builds the image itself, from the codestream's header. */
    opj_image_t* image = NULL;

    LoadStatus st_status = j2k_decode(c, codec, stream, &image);

    opj_image_destroy(image);
    opj_stream_destroy(stream);
    opj_destroy_codec(codec);

    if (st_status != LOAD_OK) { j2k_release(c); return st_status; }

    info->width    = c->frame0.w;
    info->height   = c->frame0.h;
    info->frames   = 1;
    info->loops    = 1;
    info->can_seek = c->src.seekable;

    *ctx = (LoaderCtx*)c;
    return LOAD_OK;
}

LoadStatus dec_j2k_first(LoaderCtx* ctx_, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie)
{
    J2kCtx* c = (J2kCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);

    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    if (!loader_hand_over_frame(out, &c->frame0, last_call, c->streaming)) {
        util_set_error("out of memory for the first JPEG 2000 frame");
        return LOAD_ERROR;
    }

    if (info) {
        info->index    = 0;
        info->delay_ms = FRAME_DELAY_FOREVER;
    }
    return LOAD_OK;
}

void dec_j2k_close(LoaderCtx* ctx_)
{
    j2k_release((J2kCtx*)ctx_);
}
