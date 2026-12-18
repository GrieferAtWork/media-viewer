#include "../definc.h"

#include "fixtures.h"
#include "fixtures_ff.h"

#include <stdio.h>
#include <string.h>

#include "../util.h"

/* --------------------------------------------------------------------------
   fixtures_ff.c - farbfeld fixtures for the farbfeld reader. doc/media-fixtures.md.
   -------------------------------------------------------------------------- */

const FfSpec FF_RGB   = { "ff_rgb.ff",   40, 30, 80, false, false };
const FfSpec FF_ALPHA = { "ff_alpha.ff", 20, 16, 81, true,  false };
const FfSpec FF_16BIT = { "ff_16bit.ff", 8,  8,  82, false, true  };

unsigned int fixture_ff_sample(const FfSpec* spec, int x, int y, int channel)
{
    app_assert(spec != NULL);

    if (spec->raw16)
        return (unsigned)(x * 1000 + y * 333 + channel * 111 + spec->seed * 7) & 0xFFFF;

    int r, g, b, a;
    fixture_expected_pixel(spec->seed, x, y, &r, &g, &b, &a);
    if (channel == 3 && spec->alpha) a = (int)fixture_alpha_at(spec->seed, x, y);

    unsigned int v;
    switch (channel) {
        case 0:   v = (unsigned)r; break;
        case 1:   v = (unsigned)g; break;
        case 2:   v = (unsigned)b; break;
        default:  v = (unsigned)a; break;
    }
    return v * 257u;
}

void fixture_ff_pixel(const FfSpec* spec, int x, int y,
                      int* r, int* g, int* b, int* a)
{
    *r = (int)(fixture_ff_sample(spec, x, y, 0) / 257u);
    *g = (int)(fixture_ff_sample(spec, x, y, 1) / 257u);
    *b = (int)(fixture_ff_sample(spec, x, y, 2) / 257u);
    *a = (int)(fixture_ff_sample(spec, x, y, 3) / 257u);
}

static void put_be32(Buf* b, unsigned int v)
{
    unsigned char s[4] = { (unsigned char)((v >> 24) & 0xFF),
                           (unsigned char)((v >> 16) & 0xFF),
                           (unsigned char)((v >> 8)  & 0xFF),
                           (unsigned char)(v & 0xFF) };
    buf_append(b, s, sizeof s);
}

static bool write_buf(const char* name, Buf* b)
{
    size_t n = b->len;
    char* bytes = buf_take(b);
    if (!bytes) {
        util_set_error("out of memory for %s", name);
        return false;
    }
    bool ok = fixture_write_raw(name, bytes, n);
    free(bytes);
    return ok;
}

bool fixture_write_ff(const FfSpec* spec)
{
    app_assert(spec != NULL);
    if (spec->w <= 0 || spec->h <= 0) return false;

    Buf b; buf_init(&b);
    buf_append(&b, "farbfeld", 8);
    put_be32(&b, (unsigned)spec->w);
    put_be32(&b, (unsigned)spec->h);

    for (int y = 0; y < spec->h; ++y) {
        for (int x = 0; x < spec->w; ++x) {
            for (int ch = 0; ch < 4; ++ch) {
                unsigned int v = fixture_ff_sample(spec, x, y, ch);
                unsigned char s[2] = { (unsigned char)((v >> 8) & 0xFF),
                                       (unsigned char)(v & 0xFF) };
                buf_append(&b, s, sizeof s);
            }
        }
    }
    return write_buf(spec->name, &b);
}

/* The magic and dimensions, with `pixels` bytes of pixel data after them. */
static bool write_header_only(const char* name, int w, int h, size_t pixels)
{
    Buf b; buf_init(&b);
    buf_append(&b, "farbfeld", 8);
    put_be32(&b, (unsigned)w);
    put_be32(&b, (unsigned)h);

    for (size_t i = 0; i < pixels; ++i) {
        unsigned char s = (unsigned char)(i * 37 + 11);
        buf_append(&b, &s, 1);
    }
    return write_buf(name, &b);
}

/* The first `keep` bytes of a prepared fixture under `name`; keep 0 copies the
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

    return write_buf(name, &b);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_ff_rgb_ff)
{
    if (!fixture_write_ff(&FF_RGB))
        printf("[fixtures] ff_rgb.ff: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_ff_alpha_ff)
{
    if (!fixture_write_ff(&FF_ALPHA))
        printf("[fixtures] ff_alpha.ff: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_ff_16bit_ff)
{
    if (!fixture_write_ff(&FF_16BIT))
        printf("[fixtures] ff_16bit.ff: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_ff_header_only_ff)
{
    /* A header and no pixel data. */
    if (!write_header_only("ff_header_only.ff", 4, 4, 0))
        printf("[fixtures] ff_header_only.ff: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_ff_zero_size_ff)
{
    /* A header declaring a width of 0. */
    if (!write_header_only("ff_zero_size.ff", 0, 4, 16))
        printf("[fixtures] ff_zero_size.ff: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_ff_cut_ff)
{
    /* A picture whose last row is cut in the middle. */
    require_fixture_ff_rgb_ff();
    if (!write_prefix("ff_cut.ff", FF_RGB.name, 16 + 29 * 40 * 8 + 20))
        printf("[fixtures] ff_cut.ff: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_not_ff_ff)
{
    /* Bytes that name a farbfeld file by extension and are none. */
    static const unsigned char junk[16] = {
        0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
        0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF
    };
    if (!fixture_write_raw("not_ff.ff", junk, sizeof junk))
        printf("[fixtures] not_ff.ff: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_ff_as_txt_txt)
{
    /* A farbfeld picture under a text extension: the header decides. */
    require_fixture_ff_rgb_ff();
    if (!write_prefix("ff_as_txt.txt", FF_RGB.name, 0))
        printf("[fixtures] ff_as_txt.txt: %s\n", util_last_error());
}
