#include "../definc.h"

#include "fixtures.h"
#include "fixtures_wbmp.h"

#include <stdio.h>
#include <string.h>

#include "../util.h"

/* --------------------------------------------------------------------------
   fixtures_wbmp.c - WBMP fixtures for the wbmp reader. doc/media-fixtures.md.
   -------------------------------------------------------------------------- */

const WbmpSpec WBMP_PLAIN = { "wbmp_plain.wbmp",      24, 16, 130, 0 };
const WbmpSpec WBMP_ODD   = { "wbmp_odd.wbmp",        13,  7, 131, 0 };
const WbmpSpec WBMP_BIG   = { "wbmp_big.wbmp",      200, 130, 132, 0 };
const WbmpSpec WBMP_EXT   = { "wbmp_ext_header.wbmp", 16,  8, 133, 2 };

static unsigned int wbmp_bit(unsigned int seed, int x, int y)
{
    return fixture_gray_at(seed, x, y) >= 128u ? 1u : 0u;
}

unsigned int fixture_wbmp_bit(const WbmpSpec* spec, int x, int y)
{
    app_assert(spec != NULL);
    return wbmp_bit(spec->seed, x, y);
}

/* One septet number, most significant first; bit 7 set on every septet but the
   last. */
static void put_septets(Buf* b, unsigned int v)
{
    unsigned char s[8];
    int n = 0;
    do {
        s[n++] = (unsigned char)(v & 0x7Fu);
        v >>= 7;
    } while (v);

    for (int i = n - 1; i >= 0; --i) {
        unsigned char septet = s[i];
        if (i > 0) septet |= 0x80u;
        buf_append(b, &septet, 1);
    }
}

/* The extended header: `septets` septets, the value they carry being 129 when
   there is more than one and 0 when there is one. */
static void put_ext_header(Buf* b, int septets)
{
    if (septets <= 1) {
        unsigned char zero = 0;
        buf_append(b, &zero, 1);
        return;
    }
    for (int i = 0; i < septets; ++i) {
        unsigned char s = (unsigned char)(i + 1 == septets ? 0x01 : 0x81);
        buf_append(b, &s, 1);
    }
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

/* A WBMP-shaped file: the type byte, the extended header, the width, the height
   and `rows` bitmap rows (a negative value writes all of them). */
static bool write_wbmp_file(const char* name, int w, int h, int ext_septets,
                            unsigned int seed, int rows, unsigned char type)
{
    Buf b; buf_init(&b);
    buf_append(&b, &type, 1);
    put_ext_header(&b, ext_septets);
    put_septets(&b, (unsigned)w);
    put_septets(&b, (unsigned)h);

    size_t row_bytes = ((size_t)w + 7) / 8;
    unsigned char* row = (unsigned char*)heap_alloc_zero(row_bytes ? row_bytes : 1);
    if (!row) return false;

    int rows_to_write = rows < 0 ? h : rows;
    for (int y = 0; y < rows_to_write; ++y) {
        for (size_t i = 0; i < row_bytes; ++i) row[i] = 0;
        for (int x = 0; x < w; ++x) {
            if (wbmp_bit(seed, x, y))
                row[(size_t)x >> 3] |= (unsigned char)(1u << (7 - (x & 7)));
        }
        buf_append(&b, row, row_bytes);
    }
    free(row);

    return write_buf(name, &b);
}

bool fixture_write_wbmp(const WbmpSpec* spec)
{
    app_assert(spec != NULL);
    return write_wbmp_file(spec->name, spec->w, spec->h, spec->ext_septets,
                           spec->seed, -1, 0);
}

/* The bytes of an already prepared fixture under a new name. */
static bool copy_fixture(const char* name, const char* source)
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
    while ((got = fread(block, 1, sizeof block, f)) > 0)
        buf_append(&b, block, got);
    fclose(f);

    return write_buf(name, &b);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_wbmp_plain_wbmp)
{
    if (!fixture_write_wbmp(&WBMP_PLAIN))
        printf("[fixtures] wbmp_plain.wbmp: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_wbmp_odd_wbmp)
{
    if (!fixture_write_wbmp(&WBMP_ODD))
        printf("[fixtures] wbmp_odd.wbmp: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_wbmp_big_wbmp)
{
    if (!fixture_write_wbmp(&WBMP_BIG))
        printf("[fixtures] wbmp_big.wbmp: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_wbmp_ext_header_wbmp)
{
    if (!fixture_write_wbmp(&WBMP_EXT))
        printf("[fixtures] wbmp_ext_header.wbmp: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_wbmp_header_only_wbmp)
{
    /* A header and no bitmap. */
    if (!write_wbmp_file("wbmp_header_only.wbmp", 4, 4, 0, 134, 0, 0))
        printf("[fixtures] wbmp_header_only.wbmp: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_wbmp_cut_wbmp)
{
    /* A bitmap cut after 7 of its 10 rows. */
    if (!write_wbmp_file("wbmp_cut.wbmp", 20, 10, 0, 135, 7, 0))
        printf("[fixtures] wbmp_cut.wbmp: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_wbmp_zero_width_wbmp)
{
    /* A width of 0: the structural rule refuses it, the .wbmp name does not. */
    if (!write_wbmp_file("wbmp_zero_width.wbmp", 0, 8, 0, 136, 8, 0))
        printf("[fixtures] wbmp_zero_width.wbmp: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_wbmp_zero_width_bin)
{
    if (!write_wbmp_file("wbmp_zero_width.bin", 0, 8, 0, 136, 8, 0))
        printf("[fixtures] wbmp_zero_width.bin: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_wbmp_six_septets_bin)
{
    Buf b; buf_init(&b);
    unsigned char type = 0, ext = 0;
    buf_append(&b, &type, 1);
    buf_append(&b, &ext, 1);
    static const unsigned char six[6] = { 0x81, 0x80, 0x80, 0x80, 0x80, 0x01 };
    buf_append(&b, six, sizeof six);
    put_septets(&b, 8);
    for (int i = 0; i < 8; ++i) {
        unsigned char row = (unsigned char)(i * 37 + 11);
        buf_append(&b, &row, 1);
    }
    if (!write_buf("wbmp_six_septets.bin", &b))
        printf("[fixtures] wbmp_six_septets.bin: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_not_wbmp_wbmp)
{
    /* Bytes that are no WBMP at all, under the .wbmp name. */
    static const unsigned char junk[8] = { 0x41, 0x42, 0x43, 0x44, 0x00, 0x00, 0x01, 0x02 };
    if (!fixture_write_raw("not_wbmp.wbmp", junk, sizeof junk))
        printf("[fixtures] not_wbmp.wbmp: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_wbmp_bad_type_wbmp)
{
    /* A type byte other than 0 over an otherwise well-formed picture. */
    if (!write_wbmp_file("wbmp_bad_type.wbmp", 13, 7, 0, 131, -1, 1))
        printf("[fixtures] wbmp_bad_type.wbmp: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_wbmp_odd_bin)
{
    /* The same picture under a name that says something else. */
    require_fixture_wbmp_odd_wbmp();
    if (!copy_fixture("wbmp_odd.bin", "wbmp_odd.wbmp"))
        printf("[fixtures] wbmp_odd.bin: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_wbmp_as_txt_txt)
{
    require_fixture_wbmp_odd_wbmp();
    if (!copy_fixture("wbmp_as_txt.txt", "wbmp_odd.wbmp"))
        printf("[fixtures] wbmp_as_txt.txt: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_wbmp_as_ico_ico)
{
    require_fixture_wbmp_odd_wbmp();
    if (!copy_fixture("wbmp_as_ico.ico", "wbmp_odd.wbmp"))
        printf("[fixtures] wbmp_as_ico.ico: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_icon_as_wbmp_wbmp)
{
    require_fixture_icon1_ico();
    if (!copy_fixture("icon_as_wbmp.wbmp", "icon1.ico"))
        printf("[fixtures] icon_as_wbmp.wbmp: %s\n", util_last_error());
}
