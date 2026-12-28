#include "../definc.h"
//

#include "fixtures_lerc.h"
#include "fixtures.h"

#include <stdio.h>
#include <stdlib.h>

/* liblerc.lib is linked statically, so Lerc_c_api.h's prototypes stay plain. */
#ifndef LERC_STATIC
#define LERC_STATIC
#endif
#include "../../external/liblerc/include/Lerc_c_api.h"

#include "../util.h"
#include "../test_context.h"

/* --------------------------------------------------------------------------
 * liblerc's encoder writes every Lerc 2.x fixture; the Lerc 1.0 blob is a
 * byte-for-byte copy of the sample shipped with the library. doc/decoders/lerc.md.
 * -------------------------------------------------------------------------- */

double fixture_lerc_value(const LercSpec* spec, int x, int y, int component)
{
    app_assert(spec != NULL);

    if (spec->dtype == 6) {
        int n = (spec->axis == 2) ? spec->h - 1 : spec->w - 1;
        int i = (spec->axis == 2) ? y : x;
        if (n <= 0) n = 1;
        return spec->min + spec->span * (double)i / (double)n;
    }

    pixel_bgra px = fixture_expected_pixel(spec->seed, x, y);
    int r = pixel_bgra_getr(px), g = pixel_bgra_getg(px), b = pixel_bgra_getb(px);

    if (component == 0)
        return (spec->depth * spec->bands == 1)
             ? (double)((r * 299 + g * 587 + b * 114) / 1000)
             : (double)r;
    if (component == 1) return (double)g;
    if (component == 2) return (double)b;
    return (double)fixture_alpha_at(spec->seed, x, y);
}

static size_t lerc_elem_size(int dtype)
{
    return (dtype == 1) ? 1 : sizeof(float);
}

bool fixture_write_lerc(const char* name, const LercSpec* spec)
{
    app_assert(name != NULL);
    app_assert(spec != NULL);
    app_assert(spec->w > 0 && spec->h > 0);
    app_assert(spec->depth >= 1 && spec->bands >= 1);
    app_assert(spec->dtype == 1 || spec->dtype == 6);

    int    values = spec->depth * spec->bands;
    size_t pixels = (size_t)spec->w * (size_t)spec->h;
    size_t elem   = lerc_elem_size(spec->dtype);

    unsigned char* raw   = (unsigned char*)calloc(pixels * (size_t)values * elem, 1);
    unsigned char* valid = spec->mask_mod ? (unsigned char*)calloc(pixels, 1) : NULL;
    if (!raw || (spec->mask_mod && !valid)) {
        free(raw);
        free(valid);
        return false;
    }

    for (int y = 0; y < spec->h; ++y) {
        for (int x = 0; x < spec->w; ++x) {
            size_t px = (size_t)y * (size_t)spec->w + (size_t)x;
            for (int k = 0; k < values; ++k) {
                int band = (spec->bands > 1) ? k : 0;
                int comp = (spec->bands > 1) ? 0 : k;
                size_t off = ((size_t)band * pixels + px) * (size_t)spec->depth + (size_t)comp;
                double v = fixture_lerc_value(spec, x, y, k);
                if (spec->dtype == 1) raw[off] = (unsigned char)v;
                else *(float*)(raw + off * elem) = (float)v;
            }
            if (valid) valid[px] = ((x + y) % spec->mask_mod) == 0 ? 0 : 1;
        }
    }

    unsigned int cap     = (unsigned int)(pixels * (size_t)values * elem + 4096);
    unsigned char* out   = (unsigned char*)malloc(cap);
    unsigned int   written = 0;
    int            masks   = spec->mask_mod ? 1 : 0;

    lerc_status st = (spec->version > 0)
                   ? lerc_encodeForVersion(raw, spec->version, (unsigned int)spec->dtype,
                                          spec->depth, spec->w, spec->h, spec->bands,
                                          masks, valid, 0.0, out, cap, &written)
                   : lerc_encode(raw, (unsigned int)spec->dtype,
                                 spec->depth, spec->w, spec->h, spec->bands,
                                 masks, valid, 0.0, out, cap, &written);

    bool ok = (st == 0) && written > 0 && fixture_write_raw(name, out, written);

    free(raw);
    free(valid);
    free(out);
    return ok;
}

/* The Lerc 1.0 sample that comes with liblerc, copied into the fixture set. */
bool fixture_copy_lerc1(const char* name, size_t keep)
{
    app_assert(name != NULL);

    char* module = heap_module_dir();
    char* root   = heap_parent_dir(module);      /* the exe sits in <root>\out */
    char* src    = heap_join_path(root, "src\\external\\liblerc\\src\\testData\\world.lerc1");

    FILE* f = file_open_read(app_config(test_app()), src);
    bool  ok = false;
    if (f) {
        Buf data;
        buf_init(&data);
        unsigned char block[8192];
        size_t got, total = 0;
        while ((got = fread(block, 1, sizeof block, f)) > 0) {
            if (keep && total >= keep) break;
            size_t take = keep ? (got > keep - total ? keep - total : got) : got;
            if (!buf_reserve(&data, total + take)) break;
            buf_append(&data, block, take);
            total += take;
        }
        fclose(f);
        ok = total > 0 && fixture_write_raw(name, data.data, total);
        buf_free(&data);
    }

    free(src);
    free(root);
    free(module);
    return ok;
}

static const LercSpec lerc_specs[] = {
    /* w,  h, depth, bands, dtype, version, mask, min, span, axis, seed */
    { 24, 18, 3, 1, 1, 0, 0, 0.0,   0.0, 0, 40 },   /* interleaved RGB */
    { 16, 12, 1, 1, 1, 0, 0, 0.0,   0.0, 0, 41 },   /* 8-bit gray */
    { 20, 16, 1, 3, 1, 0, 0, 0.0,   0.0, 0, 42 },   /* planar RGB */
    { 14, 10, 4, 1, 1, 0, 0, 0.0,   0.0, 0, 43 },   /* RGBA */
    { 18, 14, 1, 1, 1, 0, 3, 0.0,   0.0, 0, 44 },   /* gray with a mask */
    { 12, 10, 1, 1, 6, 0, 0, 0.0, 255.0, 1, 45 },   /* float ramp over x */
    { 10, 11, 1, 1, 1, 4, 0, 0.0,   0.0, 0, 46 },   /* gray encoded by codec v2.4 */
};

DEFINE_REQUIRE_FIXTURE(require_fixture_lerc_rgb_lerc2)
{
    fixture_write_lerc("lerc_rgb.lerc2", &lerc_specs[0]);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_lerc_gray_lerc2)
{
    fixture_write_lerc("lerc_gray.lerc2", &lerc_specs[1]);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_lerc_planar_lerc2)
{
    fixture_write_lerc("lerc_planar.lerc2", &lerc_specs[2]);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_lerc_rgba_lerc2)
{
    fixture_write_lerc("lerc_rgba.lerc2", &lerc_specs[3]);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_lerc_masked_lerc2)
{
    fixture_write_lerc("lerc_masked.lerc2", &lerc_specs[4]);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_lerc_float_lerc2)
{
    fixture_write_lerc("lerc_float.lerc2", &lerc_specs[5]);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_lerc_old_lerc2)
{
    fixture_write_lerc("lerc_old.lerc2", &lerc_specs[6]);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_lerc1_world_lerc1)
{
    /* The Lerc 1.0 blob shipped with liblerc. */
    fixture_copy_lerc1("lerc1_world.lerc1", 0);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_lerc1_cut_lerc1)
{
    /* The same blob cut short to its header bytes only. */
    fixture_copy_lerc1("lerc1_cut.lerc1", 26);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_lerc_as_txt_txt)
{
    /* The same bytes under a text name. */
    require_fixture_lerc_gray_lerc2();

    unsigned char head[4096];
    char* path = fixture_path("lerc_gray.lerc2");
    FILE* f = file_open_read(app_config(test_app()), path);
    if (f) {
        size_t n = fread(head, 1, sizeof head, f);
        fclose(f);
        fixture_write_raw("lerc_as_txt.txt", head, n);
    }
    free(path);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_lerc_cut_lerc2)
{
    require_fixture_lerc_gray_lerc2();

    unsigned char head[4096];
    char* path = fixture_path("lerc_gray.lerc2");
    FILE* f = file_open_read(app_config(test_app()), path);
    if (f) {
        size_t n = fread(head, 1, sizeof head, f);
        fclose(f);
        if (n > 20) fixture_write_raw("lerc_cut.lerc2", head, 20);
    }
    free(path);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_not_lerc_lerc2)
{
    /* Bytes no blob key matches. */
    static const unsigned char junk[16] = {
        0x4C, 0x65, 0x72, 0x63, 0x33, 0x20, 0x01, 0x02,
        0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A
    };
    fixture_write_raw("not_lerc.lerc2", junk, sizeof junk);
}
