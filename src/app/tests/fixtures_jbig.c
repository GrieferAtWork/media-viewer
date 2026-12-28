#include "../definc.h"
//

#include "fixtures_jbig.h"
#include "fixtures.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* libjbig.lib is linked statically, so its prototypes must stay plain. */
#ifndef _LIB
#define _LIB
#endif
#include "../../external/libjbig/include/jbig.h"

#include "../util.h"
#include "../test_context.h"

/* --------------------------------------------------------------------------
 * libjbig's encoder writes every fixture. A pixel's value is
 * fixture_jbig_value(seed, x, y, planes), held most significant bit first
 * across the bit planes; layers, l0, order and options are the encoder
 * settings of each file. doc/decoders/jbig.md.
 * -------------------------------------------------------------------------- */

static void jbig_sink_out(unsigned char* start, size_t len, void* file)
{
    Buf* b = (Buf*)file;
    buf_append(b, start, len);
}

int fixture_jbig_value(unsigned int seed, int x, int y, int planes)
{
    app_assert(planes >= 1 && planes <= 8);
    return (int)((x * 7 + y * 11 + seed) & ((1u << planes) - 1u));
}

int fixture_jbig_luma(unsigned int seed, int x, int y, int planes)
{
    int v = fixture_jbig_value(seed, x, y, planes);
    if (planes == 1) return v ? 0 : 255;   /* a set plane bit is ink */
    return v * 255 / ((1 << planes) - 1);
}

bool fixture_write_jbig(const char* name, const JbigSpec* spec)
{
    app_assert(name != NULL);
    app_assert(spec != NULL);
    app_assert(spec->w > 0 && spec->h > 0);
    app_assert(spec->planes >= 1 && spec->planes <= 8);

    size_t line = (size_t)((spec->w + 7) / 8);
    unsigned char* plane[8];
    for (int p = 0; p < spec->planes; ++p) {
        plane[p] = (unsigned char*)calloc(line * (size_t)spec->h, 1);
        if (!plane[p]) {
            for (int q = 0; q < p; ++q) free(plane[q]);
            return false;
        }
    }

    for (int y = 0; y < spec->h; ++y) {
        for (int x = 0; x < spec->w; ++x) {
            int v = fixture_jbig_value(spec->seed, x, y, spec->planes);
            for (int p = 0; p < spec->planes; ++p) {
                if (v & (1 << (spec->planes - 1 - p)))
                    plane[p][(size_t)y * line + ((size_t)x >> 3)] |=
                        (unsigned char)(1 << (7 - (x & 7)));
            }
        }
    }

    Buf out; buf_init(&out);
    struct jbg_enc_state enc;
    jbg_enc_init(&enc, (unsigned long)spec->w, (unsigned long)spec->h,
                 spec->planes, plane, jbig_sink_out, &out);
    if (spec->layers > 0) jbg_enc_layers(&enc, spec->layers);
    jbg_enc_options(&enc, spec->order, spec->options,
                    (unsigned long)spec->l0, 8, 0);
    jbg_enc_out(&enc);
    jbg_enc_free(&enc);

    for (int p = 0; p < spec->planes; ++p) free(plane[p]);

    bool ok = out.len > 0 && fixture_write_raw(name, out.data, out.len);
    buf_free(&out);
    return ok;
}

static const JbigSpec jbg_specs[] = {
    { 24, 18, 1, 0, 0, JBG_ILEAVE | JBG_SMID, JBG_TPBON | JBG_TPDON | JBG_DPON, 30 },
    { 13,  9, 1, 0, 0, JBG_ILEAVE | JBG_SMID, JBG_TPBON | JBG_TPDON | JBG_DPON, 31 },
    { 16, 12, 4, 0, 0, JBG_ILEAVE | JBG_SMID, JBG_TPBON | JBG_TPDON | JBG_DPON, 32 },
    {  8,  8, 8, 0, 0, JBG_ILEAVE | JBG_SMID, JBG_TPBON | JBG_TPDON | JBG_DPON, 33 },
    { 32, 24, 1, 2, 0, JBG_ILEAVE | JBG_SMID, JBG_TPBON | JBG_TPDON | JBG_DPON, 34 },
    { 20, 16, 1, 0, 2, JBG_ILEAVE | JBG_SMID, JBG_TPBON | JBG_TPDON | JBG_DPON, 35 },
    { 12, 10, 1, 0, 0, 0, 0, 36 },
};

DEFINE_REQUIRE_FIXTURE(require_fixture_jbg_mono_jbg)
{
    fixture_write_jbig("jbg_mono.jbg", &jbg_specs[0]);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jbg_wide_jbg)
{
    fixture_write_jbig("jbg_wide.jbg", &jbg_specs[1]);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jbg_gray_jbg)
{
    fixture_write_jbig("jbg_gray.jbg", &jbg_specs[2]);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jbg_gray8_jbg)
{
    fixture_write_jbig("jbg_gray8.jbg", &jbg_specs[3]);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jbg_layers_jbg)
{
    fixture_write_jbig("jbg_layers.jbg", &jbg_specs[4]);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jbg_stripes_jbg)
{
    fixture_write_jbig("jbg_stripes.jbg", &jbg_specs[5]);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jbg_plain_jbg)
{
    fixture_write_jbig("jbg_plain.jbg", &jbg_specs[6]);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jbg_as_txt_txt)
{
    /* The same bytes under a text name. */
    require_fixture_jbg_mono_jbg();

    unsigned char head[2048];
    char* path = fixture_path("jbg_mono.jbg");
    FILE* f = file_open_read(app_config(test_app()), path);
    if (f) {
        size_t n = fread(head, 1, sizeof head, f);
        fclose(f);
        fixture_write_raw("jbg_as_txt.txt", head, n);
    }
    free(path);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_jbg_cut_jbg)
{
    /* A cut-off copy of the mono file. */
    require_fixture_jbg_mono_jbg();

    unsigned char head[2048];
    char* path = fixture_path("jbg_mono.jbg");
    FILE* f = file_open_read(app_config(test_app()), path);
    if (f) {
        size_t n = fread(head, 1, sizeof head, f);
        fclose(f);
        if (n > 40) fixture_write_raw("jbg_cut.jbg", head, n - 40);
    }
    free(path);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_not_jbig_jbg)
{
    /* Bytes no BIH rule matches, carrying a JBIG extension. */
    static const unsigned char junk[16] = {
        0x40, 0x41, 0x42, 0x43, 0x00, 0x01, 0x02, 0x03,
        0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B
    };
    fixture_write_raw("not_jbig.jbg", junk, sizeof junk);
}
