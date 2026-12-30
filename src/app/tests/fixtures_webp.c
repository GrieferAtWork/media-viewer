#include "../definc.h"

#include "fixtures.h"
#include "fixtures_video.h"
#include "fixtures_webp.h"

#include <stdio.h>
#include <string.h>

#include "../util.h"

/* --------------------------------------------------------------------------
 * fixtures_webp.c - WebP fixtures for the libwebp decoder.

 * FFmpeg encodes a seeded RGBA picture losslessly, so the decoded pixels are
 * fixture_expected_pixel values. Animation containers are written by hand
 * around those frame bitstreams: VP8X carries the canvas, ANIM the repeat count,
 * each ANMF a frame's place on the canvas, its duration and its disposal and
 * blend flags. doc/decoders/webp.md.
 * -------------------------------------------------------------------------- */

static void put32(char* p, unsigned int v)
{
    p[0] = (char)(v & 0xFFu);
    p[1] = (char)((v >> 8) & 0xFFu);
    p[2] = (char)((v >> 16) & 0xFFu);
    p[3] = (char)((v >> 24) & 0xFFu);
}

static void put24(char* p, unsigned int v)
{
    p[0] = (char)(v & 0xFFu);
    p[1] = (char)((v >> 8) & 0xFFu);
    p[2] = (char)((v >> 16) & 0xFFu);
}

/* A RIFF chunk: fourcc, payload size, payload. */
static void append_chunk(Buf* b, const char* fourcc, const char* payload, size_t size)
{
    char header[8];
    memcpy(header, fourcc, 4);
    put32(header + 4, (unsigned int)size);
    buf_append(b, header, 8);
    buf_append(b, payload, size);
}

unsigned int fixture_webp_alpha_at(unsigned int seed, int x, int y)
{
    return 128u + (fixture_alpha_at(seed, x, y) & 0x7Fu);
}

/* The RGBA bytes of the seeded picture: opaque, the fixture_alpha_at channel
 * lifted into [128..255], or fully transparent. */
static void fill_rgba(int w, int h, unsigned int seed, int alpha, unsigned char* px)
{
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            pixel_bgra want = fixture_expected_pixel(seed, x, y);
            unsigned char* p = px + ((size_t)y * (size_t)w + (size_t)x) * 4;
            p[0] = pixel_bgra_getr(want); p[1] = pixel_bgra_getg(want); p[2] = pixel_bgra_getb(want);
            p[3] = (alpha == WEBP_ALPHA_NONE)   ? 255u
                  : (alpha == WEBP_ALPHA_CLEAR) ? 0u
                  : fixture_webp_alpha_at(seed, x, y);
        }
    }
}

/* FFmpeg's lossless WebP of the seeded picture, written to `name`. */
static bool encode_picture(const char* name, int w, int h, unsigned int seed, int alpha)
{
    if (w <= 0 || h <= 0) return false;

    char* raw_name  = heap_format("webp-raw-%dx%d-%u-%d.raw", w, h, seed, alpha);
    char* raw_path  = raw_name ? fixture_path(raw_name) : NULL;
    char* out_path  = fixture_path(name);
    if (!raw_path || !out_path) { free(raw_name); free(raw_path); free(out_path); return false; }

    unsigned char* px = malloc((size_t)w * (size_t)h * 4);
    if (!px) { free(raw_path); free(out_path); free(raw_name); return false; }
    fill_rgba(w, h, seed, alpha, px);

    bool ok = fixture_write_raw(raw_name, px, (size_t)w * (size_t)h * 4);
    free(px);

    if (ok) {
        char* args = heap_format("-f rawvideo -pix_fmt rgba -s %dx%d -i \"%s\" "
                                 "-c:v webp -lossless 1 -pix_fmt bgra \"%s\"",
                                 w, h, raw_path, out_path);
        ok = args && fixture_run_ffmpeg(args);
        free(args);
    }

    free(raw_path);
    free(out_path);
    free(raw_name);
    return ok;
}

bool fixture_write_webp_still(const char* name, int w, int h, unsigned int seed, int alpha)
{
    return encode_picture(name, w, h, seed, alpha);
}

/* The fourcc, size and payload of the file's image chunk, padding byte included:
 * the bitstream a frame of a hand-written container carries. */
static bool image_chunk(const char* name, char** out, size_t* out_len)
{
    app_assert(out != NULL);
    app_assert(out_len != NULL);

    char* path = fixture_path(name);
    size_t len = 0;
    char* data = heap_read_file(path, &len);
    free(path);

    if (!data || len < 12 || memcmp(data, "RIFF", 4) != 0 || memcmp(data + 8, "WEBP", 4) != 0) {
        free(data);
        util_set_error("%s is not a WebP file", name);
        return false;
    }

    size_t pos = 12;
    while (pos + 8 <= len) {
        unsigned int size = (unsigned int)(unsigned char)data[pos + 4]
                          | ((unsigned int)(unsigned char)data[pos + 5] << 8)
                          | ((unsigned int)(unsigned char)data[pos + 6] << 16)
                          | ((unsigned int)(unsigned char)data[pos + 7] << 24);
        size_t padded = size + (size & 1u);
        bool image = memcmp(data + pos, "VP8L", 4) == 0 || memcmp(data + pos, "VP8 ", 4) == 0;

        if (image && pos + 8 + padded <= len) {
            *out_len = 8 + padded;
            *out = malloc(*out_len);
            if (!*out) { free(data); util_set_error("out of memory for the frame bitstream"); return false; }
            memcpy(*out, data + pos, *out_len);
            free(data);
            return true;
        }
        pos += 8 + padded;
    }

    free(data);
    util_set_error("%s carries no image chunk", name);
    return false;
}

bool fixture_write_webp_anim(const char* name, int canvas_w, int canvas_h,
                             unsigned int bgcolor, int loops,
                             const WebpFrame* frames, int count)
{
    app_assert(frames != NULL);
    if (canvas_w <= 0 || canvas_h <= 0 || count <= 0) return false;

    Buf chunks;
    buf_init(&chunks);

    /* VP8X: the canvas and the animation flag. */
    {
        char vp8x[10];
        memset(vp8x, 0, sizeof vp8x);
        vp8x[0] = 0x02;                                   /* ANIMATION_FLAG */
        put24(vp8x + 4, (unsigned int)(canvas_w - 1));
        put24(vp8x + 7, (unsigned int)(canvas_h - 1));
        append_chunk(&chunks, "VP8X", vp8x, sizeof vp8x);
    }

    /* ANIM: the background colour and the repeat count. */
    {
        char anim[6];
        put32(anim, bgcolor);
        anim[4] = (char)(loops & 0xFF);
        anim[5] = (char)((loops >> 8) & 0xFF);
        append_chunk(&chunks, "ANIM", anim, sizeof anim);
    }

    bool ok = true;
    for (int i = 0; i < count && ok; ++i) {
        char* tmp_name = heap_format("webp-frame-%s-%d.webp", name, i);
        ok = tmp_name && encode_picture(tmp_name, frames[i].w, frames[i].h,
                                        frames[i].seed, WEBP_ALPHA_NONE);

        char* bit; size_t bit_len;
        if (ok) ok = image_chunk(tmp_name, &bit, &bit_len);
        free(tmp_name);
        if (!ok) continue;

        /* ANMF: the frame's rectangle - the offsets are stored in units of two
         * pixels (the frame lands at 2 * the stored value), widths and heights
         * are one-based minus one - then the duration and the disposal/blend bits. */
        char anmf[16];
        memset(anmf, 0, sizeof anmf);
        app_assert(frames[i].x % 2 == 0 && frames[i].y % 2 == 0);
        put24(anmf + 0, (unsigned int)(frames[i].x / 2));
        put24(anmf + 3, (unsigned int)(frames[i].y / 2));
        put24(anmf + 6, (unsigned int)(frames[i].w - 1));
        put24(anmf + 9, (unsigned int)(frames[i].h - 1));
        put24(anmf + 12, (unsigned int)frames[i].duration_ms);
        anmf[15] = (char)((frames[i].dispose ? 1u : 0u) | (frames[i].blend ? 2u : 0u));

        size_t payload = 16 + bit_len;
        buf_append(&chunks, "ANMF", 4);
        char size[4]; put32(size, (unsigned int)payload);
        buf_append(&chunks, size, 4);
        buf_append(&chunks, anmf, 16);
        buf_append(&chunks, bit, bit_len);
        free(bit);
    }

    if (ok) {
        Buf file;
        buf_init(&file);
        ok = buf_reserve(&file, 12 + chunks.len);
        if (ok) {
            char head[12];
            memcpy(head, "RIFF", 4);
            put32(head + 4, (unsigned int)(4 + chunks.len));
            memcpy(head + 8, "WEBP", 4);
            buf_append(&file, head, 12);
            buf_append(&file, chunks.data, chunks.len);
            ok = fixture_write_raw(name, file.data, 12 + chunks.len);
        }
        buf_free(&file);
    }
    buf_free(&chunks);
    return ok;
}

bool fixture_write_webp_truncated(const char* name, size_t keep_bytes)
{
    char* path = fixture_path("webp_still.webp");
    size_t len = 0;
    char* data = heap_read_file(path, &len);
    free(path);

    if (!data) return false;
    if (keep_bytes > len) keep_bytes = len;
    bool ok = fixture_write_raw(name, data, keep_bytes);
    free(data);
    return ok;
}

static const WebpFrame webp_spin[] = {
    { 0, 0, 32, 24, 100, 0, 0, 101 },
    { 0, 0, 32, 24, 200, 0, 0, 102 },
    { 0, 0, 32, 24,  50, 0, 0, 103 },
    { 0, 0, 32, 24, 300, 0, 0, 104 },
};
static const WebpFrame webp_canvas[] = {
    { 0,  0, 48, 32, 120, 0, 0, 201 },   /* the whole canvas */
    { 12, 8, 24, 16, 150, 1, 1, 202 },   /* painted over, then cleared */
    { 4,  4, 16, 16, 180, 0, 0, 203 },   /* blended onto the canvas */
};
static const WebpFrame webp_outside[] = {
    { 14, 14, 10, 10, 100, 0, 0, 301 },
};

DEFINE_REQUIRE_FIXTURE(require_fixture_webp_still_webp)
{
    if (!fixture_write_webp_still("webp_still.webp", 40, 30, 11, WEBP_ALPHA_NONE))
        printf("[fixtures] webp_still.webp: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_webp_alpha_webp)
{
    if (!fixture_write_webp_still("webp_alpha.webp", 36, 24, 7, WEBP_ALPHA_VARIED))
        printf("[fixtures] webp_alpha.webp: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_webp_clear_webp)
{
    if (!fixture_write_webp_still("webp_clear.webp", 20, 16, 5, WEBP_ALPHA_CLEAR))
        printf("[fixtures] webp_clear.webp: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_webp_spin_webp)
{
    if (!fixture_write_webp_anim("webp_spin.webp", 32, 24, 0, 0, webp_spin, countof(webp_spin)))
        printf("[fixtures] webp_spin.webp: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_webp_canvas_webp)
{
    if (!fixture_write_webp_anim("webp_canvas.webp", 48, 32, 0x00FFFFFF, 2,
                                 webp_canvas, countof(webp_canvas)))
        printf("[fixtures] webp_canvas.webp: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_webp_outside_webp)
{
    if (!fixture_write_webp_anim("webp_outside.webp", 20, 20, 0, 1,
                                 webp_outside, countof(webp_outside)))
        printf("[fixtures] webp_outside.webp: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_webp_cut_webp)
{
    require_fixture_webp_still_webp();
    if (!fixture_write_webp_truncated("webp_cut.webp", 20))
        printf("[fixtures] webp_cut.webp: %s\n", util_last_error());
}
