#include "../definc.h"

#include "dec_jxr.h"

#include <string.h>

/* libjxr.lib is linked statically, so its glue API is called directly: no
   dllimport decoration is involved. src\external\libjxr\build.bat builds the
   library. */
#include "../../external/libjxr/include/JXRGlue.h"

#include "../util.h"
#include "../image.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
    libjxr (jxrlib, the JPEG XR Porting Kit): the container is read through a
    WMPStream built on the decoder's ByteSource, so the file is never held whole
    in memory; the samples the codec writes are brought to 8-bit gray, RGB or
    RGBA by libjxr's format converter and become an 8-bit BGRA raster. One
    container is one image, so playback never advances on its own.
    doc/decoders/jxr.md.
    -------------------------------------------------------------------------- */

typedef struct JxrCtx {
    ByteSource    src;            /* [owned] the handle the probe opened */
    Application*  app;            /* [1..1] [const] the app its Images are booked on */
    bool          streaming;      /* LoaderOptions.stream_frames */
    Image         frame0;         /* [owned] the decoded image, kept until handed over */
    CancelCheckFn cancel;         /* [0..1] the predicate of the call in flight */
    void*         cancel_cookie;
} JxrCtx;

static void jxr_release(JxrCtx* c)
{
    app_assert(c != NULL);
    source_close(&c->src);
    image_fini(&c->frame0);
    free(c);
}

static const char* jxr_err_name(ERR err)
{
    switch ((int)err) {
        case WMP_errOutOfMemory:            return "WMP_errOutOfMemory, the decoder ran out of memory";
        case WMP_errFileIO:                 return "WMP_errFileIO, the container could not be read";
        case WMP_errBufferOverflow:         return "WMP_errBufferOverflow, a header field of the container points outside it";
        case WMP_errInvalidParameter:       return "WMP_errInvalidParameter, the container header holds an invalid value";
        case WMP_errInvalidArgument:        return "WMP_errInvalidArgument, the decoder was handed an invalid argument";
        case WMP_errUnsupportedFormat:      return "WMP_errUnsupportedFormat, the container is not a JPEG XR picture";
        case WMP_errIncorrectCodecVersion:  return "WMP_errIncorrectCodecVersion, the container names a codec version libjxr cannot read";
        case WMP_errIncorrectCodecSubVersion:return "WMP_errIncorrectCodecSubVersion, the container names a codec sub-version libjxr cannot read";
        case WMP_errNotInitialized:         return "WMP_errNotInitialized, the decoder was not initialized";
        case WMP_errNotYetImplemented:      return "WMP_errNotYetImplemented, libjxr does not implement this operation";
        case WMP_errAbstractMethod:         return "WMP_errAbstractMethod, the decoder method is not implemented";
        default:                            return "unrecognized error";
    }
}

/* Every libjxr failure is reported as what failed and which error libjxr returned. */
static void jxr_fail(const char* what, ERR err)
{
    app_assert(what != NULL);
    util_set_error("libjxr %s: %s (code %d)", what, jxr_err_name(err), (int)err);
}

static const char* jxr_bitdepth_name(BITDEPTH_BITS bd)
{
    switch ((int)bd) {
        case BD_1:  return "1-bit";
        case BD_8:  return "8-bit";
        case BD_16: return "16-bit";
        case BD_16S:return "16-bit fixed point";
        case BD_16F:return "16-bit half";
        case BD_32: return "32-bit";
        case BD_32S:return "32-bit fixed point";
        case BD_32F:return "32-bit float";
        case BD_5:  return "5-bit";
        case BD_10: return "10-bit";
        case BD_565:return "5-6-5 packed";
        default:    return "unknown";
    }
}

static const char* jxr_color_name(COLORFORMAT cf)
{
    switch ((int)cf) {
        case Y_ONLY:    return "gray";
        case YUV_420:   return "YUV 4:2:0";
        case YUV_422:   return "YUV 4:2:2";
        case YUV_444:   return "YUV 4:4:4";
        case CMYK:      return "CMYK";
        case NCOMPONENT:return "N-component";
        case CF_RGB:    return "RGB";
        case CF_RGBE:   return "RGBE";
        default:        return "unknown";
    }
}

static void jxr_format_text(const PKPixelInfo* pi, char* out, size_t out_len)
{
    app_assert(pi != NULL);
    snprintf(out, out_len, "%d-component %s in %s samples (%d bits per pixel)",
             (int)pi->cChannel, jxr_color_name(pi->cfColorFormat),
             jxr_bitdepth_name(pi->bdBitDepth), (int)pi->cbitUnit);
}

/* A WMPStream on the decoder's ByteSource: libjxr pulls the container through
   it, so no copy of the file is kept. `stream` is the first member, so a
   WMPStream* always points at this object. */
typedef struct JxrStream {
    struct WMPStream  stream;      /* [1..1] the interface libjxr calls */
    ByteSource*       src;         /* [1..1] [const] the source it reads from */
    CancelCheckFn     cancel;      /* [0..1] checked before every read */
    void*             cookie;
    bool              cancelled;   /* the cancel predicate fired mid-decode */
    bool              ended;       /* a read ran past the last byte */
} JxrStream;

static JxrStream* jxr_stream_of(struct WMPStream* me)
{
    app_assert(me != NULL);
    return (JxrStream*)me;
}

/* A stream-backed libjxr failure: a cancelled read stops the decode instead of
   reporting an error. */
static LoadStatus jxr_stream_status(const JxrStream* s, const char* what, ERR err)
{
    app_assert(s != NULL);
    if (s->cancelled) return LOAD_CANCELLED;
    jxr_fail(what, err);
    return LOAD_ERROR;
}

static ERR jxr_stream_close(struct WMPStream** ppWS)
{
    app_assert(ppWS != NULL);
    app_assert(*ppWS != NULL);
    /* libjxr may call Close itself; the object is freed by jxr_stream_close_of. */
    *ppWS = NULL;
    return WMP_errSuccess;
}

static ERR jxr_stream_read(struct WMPStream* me, void* pv, size_t cb)
{
    JxrStream* s = jxr_stream_of(me);

    if (cb == 0) return WMP_errSuccess;
    if (s->cancel && s->cancel(s->cookie)) {
        s->cancelled = true;
        return WMP_errFileIO;
    }
    if (source_read(s->src, pv, cb) < cb) {
        s->ended = true;
        return WMP_errFileIO;
    }
    return WMP_errSuccess;
}

static Bool jxr_stream_eos(struct WMPStream* me)
{
    return (Bool)jxr_stream_of(me)->ended;
}

static ERR jxr_stream_write(struct WMPStream* me, const void* pv, size_t cb)
{
    (void)me;
    (void)pv;
    (void)cb;
    return WMP_errInvalidArgument; /* decoding never writes */
}

static ERR jxr_stream_setpos(struct WMPStream* me, size_t offPos)
{
    JxrStream* s = jxr_stream_of(me);
    if (!source_seek(s->src, (long long)offPos)) return WMP_errFileIO;
    s->ended = false;
    return WMP_errSuccess;
}

static ERR jxr_stream_getpos(struct WMPStream* me, size_t* poffPos)
{
    app_assert(poffPos != NULL);
    *poffPos = (size_t)source_pos(jxr_stream_of(me)->src);
    return WMP_errSuccess;
}

/* The stream over `src`; NULL when it cannot be allocated. */
static JxrStream* jxr_stream_open(ByteSource* src,
                                  CancelCheckFn cancel, void* cookie)
{
    JxrStream* s = (JxrStream*)heap_alloc_zero(sizeof(JxrStream));
    if (!s) {
        util_set_error("out of memory for the JPEG XR stream");
        return NULL;
    }
    s->src    = src;
    s->cancel = cancel;
    s->cookie = cookie;
    s->stream.Close  = jxr_stream_close;
    s->stream.EOS    = jxr_stream_eos;
    s->stream.Read   = jxr_stream_read;
    s->stream.Write  = jxr_stream_write;
    s->stream.SetPos = jxr_stream_setpos;
    s->stream.GetPos = jxr_stream_getpos;
    return s;
}

/* libjxr's format converter knows a conversion for every pixel format a
   container can declare except N-channel and pre-multiplied RGBA, which are
   read component by component. Everything ends up 8 bits per component. */
static const PKPixelFormatGUID* jxr_target_format(const PKPixelInfo* pi)
{
    if (pi->grBit & PK_pixfmtHasAlpha) return &GUID_PKPixelFormat32bppRGBA;
    if (pi->cfColorFormat == Y_ONLY)   return &GUID_PKPixelFormat8bppGray;
    return &GUID_PKPixelFormat24bppRGB;
}

/* The RGB pixel format of a sample depth: asking the codec for RGB makes it do
   the YUV or CMYK conversion itself. */
static const PKPixelFormatGUID* jxr_rgb_format(BITDEPTH_BITS bd)
{
    switch (bd) {
        case BD_16:  return &GUID_PKPixelFormat48bppRGB;
        case BD_16S: return &GUID_PKPixelFormat48bppRGBFixedPoint;
        case BD_16F: return &GUID_PKPixelFormat48bppRGBHalf;
        case BD_32S: return &GUID_PKPixelFormat96bppRGBFixedPoint;
        case BD_32F: return &GUID_PKPixelFormat96bppRGBFloat;
        default:     return &GUID_PKPixelFormat24bppRGB;
    }
}

/* Bytes per row of a pixel format: 1-bit pixels are packed into bytes and the
   packed YUV formats store two pixels per four samples. */
static size_t jxr_stride(const PKPixelInfo* pi, int w)
{
    size_t stride;

    app_assert(pi != NULL);
    app_assert(w > 0);

    if (BD_1 == pi->bdBitDepth)
        stride = (size_t)(((pi->cbitUnit * (size_t)w) + 7) >> 3);
    else
        stride = (size_t)((pi->cbitUnit + 7) / 8) * (size_t)w;

    if (IsEqualGUID(pi->pGUIDPixFmt, &GUID_PKPixelFormat12bppYUV420) ||
        IsEqualGUID(pi->pGUIDPixFmt, &GUID_PKPixelFormat16bppYUV422))
        stride >>= 1;

    return stride;
}

/* Bytes per component of a pixel format the converter cannot handle; those are
   8- or 16-bit. */
static int jxr_sample_bytes(BITDEPTH_BITS bd)
{
    switch (bd) {
        case BD_8:  return 1;
        case BD_16: return 2;
        default:    return 0;
    }
}

/* One sample as 8 bits: a 16-bit sample is scaled by 257, so 65535 is 255. */
static unsigned char jxr_sample(const unsigned char* p, int sample_bytes)
{
    if (sample_bytes == 1) return p[0];
    return (unsigned char)(((unsigned int)p[0] | ((unsigned int)p[1] << 8)) / 257u);
}

/* The decoded container of `c->src` as a BGRA raster. */
static LoadStatus jxr_raster(JxrCtx* c, Image* out)
{
    app_assert(c != NULL);
    app_assert(out != NULL);

    JxrStream*          s         = NULL;
    PKImageDecode*      dec       = NULL;
    PKFormatConverter*  conv      = NULL;
    unsigned char*      raw       = NULL;
    unsigned char*      raster    = NULL;
    PKPixelFormatGUID   guid;
    PKPixelInfo         pi;
    PKPixelInfo         want;
    PKPixelInfo         dst;
    PKRect              rect;
    ERR                 err;
    I32                 w = 0, h = 0;
    size_t              stride = 0;
    int                 sample_bytes = 0;
    char                src_text[96];
    char                want_text[96];
    LoadStatus          st = LOAD_ERROR;

    memset(&pi, 0, sizeof pi);
    memset(&want, 0, sizeof want);
    memset(&dst, 0, sizeof dst);

    if (c->cancel && c->cancel(c->cancel_cookie)) return LOAD_CANCELLED;

    s = jxr_stream_open(&c->src, c->cancel, c->cancel_cookie);
    if (!s) return LOAD_ERROR;

    err = PKImageDecode_Create_WMP(&dec);
    if (err != WMP_errSuccess) {
        jxr_fail("could not create a JPEG XR decoder", err);
        goto done;
    }

    err = dec->Initialize(dec, &s->stream);
    if (err != WMP_errSuccess) {
        st = jxr_stream_status(s, "could not read the JPEG XR container", err);
        goto done;
    }

    err = dec->GetSize(dec, &w, &h);
    if (err != WMP_errSuccess) {
        st = jxr_stream_status(s, "could not read the size of the JPEG XR picture", err);
        goto done;
    }
    if (w <= 0 || h <= 0) {
        util_set_error("libjxr read the JPEG XR picture as %dx%d", w, h);
        goto done;
    }
    if (w > INT_MAX / 4 || (size_t)w * (size_t)h > SIZE_MAX / 4) {
        util_set_error("the JPEG XR picture is %dx%d, too large to decode", w, h);
        goto done;
    }

    err = PKImageDecode_GetPixelFormat(dec, &guid);
    if (err != WMP_errSuccess) {
        st = jxr_stream_status(s, "could not read the pixel format of the JPEG XR picture", err);
        goto done;
    }
    pi.pGUIDPixFmt = &guid;
    if (PixelFormatLookup(&pi, LOOKUP_FORWARD) != WMP_errSuccess) {
        util_set_error("libjxr does not know the pixel format the JPEG XR picture "
                       "declares (%08x-%04x-%04x-...)",
                       guid.Data1, guid.Data2, guid.Data3);
        goto done;
    }

    /* An alpha channel in the pixel format is a planar alpha band; the codec
       only reads it when the alpha mode asks for it. */
    if (pi.grBit & PK_pixfmtHasAlpha) dec->WMP.wmiSCP.uAlphaMode = 2;

    /* YUV and CMYK containers are asked for RGB at their own sample depth: the
       codec performs that conversion while decoding. */
    if (pi.cfColorFormat == CMYK || pi.cfColorFormat == YUV_420 ||
        pi.cfColorFormat == YUV_422 || pi.cfColorFormat == YUV_444) {
        PKPixelInfo rgb;
        memset(&rgb, 0, sizeof rgb);
        rgb.pGUIDPixFmt = jxr_rgb_format(pi.bdBitDepth);
        if (PixelFormatLookup(&rgb, LOOKUP_FORWARD) != WMP_errSuccess) {
            jxr_format_text(&pi, src_text, sizeof src_text);
            util_set_error("libjxr has no RGB pixel format for a JPEG XR picture "
                           "of %s", src_text);
            goto done;
        }
        dec->guidPixFormat          = *rgb.pGUIDPixFmt;
        dec->WMP.wmiI.cfColorFormat = CF_RGB;
        dec->WMP.wmiI.bRGB          = 1;
        dec->WMP.wmiI.cBitsPerUnit  = rgb.cbitUnit;
    }

    /* The converter brings every pixel format to gray, RGB or RGBA at 8 bits per
       component; formats it has no entry for stay as the codec wrote them. */
    err = PKCodecFactory_CreateFormatConverter(&conv);
    if (err != WMP_errSuccess) {
        st = jxr_stream_status(s, "could not create a pixel format converter", err);
        goto done;
    }

    want.pGUIDPixFmt = jxr_target_format(&pi);
    if (PixelFormatLookup(&want, LOOKUP_FORWARD) != WMP_errSuccess) {
        util_set_error("libjxr has no target pixel format %08x-%04x-%04x-... for "
                       "the pixel format of the JPEG XR picture",
                       want.pGUIDPixFmt->Data1, want.pGUIDPixFmt->Data2,
                       want.pGUIDPixFmt->Data3);
        goto done;
    }

    err = conv->Initialize(conv, dec, NULL, *want.pGUIDPixFmt);
    if (err != WMP_errSuccess) {
        ERR to_err = err;
        err = conv->Initialize(conv, dec, NULL, dec->guidPixFormat);
        if (err != WMP_errSuccess) {
            jxr_format_text(&pi, src_text, sizeof src_text);
            jxr_format_text(&want, want_text, sizeof want_text);
            util_set_error("libjxr cannot convert a JPEG XR picture of %s to %s "
                           "(%s, code %d) and cannot keep it as it is "
                           "(%s, code %d)",
                           src_text, want_text, jxr_err_name(to_err), (int)to_err,
                           jxr_err_name(err), (int)err);
            goto done;
        }
    }

    err = conv->GetPixelFormat(conv, &guid);
    dst.pGUIDPixFmt = &guid;
    if (err != WMP_errSuccess || PixelFormatLookup(&dst, LOOKUP_FORWARD) != WMP_errSuccess) {
        st = jxr_stream_status(s,
                               "could not read the pixel format it decoded the JPEG XR picture to",
                               err);
        goto done;
    }

    sample_bytes = jxr_sample_bytes(dst.bdBitDepth);
    if (!sample_bytes || dst.cChannel == 0 || dst.cChannel > 4) {
        char dst_text[96];
        jxr_format_text(&dst, dst_text, sizeof dst_text);
        util_set_error("libjxr decoded the JPEG XR picture as %s, which the viewer "
                       "cannot display", dst_text);
        goto done;
    }

    stride = jxr_stride(&dst, w);
    if (stride < jxr_stride(&pi, w)) stride = jxr_stride(&pi, w);

    raw = (unsigned char*)heap_alloc_zero(stride * (size_t)h);
    if (!raw) {
        util_set_error("out of memory for the JPEG XR image %dx%d", w, h);
        goto done;
    }

    rect.X = 0; rect.Y = 0; rect.Width = w; rect.Height = h;
    err = conv->Copy(conv, &rect, raw, (U32)stride);
    if (err != WMP_errSuccess) {
        st = jxr_stream_status(s, "could not decode the JPEG XR picture", err);
        goto done;
    }

    {
        size_t      bytes_per_pixel = (BD_1 == dst.bdBitDepth)
                                        ? 1 : (size_t)((dst.cbitUnit + 7) / 8);
        bool        bgr    = (dst.grBit & PK_pixfmtBGR) != 0;
        bool        alpha  = (dst.grBit & PK_pixfmtHasAlpha) != 0;
        bool        premul = (dst.grBit & PK_pixfmtPreMul) != 0;
        bool        gray   = (dst.cfColorFormat == Y_ONLY);
        alpha_state state  = ALPHA_NO;

        raster = (unsigned char*)heap_alloc((size_t)w * (size_t)h * 4);
        if (!raster) {
            util_set_error("out of memory for the JPEG XR image %dx%d", w, h);
            goto done;
        }

        for (int y = 0; y < h; ++y) {
            if (c->cancel && c->cancel(c->cancel_cookie)) {
                st = LOAD_CANCELLED;
                goto done;
            }

            for (int x = 0; x < w; ++x) {
                const unsigned char* px = raw + (size_t)y * stride + (size_t)x * bytes_per_pixel;
                unsigned int comp[4] = { 0, 0, 0, 255 };

                for (int k = 0; k < (int)dst.cChannel && k < 4; ++k)
                    comp[k] = jxr_sample(px + (size_t)k * (size_t)sample_bytes, sample_bytes);

                unsigned int r, g, b, a;
                if (gray) {
                    r = g = b = comp[0];
                    a = 255;
                } else {
                    r = bgr ? comp[2] : comp[0];
                    g = comp[1];
                    b = bgr ? comp[0] : comp[2];
                    a = alpha ? comp[3] : 255;
                    if (premul && a) {
                        r = r * 255u / a;
                        g = g * 255u / a;
                        b = b * 255u / a;
                    }
                }
                if (a < 255) state = ALPHA_YES;

                size_t i = ((size_t)y * (size_t)w + (size_t)x) * 4;
                raster[i]     = (unsigned char)b;
                raster[i + 1] = (unsigned char)g;
                raster[i + 2] = (unsigned char)r;
                raster[i + 3] = (unsigned char)a;
            }
        }

        if (!image_set(out, w, h, raster, state)) {
            raster = NULL; /* image_set took it */
            st = LOAD_ERROR;
            goto done;
        }
        raster = NULL;
        st = LOAD_OK;
    }

done:
    free(raw);
    free(raster);
    if (conv) conv->Release(&conv);
    if (dec)  PKImageDecode_Release(&dec);
    free(s);
    return st;
}

LoadStatus dec_jxr_open(ByteSource* src, const LoaderOptions* opts,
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

    JxrCtx* c = (JxrCtx*)heap_alloc_zero(sizeof(JxrCtx));
    if (!c) {
        util_set_error("out of memory for the JPEG XR context");
        return LOAD_ERROR;
    }
    c->src           = *src;
    c->app           = opts ? opts->app : NULL;
    c->streaming     = opts ? opts->stream_frames : true;
    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;
    image_init(&c->frame0, c->app);

    LoadStatus st = jxr_raster(c, &c->frame0);
    if (st != LOAD_OK) { jxr_release(c); return st; }

    info->width    = c->frame0.w;
    info->height   = c->frame0.h;
    info->frames   = 1;
    info->loops    = 1;
    info->can_seek = c->src.seekable;

    *ctx = (LoaderCtx*)c;
    return LOAD_OK;
}

LoadStatus dec_jxr_first(LoaderCtx* ctx_, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie)
{
    JxrCtx* c = (JxrCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);
    c->cancel = cancel;
    c->cancel_cookie = cancel_cookie;
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    if (!loader_hand_over_frame(out, &c->frame0, last_call, c->streaming)) {
        util_set_error("out of memory for the first JPEG XR frame");
        return LOAD_ERROR;
    }

    if (info) {
        info->index    = 0;
        info->delay_ms = FRAME_DELAY_FOREVER;
    }
    return LOAD_OK;
}

void dec_jxr_close(LoaderCtx* ctx_)
{
    jxr_release((JxrCtx*)ctx_);
}
