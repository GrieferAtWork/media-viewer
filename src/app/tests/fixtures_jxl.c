#include "../definc.h"

#include "fixtures.h"
#include "fixtures_jxl.h"

#include <stdio.h>
#include <string.h>

#include "../util.h"
#include "../../external/libjxl/include/jxl/encode.h"

/* --------------------------------------------------------------------------
   fixtures_jxl.c - JPEG XL fixtures for the libjxl decoder.

   They are encoded by the vendored libjxl encoder (libjxlenc.lib) in lossless
   mode, so the decoded pixels are exactly the seeded ones. Frame i of an
   animation is seeded with seed + i; the preview is seeded with thumb_seed.
   doc/media-fixtures.md.
   -------------------------------------------------------------------------- */

/* The seeded RGB(A) (or gray) bytes of a `channels`-component picture. */
static void fill_pixels(unsigned int seed, int w, int h, int channels,
                        unsigned char* px)
{
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            unsigned char* p = px + ((size_t)y * (size_t)w + (size_t)x) *
                               (size_t)channels;
            if (channels == 1) {
                p[0] = (unsigned char)fixture_gray_at(seed, x, y);
                continue;
            }
            int r, g, b, a;
            fixture_expected_pixel(seed, x, y, &r, &g, &b, &a);
            p[0] = (unsigned char)r; p[1] = (unsigned char)g; p[2] = (unsigned char)b;
            if (channels == 4)
                p[3] = (unsigned char)fixture_alpha_at(seed, x, y);
        }
    }
}

static bool add_frame(JxlEncoderFrameSettings* fs, const unsigned char* px,
                      int w, int h, int channels, bool preview)
{
    JxlPixelFormat fmt;
    fmt.num_channels = (size_t)channels;
    fmt.data_type    = JXL_TYPE_UINT8;
    fmt.endianness   = JXL_NATIVE_ENDIAN;
    fmt.align        = 0;

    size_t size = (size_t)w * (size_t)h * (size_t)channels;
    JxlEncoderStatus st = preview ? JxlEncoderAddPreviewFrame(fs, &fmt, px, size)
                                  : JxlEncoderAddImageFrame(fs, &fmt, px, size);
    if (st != JXL_ENC_SUCCESS) {
        util_set_error("the JPEG XL encoder rejected a %dx%d frame", w, h);
        return false;
    }
    return true;
}

bool fixture_write_jxl(const JxlSpec* spec)
{
    app_assert(spec != NULL);
    if (spec->w <= 0 || spec->h <= 0 || spec->channels < 1) return false;

    JxlEncoder* enc = JxlEncoderCreate(NULL);
    if (!enc) {
        util_set_error("out of memory for the JPEG XL encoder");
        return false;
    }

    JxlBasicInfo info;
    JxlEncoderInitBasicInfo(&info);
    info.xsize    = (unsigned int)spec->w;
    info.ysize    = (unsigned int)spec->h;
    info.bits_per_sample = 8;
    info.exponent_bits_per_sample = 0;
    info.uses_original_profile = JXL_TRUE;
    info.num_color_channels = (spec->channels == 1) ? 1 : 3;
    if (spec->channels == 4) {
        info.num_extra_channels   = 1;
        info.alpha_bits           = 8;
        info.alpha_exponent_bits  = 0;
    }
    if (spec->thumb_w > 0 && spec->thumb_h > 0) {
        info.have_preview  = JXL_TRUE;
        info.preview.xsize = (unsigned int)spec->thumb_w;
        info.preview.ysize = (unsigned int)spec->thumb_h;
    }
    if (spec->frames > 1) {
        info.have_animation = JXL_TRUE;
        info.animation.tps_numerator   = 1000;   /* a tick is a millisecond */
        info.animation.tps_denominator = 1;
        info.animation.num_loops       = 0;      /* play forever */
        info.animation.have_timecodes  = JXL_FALSE;
    }

    bool ok = JxlEncoderSetBasicInfo(enc, &info) == JXL_ENC_SUCCESS;
    if (ok) {
        JxlColorEncoding color;
        JxlColorEncodingSetToSRGB(&color, (spec->channels == 1) ? JXL_TRUE : JXL_FALSE);
        ok = JxlEncoderSetColorEncoding(enc, &color) == JXL_ENC_SUCCESS;
    }

    JxlEncoderFrameSettings* fs = ok ? JxlEncoderFrameSettingsCreate(enc, NULL) : NULL;
    if (!fs) {
        util_set_error("out of memory for the JPEG XL frame settings");
        ok = false;
    } else {
        JxlEncoderSetFrameLossless(fs, JXL_TRUE);
        if (spec->frames > 1) {
            JxlFrameHeader header;
            memset(&header, 0, sizeof header);
            header.duration = (unsigned int)(spec->frame_delay_ms > 0 ?
                                            spec->frame_delay_ms : 100);
            ok = JxlEncoderSetFrameHeader(fs, &header) == JXL_ENC_SUCCESS;
        }
    }

    unsigned char* px = NULL;
    if (ok) {
        size_t image_bytes  = (size_t)spec->w * (size_t)spec->h * (size_t)spec->channels;
        size_t thumb_bytes  = (size_t)spec->thumb_w * (size_t)spec->thumb_h *
                              (size_t)spec->channels;
        px = (unsigned char*)heap_alloc(image_bytes > thumb_bytes ? image_bytes
                                                                   : thumb_bytes);
        if (!px) {
            util_set_error("out of memory for the JPEG XL fixture pixels");
            ok = false;
        }
    }

    if (ok && spec->thumb_w > 0 && spec->thumb_h > 0) {
        fill_pixels(spec->thumb_seed, spec->thumb_w, spec->thumb_h,
                    spec->channels, px);
        ok = add_frame(fs, px, spec->thumb_w, spec->thumb_h, spec->channels, true);
    }

    int frames = spec->frames > 1 ? spec->frames : 1;
    for (int i = 0; ok && i < frames; ++i) {
        fill_pixels(spec->seed + (unsigned int)i, spec->w, spec->h,
                    spec->channels, px);
        ok = add_frame(fs, px, spec->w, spec->h, spec->channels, false);
    }
    free(px);

    Buf out; buf_init(&out);
    if (ok) {
        JxlEncoderCloseInput(enc);
        unsigned char block[8192];
        JxlEncoderStatus st = JXL_ENC_NEED_MORE_OUTPUT;
        while (st == JXL_ENC_NEED_MORE_OUTPUT) {
            uint8_t* next  = block;
            size_t   avail = sizeof block;
            st = JxlEncoderProcessOutput(enc, &next, &avail);
            buf_append(&out, block, sizeof block - avail);
            if (st == JXL_ENC_ERROR) {
                util_set_error("the JPEG XL encoder could not finish %s", spec->name);
                ok = false;
            }
        }
    }
    JxlEncoderDestroy(enc);

    size_t n = out.len;
    char* bytes = buf_take(&out);
    if (!bytes) {
        util_set_error("out of memory for %s", spec->name);
        return false;
    }
    bool written = fixture_write_raw(spec->name, bytes, n);
    free(bytes);
    return written;
}

/* The first `keep` bytes of a prepared fixture, written under `name`; keep 0
   copies the whole file. */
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
        size_t take = keep ? (got > keep ? keep : got) : got;
        buf_append(&b, block, take);
        if (keep && b.len >= keep) break;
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

static bool read_fixture_bytes(const char* name, Buf* out)
{
    char* path = fixture_path(name);
    FILE* f = path ? fopen(path, "rb") : NULL;
    free(path);
    if (!f) {
        util_set_error("could not read %s", name);
        return false;
    }
    buf_init(out);
    unsigned char block[1024];
    size_t got;
    while ((got = fread(block, 1, sizeof block, f)) > 0) buf_append(out, block, got);
    fclose(f);
    return true;
}

/* jxl_rgb.jxl's codestream inside a JXL container: the 12-byte signature box,
   a ftyp box naming the 'jxl ' brand, then the 'jxlc' box that carries the
   codestream; its 32-bit size counts its own header. */
static bool write_container(const char* name, const char* source)
{
    Buf codestream;
    if (!read_fixture_bytes(source, &codestream)) return false;

    static const unsigned char signature[12] = {
        0x00, 0x00, 0x00, 0x0C, 'J', 'X', 'L', ' ', 0x0D, 0x0A, 0x87, 0x0A
    };
    static const unsigned char ftyp[20] = {
        0x00, 0x00, 0x00, 0x14, 'f', 't', 'y', 'p',
        'j', 'x', 'l', ' ', 0x00, 0x00, 0x00, 0x00,
        'j', 'x', 'l', ' '
    };

    Buf out; buf_init(&out);
    buf_append(&out, signature, sizeof signature);
    buf_append(&out, ftyp, sizeof ftyp);

    unsigned char hdr[8];
    unsigned long long total = (unsigned long long)codestream.len + 8;
    hdr[0] = (unsigned char)(total >> 24);
    hdr[1] = (unsigned char)(total >> 16);
    hdr[2] = (unsigned char)(total >> 8);
    hdr[3] = (unsigned char)total;
    hdr[4] = 'j'; hdr[5] = 'x'; hdr[6] = 'l'; hdr[7] = 'c';
    buf_append(&out, hdr, sizeof hdr);
    buf_append(&out, codestream.data, codestream.len);

    size_t n = out.len;
    char* bytes = buf_take(&out);
    free(codestream.data);
    if (!bytes) {
        util_set_error("out of memory for %s", name);
        return false;
    }
    bool ok = fixture_write_raw(name, bytes, n);
    free(bytes);
    return ok;
}

static const JxlSpec jxl_rgb        = { "jxl_rgb.jxl",       40, 30, 70, 3, 0,  0,  0,  1, 0 };
static const JxlSpec jxl_gray       = { "jxl_gray.jxl",      24, 18, 71, 1, 0,  0,  0,  1, 0 };
static const JxlSpec jxl_rgba       = { "jxl_rgba.jxl",      20, 16, 72, 4, 0,  0,  0,  1, 0 };
static const JxlSpec jxl_thumb      = { "jxl_thumb.jxl",     40, 30, 70, 3, 10, 8,  73, 1, 0 };
static const JxlSpec jxl_anim       = { "jxl_anim.jxl",      20, 16, 74, 3, 0,  0,  0,  3,  100 };
static const JxlSpec jxl_anim_thumb = { "jxl_anim_thumb.jxl",20, 16, 74, 3, 5,  4,  75, 3,  100 };

DEFINE_REQUIRE_FIXTURE(require_fixture_jxl_rgb_jxl)
{
    if (!fixture_write_jxl(&jxl_rgb))
        printf("[fixtures] jxl_rgb.jxl: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jxl_gray_jxl)
{
    if (!fixture_write_jxl(&jxl_gray))
        printf("[fixtures] jxl_gray.jxl: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jxl_rgba_jxl)
{
    if (!fixture_write_jxl(&jxl_rgba))
        printf("[fixtures] jxl_rgba.jxl: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jxl_thumb_jxl)
{
    if (!fixture_write_jxl(&jxl_thumb))
        printf("[fixtures] jxl_thumb.jxl: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jxl_anim_jxl)
{
    if (!fixture_write_jxl(&jxl_anim))
        printf("[fixtures] jxl_anim.jxl: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jxl_anim_thumb_jxl)
{
    if (!fixture_write_jxl(&jxl_anim_thumb))
        printf("[fixtures] jxl_anim_thumb.jxl: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jxl_container_jxl)
{
    /* The codestream of jxl_rgb.jxl, wrapped in a container. */
    require_fixture_jxl_rgb_jxl();
    if (!write_container("jxl_container.jxl", "jxl_rgb.jxl"))
        printf("[fixtures] jxl_container.jxl: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jxl_head_only_jxl)
{
    /* The codestream marker, nothing after it. */
    require_fixture_jxl_rgb_jxl();
    if (!write_prefix("jxl_head_only.jxl", "jxl_rgb.jxl", 2))
        printf("[fixtures] jxl_head_only.jxl: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jxl_cut_jxl)
{
    /* A codestream cut inside the first frame. */
    require_fixture_jxl_rgb_jxl();
    if (!write_prefix("jxl_cut.jxl", "jxl_rgb.jxl", 40))
        printf("[fixtures] jxl_cut.jxl: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_not_jxl_jxl)
{
    /* Bytes that name a JPEG XL file by extension and are none. */
    static const unsigned char junk[16] = {
        0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
        0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF
    };
    if (!fixture_write_raw("not_jxl.jxl", junk, sizeof junk))
        printf("[fixtures] not_jxl.jxl: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jxl_as_txt_txt)
{
    /* A codestream under a text extension: the header decides. */
    require_fixture_jxl_gray_jxl();
    if (!write_prefix("jxl_as_txt.txt", "jxl_gray.jxl", 0))
        printf("[fixtures] jxl_as_txt.txt: %s\n", util_last_error());
}
