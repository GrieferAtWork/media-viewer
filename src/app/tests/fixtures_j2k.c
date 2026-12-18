#include "../definc.h"

#include "fixtures.h"
#include "fixtures_video.h"
#include "fixtures_j2k.h"

#include <stdio.h>
#include <string.h>

#include "../util.h"

/* --------------------------------------------------------------------------
   fixtures_j2k.c - JPEG 2000 fixtures for the libopenjpeg decoder.

   ffmpeg.exe's native jpeg2000 encoder writes them with -pred dwt53, the
   reversible transform, so the codestream reproduces the seeded pixels bit
   for bit. The JP2 container is the encoder default; -format j2k writes the
   bare codestream. doc/media-fixtures.md.
   -------------------------------------------------------------------------- */

static const char* pix_fmt_of(int channels)
{
    switch (channels) {
        case 1: return "gray";
        case 4: return "rgba";
        default: return "rgb24";
    }
}

/* The seeded RGB(A) (or gray) bytes of the picture `spec` describes. */
static void fill_pixels(const J2kSpec* spec, unsigned char* px)
{
    for (int y = 0; y < spec->h; ++y) {
        for (int x = 0; x < spec->w; ++x) {
            int r, g, b, a;
            fixture_expected_pixel(spec->seed, x, y, &r, &g, &b, &a);
            unsigned char* p = px + ((size_t)y * (size_t)spec->w + (size_t)x) *
                               (size_t)spec->channels;
            if (spec->channels == 1) {
                p[0] = (unsigned char)fixture_gray_at(spec->seed, x, y);
                continue;
            }
            p[0] = (unsigned char)r; p[1] = (unsigned char)g; p[2] = (unsigned char)b;
            if (spec->channels == 4)
                p[3] = (unsigned char)fixture_alpha_at(spec->seed, x, y);
        }
    }
}

bool fixture_write_j2k(const J2kSpec* spec)
{
    app_assert(spec != NULL);
    if (spec->w <= 0 || spec->h <= 0 || spec->channels < 1) return false;

    char* raw_name  = heap_format("j2k-raw-%dx%d-%u.raw", spec->w, spec->h, spec->seed);
    char* raw_path  = raw_name ? fixture_path(raw_name) : NULL;
    char* out_path  = fixture_path(spec->name);
    if (!raw_path || !out_path) { free(raw_name); free(raw_path); free(out_path); return false; }

    unsigned char* px = (unsigned char*)heap_alloc((size_t)spec->w * (size_t)spec->h *
                                                   (size_t)spec->channels);
    if (!px) { free(raw_path); free(out_path); free(raw_name); return false; }
    fill_pixels(spec, px);

    bool ok = fixture_write_raw(raw_name, px,
                                (size_t)spec->w * (size_t)spec->h * (size_t)spec->channels);
    free(px);

    if (ok) {
        char* args;
        if (spec->tile_w > 0) {
            args = heap_format("-f rawvideo -pix_fmt %s -s %dx%d -i \"%s\" "
                               "-frames:v 1 -c:v jpeg2000 -pred dwt53 "
                               "-tile_width %d -tile_height %d%s \"%s\"",
                               pix_fmt_of(spec->channels), spec->w, spec->h, raw_path,
                               spec->tile_w, spec->tile_h,
                               spec->codestream ? " -format j2k" : "",
                               out_path);
        } else {
            args = heap_format("-f rawvideo -pix_fmt %s -s %dx%d -i \"%s\" "
                               "-frames:v 1 -c:v jpeg2000 -pred dwt53%s \"%s\"",
                               pix_fmt_of(spec->channels), spec->w, spec->h, raw_path,
                               spec->codestream ? " -format j2k" : "",
                               out_path);
        }
        ok = args && fixture_run_ffmpeg(args);
        free(args);
    }

    free(raw_path);
    free(out_path);
    free(raw_name);
    return ok;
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

/* j2k_raw.j2c's codestream inside a JP2-style container that carries boxes
   ahead of the codestream box - the shape a JPM file has. */
static void append_box(Buf* b, const char* type, const unsigned char* data, size_t len)
{
    unsigned char hdr[8];
    unsigned long long total = (unsigned long long)len + 8;
    hdr[0] = (unsigned char)(total >> 24);
    hdr[1] = (unsigned char)(total >> 16);
    hdr[2] = (unsigned char)(total >> 8);
    hdr[3] = (unsigned char)total;
    memcpy(hdr + 4, type, 4);
    buf_append(b, hdr, sizeof hdr);
    if (len) buf_append(b, data, len);
}

/* The same box with its size in the 64-bit field that follows a size of 1. */
static void append_box64(Buf* b, const char* type, const unsigned char* data, size_t len)
{
    unsigned char hdr[8] = { 0, 0, 0, 1 };
    memcpy(hdr + 4, type, 4);
    buf_append(b, hdr, sizeof hdr);

    unsigned long long total = (unsigned long long)len + 16;
    unsigned char ext[8];
    ext[0] = (unsigned char)(total >> 56);
    ext[1] = (unsigned char)(total >> 48);
    ext[2] = (unsigned char)(total >> 40);
    ext[3] = (unsigned char)(total >> 32);
    ext[4] = (unsigned char)(total >> 24);
    ext[5] = (unsigned char)(total >> 16);
    ext[6] = (unsigned char)(total >> 8);
    ext[7] = (unsigned char)total;
    buf_append(b, ext, sizeof ext);
    if (len) buf_append(b, data, len);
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

static bool write_wrapped_codestream(const char* name, bool box64)
{
    Buf codestream;
    if (!read_fixture_bytes("j2k_raw.j2c", &codestream)) return false;

    static const unsigned char signature[4] = { 0x0D, 0x0A, 0x87, 0x0A };
    static const unsigned char meta[8] = { 'M', 'J', 'M', ' ', 0, 0, 0, 1 };

    Buf out; buf_init(&out);
    append_box(&out, "jP  ", signature, sizeof signature);
    append_box(&out, "ftyp", meta, sizeof meta);
    append_box(&out, "mhdr", meta, sizeof meta);
    if (box64) append_box64(&out, "jp2c", codestream.data, codestream.len);
    else       append_box(&out, "jp2c", codestream.data, codestream.len);
    append_box(&out, "bpcc", meta, sizeof meta);   /* data after the codestream */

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

static const J2kSpec j2k_rgb   = { "jp2_rgb.jp2",   40, 30, 60, 3, 0,  0,  false };
static const J2kSpec j2k_gray  = { "jp2_gray.jp2",  24, 18, 61, 1, 0,  0,  false };
static const J2kSpec j2k_rgba  = { "jp2_rgba.jp2",  20, 16, 62, 4, 0,  0,  false };
static const J2kSpec j2k_tiles = { "jp2_tiles.jp2", 64, 48, 63, 3, 16, 16, false };
static const J2kSpec j2k_raw   = { "j2k_raw.j2c",   32, 24, 64, 3, 0,  0,  true  };

DEFINE_REQUIRE_FIXTURE(require_fixture_jp2_rgb_jp2)
{
    if (!fixture_write_j2k(&j2k_rgb))
        printf("[fixtures] jp2_rgb.jp2: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jp2_gray_jp2)
{
    if (!fixture_write_j2k(&j2k_gray))
        printf("[fixtures] jp2_gray.jp2: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jp2_rgba_jp2)
{
    if (!fixture_write_j2k(&j2k_rgba))
        printf("[fixtures] jp2_rgba.jp2: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jp2_tiles_jp2)
{
    if (!fixture_write_j2k(&j2k_tiles))
        printf("[fixtures] jp2_tiles.jp2: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_j2k_raw_j2c)
{
    if (!fixture_write_j2k(&j2k_raw))
        printf("[fixtures] j2k_raw.j2c: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jp2_head_only_jp2)
{
    /* The header, nothing after it. */
    require_fixture_jp2_rgb_jp2();
    if (!write_prefix("jp2_head_only.jp2", "jp2_rgb.jp2", 12))
        printf("[fixtures] jp2_head_only.jp2: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_j2k_cut_j2c)
{
    /* A codestream cut inside the first tile. */
    require_fixture_j2k_raw_j2c();
    if (!write_prefix("j2k_cut.j2c", "j2k_raw.j2c", 60))
        printf("[fixtures] j2k_cut.j2c: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_not_jp2_jp2)
{
    /* Bytes that name a JPEG 2000 file by extension and are none. */
    static const unsigned char junk[16] = {
        0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
        0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF
    };
    if (!fixture_write_raw("not_jp2.jp2", junk, sizeof junk))
        printf("[fixtures] not_jp2.jp2: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jpm_wrapped_jpm)
{
    /* A codestream behind other boxes, the way a JPM file carries it. */
    if (!write_wrapped_codestream("jpm_wrapped.jpm", false))
        printf("[fixtures] jpm_wrapped.jpm: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jpf_wrapped_jpf)
{
    /* The same, with the codestream box sized by the 64-bit field a size of 1
       introduces - the shape a JPF file has. */
    if (!write_wrapped_codestream("jpf_wrapped.jpf", true))
        printf("[fixtures] jpf_wrapped.jpf: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jp2_as_txt_txt)
{
    /* A JP2 codestream under a text extension: the header decides. */
    require_fixture_jp2_gray_jp2();
    if (!write_prefix("jp2_as_txt.txt", "jp2_gray.jp2", 0))
        printf("[fixtures] jp2_as_txt.txt: %s\n", util_last_error());
}
