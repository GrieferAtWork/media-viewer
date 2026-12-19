#include "../definc.h"

#include "fixtures.h"
#include "fixtures_jxr.h"

#include <stdio.h>
#include <string.h>

#include "../util.h"
#include "../../external/libjxr/include/JXRGlue.h"

/* --------------------------------------------------------------------------
   fixtures_jxr.c - JPEG XR fixtures for the libjxr reader. They are encoded by
   the vendored libjxr encoder, all subbands kept and no flex bits trimmed, so
   the decoder reads back the samples it was given. doc/decoders/jxr.md.
   -------------------------------------------------------------------------- */

const JxrSpec JXR_RGB    = { "jxr_rgb.jxr",    40, 30, 90, JXR_PIX_24RGB,    YUV_444, 3, 1, 0, false, false };
const JxrSpec JXR_ALPHA  = { "jxr_alpha.jxr",  20, 16, 91, JXR_PIX_32RGBA,   YUV_444, 4, 1, 0, false, true  };
const JxrSpec JXR_GRAY   = { "jxr_gray.jxr",   24, 18, 92, JXR_PIX_8GRAY,    Y_ONLY,  1, 1, 0, false, false };
const JxrSpec JXR_16BIT  = { "jxr_16bit.jxr",  8,  8,  93, JXR_PIX_48RGB,    YUV_444, 3, 2, 0, false, false };
const JxrSpec JXR_GRAY16 = { "jxr_gray16.jxr", 12, 10, 94, JXR_PIX_16GRAY,   Y_ONLY,  1, 2, 0, false, false };
const JxrSpec JXR_RGBA16 = { "jxr_rgba16.jxr", 10, 8,  95, JXR_PIX_64RGBA,   YUV_444, 4, 2, 0, false, true  };
const JxrSpec JXR_YUV422 = { "jxr_yuv422.jxr", 32, 24, 96, JXR_PIX_24RGB,   YUV_422, 3, 1, 1, true,  false };
const JxrSpec JXR_YUV420 = { "jxr_yuv420.jxr", 32, 24, 97, JXR_PIX_24RGB,   YUV_420, 3, 1, 1, true,  false };
const JxrSpec JXR_CMYK   = { "jxr_cmyk.jxr",   16, 12, 98, JXR_PIX_32CMYK,  CMYK,    4, 1, 1, true,  false };

static PKPixelFormatGUID fixture_jxr_guid(const JxrSpec* spec)
{
    PKPixelFormatGUID guid = GUID_PKPixelFormatDontCare;
    switch (spec->pixfmt) {
        case JXR_PIX_24RGB:    guid = GUID_PKPixelFormat24bppRGB;    break;
        case JXR_PIX_32RGBA:   guid = GUID_PKPixelFormat32bppRGBA;   break;
        case JXR_PIX_8GRAY:    guid = GUID_PKPixelFormat8bppGray;    break;
        case JXR_PIX_16GRAY:   guid = GUID_PKPixelFormat16bppGray;   break;
        case JXR_PIX_48RGB:    guid = GUID_PKPixelFormat48bppRGB;    break;
        case JXR_PIX_64RGBA:   guid = GUID_PKPixelFormat64bppRGBA;   break;
        case JXR_PIX_32CMYK:   guid = GUID_PKPixelFormat32bppCMYK;   break;
    }
    return guid;
}

/* The colour of a fixture pixel; flat fixtures repeat the one of pixel 0,0. */
static pixel_bgra fixture_jxr_color(const JxrSpec* spec, int x, int y)
{
    return fixture_expected_pixel(spec->seed, spec->flat ? 0 : x, spec->flat ? 0 : y);
}

unsigned int fixture_jxr_sample(const JxrSpec* spec, int x, int y, int channel)
{
    app_assert(spec != NULL);

    pixel_bgra px = fixture_jxr_color(spec, x, y);
    int r = pixel_bgra_getr(px), g = pixel_bgra_getg(px), b = pixel_bgra_getb(px);
    int a = pixel_bgra_geta(px);
    if (channel == 3 && spec->alpha) a = (int)fixture_alpha_at(spec->seed, x, y);

    unsigned int v;
    switch (channel) {
        case 0:   v = (spec->color == CMYK) ? (unsigned)(255 - r) : (unsigned)r; break;
        case 1:   v = (spec->color == CMYK) ? (unsigned)(255 - g) : (unsigned)g; break;
        case 2:   v = (spec->color == CMYK) ? (unsigned)(255 - b) : (unsigned)b; break;
        default:  v = (spec->color == CMYK) ? 0u : (unsigned)a; break;
    }
    return (spec->sample_bytes == 2) ? v * 257u : v;
}

pixel_bgra fixture_jxr_pixel(const JxrSpec* spec, int x, int y)
{
    app_assert(spec != NULL);

    /* 16-bit fixtures store each sample as value * 257; the reader scales it
       back to 8 bits. */
    unsigned int scale = (spec->sample_bytes == 2) ? 257u : 1u;

    if (spec->color == CMYK)
        return pixel_bgra_of(255 - (int)(fixture_jxr_sample(spec, x, y, 2) / scale),
                             255 - (int)(fixture_jxr_sample(spec, x, y, 1) / scale),
                             255 - (int)(fixture_jxr_sample(spec, x, y, 0) / scale),
                             255);

    /* A gray picture has one sample per pixel, which the reader repeats in all
       channels. */
    int g_channel = (spec->channels == 1) ? 0 : 1;
    int b_channel = (spec->channels == 1) ? 0 : 2;

    return pixel_bgra_of((int)(fixture_jxr_sample(spec, x, y, b_channel) / scale),
                         (int)(fixture_jxr_sample(spec, x, y, g_channel) / scale),
                         (int)(fixture_jxr_sample(spec, x, y, 0) / scale),
                         spec->alpha ? (int)(fixture_jxr_sample(spec, x, y, 3) / scale)
                                     : 255);
}

int fixture_jxr_tolerance(const JxrSpec* spec)
{
    app_assert(spec != NULL);
    return spec->tolerance;
}

bool fixture_write_jxr(const JxrSpec* spec)
{
    app_assert(spec != NULL);
    if (spec->w <= 0 || spec->h <= 0) return false;

    int components = spec->channels;
    int sample     = spec->sample_bytes;
    size_t stride  = (size_t)spec->w * (size_t)components * (size_t)sample;

    unsigned char* px = (unsigned char*)heap_alloc_zero(stride * (size_t)spec->h);
    if (!px) {
        util_set_error("out of memory for the JPEG XR fixture %s", spec->name);
        return false;
    }

    for (int y = 0; y < spec->h; ++y) {
        for (int x = 0; x < spec->w; ++x) {
            for (int ch = 0; ch < components; ++ch) {
                unsigned int v = fixture_jxr_sample(spec, x, y, ch);
                unsigned char* p = px + (size_t)y * stride +
                                   ((size_t)x * (size_t)components + (size_t)ch) * (size_t)sample;
                p[0] = (unsigned char)(v & 0xFF);
                if (sample == 2) p[1] = (unsigned char)(v >> 8);
            }
        }
    }

    PKPixelFormatGUID guid = fixture_jxr_guid(spec);

    CWMIStrCodecParam scp;
    memset(&scp, 0, sizeof scp);
    scp.cfColorFormat      = spec->color;
    scp.bdBitDepth         = BD_LONG;
    scp.olOverlap          = OL_TWO;
    scp.bfBitstreamFormat  = SPATIAL;
    scp.sbSubband          = SB_ALL;
    scp.uiTrimFlexBits     = 0;
    scp.uAlphaMode         = spec->alpha ? 2 : 0;
    scp.cChannel           = (size_t)components;
    scp.cNumOfSliceMinus1V = 0;
    scp.cNumOfSliceMinus1H = 0;

    char* path = fixture_path(spec->name);
    struct WMPStream* ws = NULL;
    PKImageEncode* enc = NULL;

    if (!path) {
        free(px);
        util_set_error("out of memory for the path of %s", spec->name);
        return false;
    }

    bool ok = true;
    ERR err = CreateWS_File(&ws, path, "wb");
    if (err != WMP_errSuccess) ok = false;

    if (ok && PKImageEncode_Create_WMP(&enc) != WMP_errSuccess) ok = false;

    if (ok) {
        err = enc->Initialize(enc, ws, &scp, sizeof scp);
        if (err != WMP_errSuccess) ok = false;
    }
    if (ok) {
        PKImageEncode_SetPixelFormat(enc, guid);
        PKImageEncode_SetSize(enc, spec->w, spec->h);
        PKImageEncode_SetResolution(enc, 96.0f, 96.0f);
        err = enc->WritePixels(enc, (U32)spec->h, px, (U32)stride);
        if (err != WMP_errSuccess) ok = false;
    }
    if (enc) {
        /* Release closes the stream it was initialized with. */
        enc->Terminate(enc);
        enc->Release(&enc);
    } else if (ws) {
        CloseWS_File(&ws);
    }

    free(px);
    free(path);

    if (!ok) util_set_error("libjxr could not encode %s", spec->name);
    return ok;
}

/* The first `keep` bytes of an encoded fixture under `name`; keep 0 copies the
   whole file. */
static bool write_prefix(const char* name, const char* source, size_t keep)
{
    char* path = fixture_path(source);
    FILE* f = path ? fopen(path, "rb") : NULL;
    free(path);
    if (!f) {
        util_set_error("could not read %s", source);
        return false;
    }

    Buf b; buf_init(&b);
    unsigned char block[1024];
    size_t got;
    while ((got = fread(block, 1, sizeof block, f)) > 0) {
        if (!keep) { buf_append(&b, block, got); continue; }
        size_t remaining = keep - b.len;
        if (remaining == 0) break;
        buf_append(&b, block, remaining < got ? remaining : got);
    }
    fclose(f);

    size_t n = b.len;
    char* bytes = buf_take(&b);
    if (!bytes) {
        util_set_error("out of memory for %s", name);
        return false;
    }
    bool ok = fixture_write_raw(name, bytes, n);
    free(bytes);
    return ok;
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jxr_rgb_jxr)
{
    if (!fixture_write_jxr(&JXR_RGB))
        printf("[fixtures] jxr_rgb.jxr: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jxr_alpha_jxr)
{
    if (!fixture_write_jxr(&JXR_ALPHA))
        printf("[fixtures] jxr_alpha.jxr: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jxr_gray_jxr)
{
    if (!fixture_write_jxr(&JXR_GRAY))
        printf("[fixtures] jxr_gray.jxr: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jxr_16bit_jxr)
{
    if (!fixture_write_jxr(&JXR_16BIT))
        printf("[fixtures] jxr_16bit.jxr: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jxr_gray16_jxr)
{
    if (!fixture_write_jxr(&JXR_GRAY16))
        printf("[fixtures] jxr_gray16.jxr: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jxr_rgba16_jxr)
{
    if (!fixture_write_jxr(&JXR_RGBA16))
        printf("[fixtures] jxr_rgba16.jxr: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jxr_yuv422_jxr)
{
    if (!fixture_write_jxr(&JXR_YUV422))
        printf("[fixtures] jxr_yuv422.jxr: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jxr_yuv420_jxr)
{
    if (!fixture_write_jxr(&JXR_YUV420))
        printf("[fixtures] jxr_yuv420.jxr: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jxr_cmyk_jxr)
{
    if (!fixture_write_jxr(&JXR_CMYK))
        printf("[fixtures] jxr_cmyk.jxr: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jxr_head_only_jxr)
{
    /* The container header and nothing else. */
    require_fixture_jxr_rgb_jxr();
    if (!write_prefix("jxr_head_only.jxr", JXR_RGB.name, 20))
        printf("[fixtures] jxr_head_only.jxr: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jxr_cut_jxr)
{
    /* A container whose tile data is cut short. */
    require_fixture_jxr_rgb_jxr();
    if (!write_prefix("jxr_cut.jxr", JXR_RGB.name, 40))
        printf("[fixtures] jxr_cut.jxr: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_not_jxr_jxr)
{
    /* Bytes that name a JPEG XR file by extension and are none. */
    static const unsigned char junk[16] = {
        0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
        0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF
    };
    if (!fixture_write_raw("not_jxr.jxr", junk, sizeof junk))
        printf("[fixtures] not_jxr.jxr: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jxr_as_txt_txt)
{
    /* The same picture under a text extension. */
    require_fixture_jxr_rgb_jxr();
    if (!write_prefix("jxr_as_txt.txt", JXR_RGB.name, 0))
        printf("[fixtures] jxr_as_txt.txt: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jxr_as_wdp_wdp)
{
    require_fixture_jxr_rgb_jxr();
    if (!write_prefix("jxr_as_wdp.wdp", JXR_RGB.name, 0))
        printf("[fixtures] jxr_as_wdp.wdp: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jxr_as_hdp_hdp)
{
    require_fixture_jxr_rgb_jxr();
    if (!write_prefix("jxr_as_hdp.hdp", JXR_RGB.name, 0))
        printf("[fixtures] jxr_as_hdp.hdp: %s\n", util_last_error());
}
