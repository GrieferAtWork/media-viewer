#include "../definc.h"

#include "fixtures.h"
#include "fixtures_video.h"
#include "fixtures_jxl.h"

#include <stdio.h>
#include <string.h>

#include "../util.h"

/* --------------------------------------------------------------------------
   fixtures_jxl.c - JPEG XL fixtures for the libjxl decoder.

   ffmpeg.exe's libjxl encoder writes them with -distance 0, so the codestream
   reproduces the seeded pixels bit for bit. The encoder emits the bare
   codestream; the container is built by hand around it. doc/media-fixtures.md.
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
static void fill_pixels(const JxlSpec* spec, unsigned char* px)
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

bool fixture_write_jxl(const JxlSpec* spec)
{
    app_assert(spec != NULL);
    if (spec->w <= 0 || spec->h <= 0 || spec->channels < 1) return false;

    char* raw_name  = heap_format("jxl-raw-%dx%d-%u.raw", spec->w, spec->h, spec->seed);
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
        if (spec->effort > 0) {
            args = heap_format("-f rawvideo -pix_fmt %s -s %dx%d -i \"%s\" "
                               "-frames:v 1 -c:v libjxl -distance 0 -effort %d \"%s\"",
                               pix_fmt_of(spec->channels), spec->w, spec->h, raw_path,
                               spec->effort, out_path);
        } else {
            args = heap_format("-f rawvideo -pix_fmt %s -s %dx%d -i \"%s\" "
                               "-frames:v 1 -c:v libjxl -distance 0 \"%s\"",
                               pix_fmt_of(spec->channels), spec->w, spec->h, raw_path,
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

void fixtures_prepare_jxl(void)
{
    static const JxlSpec specs[] = {
        { "jxl_rgb.jxl",   40, 30, 70, 3, 0 },
        { "jxl_gray.jxl",  24, 18, 71, 1, 0 },
        { "jxl_rgba.jxl",  20, 16, 72, 4, 0 },
    };

    for (size_t i = 0; i < countof(specs); ++i) {
        if (!fixture_write_jxl(&specs[i]))
            printf("[fixtures] %s: %s\n", specs[i].name, util_last_error());
    }

    /* The codestream of jxl_rgb.jxl, wrapped in a container. */
    if (!write_container("jxl_container.jxl", "jxl_rgb.jxl"))
        printf("[fixtures] jxl_container.jxl: %s\n", util_last_error());

    /* The codestream marker, nothing after it. */
    if (!write_prefix("jxl_head_only.jxl", "jxl_rgb.jxl", 2))
        printf("[fixtures] jxl_head_only.jxl: %s\n", util_last_error());

    /* A codestream cut inside the first frame. */
    if (!write_prefix("jxl_cut.jxl", "jxl_rgb.jxl", 40))
        printf("[fixtures] jxl_cut.jxl: %s\n", util_last_error());

    /* Bytes that name a JPEG XL file by extension and are none. */
    static const unsigned char junk[16] = {
        0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
        0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF
    };
    if (!fixture_write_raw("not_jxl.jxl", junk, sizeof junk))
        printf("[fixtures] not_jxl.jxl: %s\n", util_last_error());

    /* A codestream under a text extension: the header decides. */
    if (!write_prefix("jxl_as_txt.txt", "jxl_gray.jxl", 0))
        printf("[fixtures] jxl_as_txt.txt: %s\n", util_last_error());
}
