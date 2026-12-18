#include "../definc.h"
//

#include "fixtures_pcx.h"
#include "fixtures.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../util.h"

/* --------------------------------------------------------------------------
    | bytes | contents                                             |
    |-------|------------------------------------------------------|
    | 0..3  | 0A, version 5, compression 1, bits per plane        |
    | 4..11 | min x, min y, max x, max y                          |
    | 12..15| dpi x, dpi y                                        |
    | 16..63| the 16-colour palette                               |
    | 64    | 0                                                   |
    | 65..67| plane count, bytes of one plane of a scanline       |
    | 68..73| palette mode, source screen x, source screen y      |
    | 74..127| zeros                                              |
    | then  | run-length encoded rows, plane by plane             |
    | then  | 0C + 768 palette bytes, for an 8-bit indexed page   |

   A .dcx prefixes its pages with B1 68 DE 3A and one little-endian offset per
   page, ended by 00 00 00 00.

   An indexed page indexes its palette at fixture_pcx_index; a true colour page
   carries fixture_expected_pixel per pixel, and a fourth plane the alpha from
   fixture_alpha_at. fixture_pcx_pixel is what the assertions read back.
   -------------------------------------------------------------------------- */

#define PCX_HEADER_BYTES 128

static void put16(unsigned char* p, unsigned v)
{
    p[0] = (unsigned char)(v & 0xFFu);
    p[1] = (unsigned char)((v >> 8) & 0xFFu);
}

static void put32(unsigned char* p, unsigned v)
{
    p[0] = (unsigned char)(v & 0xFFu);
    p[1] = (unsigned char)((v >> 8) & 0xFFu);
    p[2] = (unsigned char)((v >> 16) & 0xFFu);
    p[3] = (unsigned char)((v >> 24) & 0xFFu);
}

/* The declared width of one plane of a scanline: bits padded to a whole byte,
   then to an even byte. */
static int pcx_stride(int w, int bits)
{
    int bytes = (w * bits + 7) / 8;
    return (bytes + 1) & ~1;
}

int fixture_pcx_index(int x, int y, int planes, int bits)
{
    int colors = 1 << (planes * bits);
    if (colors > 256) colors = 256;
    return (x * 7 + y * 11) % colors;
}

void fixture_pcx_pixel(unsigned int seed, int x, int y, int planes, int bits, bool flat,
                       int* r, int* g, int* b, int* a)
{
    app_assert(r != NULL);
    app_assert(g != NULL);
    app_assert(b != NULL);
    app_assert(a != NULL);

    if (planes == 3 || (planes == 4 && bits == 8)) {
        fixture_expected_pixel(seed, x, y, r, g, b, a);
        *a = (planes == 4) ? (int)fixture_alpha_at(seed, x, y) : 255;
        return;
    }

    int idx = flat ? 0 : fixture_pcx_index(x, y, planes, bits);
    fixture_expected_pixel(seed, idx, 0, r, g, b, a);
    *a = 255;
}

/* The value the page stores for pixel (x,y) of plane `plane`. */
static int plane_value(unsigned int seed, int x, int y, int planes, int bits,
                       int plane, bool flat)
{
    if (planes == 3 || (planes == 4 && bits == 8)) {
        int r, g, b, a;
        fixture_pcx_pixel(seed, x, y, planes, bits, flat, &r, &g, &b, &a);
        return plane == 0 ? r : (plane == 1 ? g : (plane == 2 ? b : a));
    }

    int idx = flat ? 0 : fixture_pcx_index(x, y, planes, bits);
    if (bits == 1 && planes > 1) return (idx >> plane) & 1;   /* RGBI: one bit per plane */
    return idx;
}

/* The uncompressed plane bytes of scanline `y`, planes one after the other. */
static unsigned char* scanline_bytes(unsigned int seed, const PcxPageSpec* s,
                                     int stride, int y)
{
    size_t bytes = (size_t)s->planes * (size_t)stride;
    unsigned char* row = (unsigned char*)calloc(bytes, 1);
    if (!row) return NULL;

    for (int plane = 0; plane < s->planes; ++plane) {
        for (int x = 0; x < s->w; ++x) {
            int v = plane_value(seed, x, y, s->planes, s->bits, plane, s->flat);

            if (s->bits == 8) {
                row[(size_t)plane * (size_t)stride + (size_t)x] = (unsigned char)v;
            } else {
                size_t bit = (size_t)x * (size_t)s->bits;
                for (int i = 0; i < s->bits; ++i) {
                    if (v & (1 << (s->bits - 1 - i)))
                        row[(size_t)plane * (size_t)stride + (bit + i) / 8] |=
                            (unsigned char)(1u << (7 - ((bit + i) % 8)));
                }
            }
        }
    }
    return row;
}

/* Run-length encoding: a run of three or more, or any value of 0xC0 and above,
   goes out as a length/value pair; a pair carries at most 63 bytes. */
static void rle_encode(Buf* out, const unsigned char* row, size_t n)
{
    size_t i = 0;
    while (i < n) {
        unsigned char v = row[i];
        size_t j = i;
        while (j < n && row[j] == v) ++j;
        size_t run = j - i;

        if (v >= 0xC0u || run >= 3) {
            while (run > 0) {
                size_t take  = run > 63 ? 63 : run;
                unsigned char mark = (unsigned char)(0xC0u | (unsigned char)take);
                buf_append(out, &mark, 1);
                buf_append(out, &v, 1);
                run -= take;
            }
        } else {
            for (size_t t = 0; t < run; ++t) buf_append(out, &v, 1);
        }
        i = j;
    }
}

static void build_header(unsigned char* h, const PcxPageSpec* s, int stride,
                         int planes, int compression)
{
    app_assert(h != NULL);

    memset(h, 0, PCX_HEADER_BYTES);
    h[0] = 0x0A;
    h[1] = 5;
    h[2] = (unsigned char)compression;
    h[3] = (unsigned char)s->bits;

    put16(h + 4,  (unsigned)s->xmin);
    put16(h + 6,  (unsigned)s->ymin);
    put16(h + 8,  (unsigned)(s->xmin + s->w - 1));
    put16(h + 10, (unsigned)(s->ymin + s->h - 1));
    put16(h + 12, 72);
    put16(h + 14, 72);

    for (int i = 0; i < 16; ++i) {
        int r, g, b, a;
        fixture_expected_pixel(s->seed, i, 0, &r, &g, &b, &a);
        h[16 + i * 3] = (unsigned char)r;
        h[17 + i * 3] = (unsigned char)g;
        h[18 + i * 3] = (unsigned char)b;
    }

    h[64] = 0;
    h[65] = (unsigned char)planes;
    put16(h + 66, (unsigned)stride);
    put16(h + 68, 1);
    put16(h + 70, 640);
    put16(h + 72, 480);
}

/* One complete page appended to `out`: header, encoded scanlines, palette. */
static bool page_blob(const PcxPageSpec* s, Buf* out)
{
    app_assert(s != NULL);
    app_assert(out != NULL);

    int stride = s->stride > 0 ? s->stride : pcx_stride(s->w, s->bits);

    unsigned char header[PCX_HEADER_BYTES];
    build_header(header, s, stride, s->planes, 1);
    buf_append(out, header, sizeof header);

    unsigned char* row = scanline_bytes(s->seed, s, stride, 0);
    if (!row) return false;

    for (int y = 0; y < s->h; ++y) {
        if (y) {
            free(row);
            row = scanline_bytes(s->seed, s, stride, y);
            if (!row) return false;
        }
        rle_encode(out, row, (size_t)s->planes * (size_t)stride);
    }
    free(row);
    row = NULL;

    if (s->planes == 1 && s->bits == 8) {
        unsigned char marker = 0x0C;
        buf_append(out, &marker, 1);
        unsigned char pal[768];
        for (int i = 0; i < 256; ++i) {
            int r, g, b, a;
            fixture_expected_pixel(s->seed, i, 0, &r, &g, &b, &a);
            pal[i * 3]     = (unsigned char)r;
            pal[i * 3 + 1] = (unsigned char)g;
            pal[i * 3 + 2] = (unsigned char)b;
        }
        buf_append(out, pal, sizeof pal);
    }
    return true;
}

bool fixture_write_pcx(const char* name, const PcxPageSpec* pages, int count)
{
    app_assert(pages != NULL);
    app_assert(count > 0);

    Buf out;
    buf_init(&out);
    for (int i = 0; i < count; ++i) {
        if (!page_blob(&pages[i], &out)) { buf_free(&out); return false; }
    }

    bool ok = fixture_write_raw(name, out.data, out.len);
    buf_free(&out);
    return ok;
}

bool fixture_write_dcx(const char* name, const PcxPageSpec* pages, int count)
{
    app_assert(pages != NULL);
    app_assert(count > 0);

    Buf body;
    buf_init(&body);
    size_t starts[64];
    if (count > 64) { buf_free(&body); return false; }

    for (int i = 0; i < count; ++i) {
        starts[i] = body.len;
        if (!page_blob(&pages[i], &body)) { buf_free(&body); return false; }
    }

    size_t index_len = 4 + 4 * (size_t)count + 4;

    Buf out;
    buf_init(&out);

    unsigned char magic[4] = { 0xB1, 0x68, 0xDE, 0x3A };
    buf_append(&out, magic, sizeof magic);

    for (int i = 0; i < count; ++i) {
        unsigned char off[4];
        put32(off, (unsigned)(index_len + starts[i]));
        buf_append(&out, off, sizeof off);
    }
    static const unsigned char end[4] = { 0, 0, 0, 0 };
    buf_append(&out, end, sizeof end);

    buf_append(&out, body.data, body.len);
    buf_free(&body);

    bool ok = fixture_write_raw(name, out.data, out.len);
    buf_free(&out);
    return ok;
}

/* A header alone, with the given fields overridden: the file ends at byte 128. */
bool fixture_write_pcx_header(const char* name, const PcxPageSpec* page,
                              int planes_override, int comp_override, int stride_override)
{
    app_assert(page != NULL);

    int stride = stride_override >= 0 ? stride_override
                                      : pcx_stride(page->w, page->bits);
    int planes = planes_override >= 0 ? planes_override : page->planes;
    int comp   = comp_override >= 0 ? comp_override : 1;

    unsigned char header[PCX_HEADER_BYTES];
    build_header(header, page, stride, planes, comp);
    return fixture_write_raw(name, header, sizeof header);
}

/* A DCX whose index holds an offset past the end of the file. */
bool fixture_write_dcx_bad_index(const char* name, const PcxPageSpec* page)
{
    app_assert(page != NULL);

    Buf body;
    buf_init(&body);
    if (!page_blob(page, &body)) { buf_free(&body); return false; }

    Buf out;
    buf_init(&out);

    unsigned char magic[4] = { 0xB1, 0x68, 0xDE, 0x3A };
    buf_append(&out, magic, sizeof magic);

    unsigned char off[4];
    put32(off, 0xFFFFFFF0u);
    buf_append(&out, off, sizeof off);

    static const unsigned char end[4] = { 0, 0, 0, 0 };
    buf_append(&out, end, sizeof end);
    buf_append(&out, body.data, body.len);
    buf_free(&body);

    bool ok = fixture_write_raw(name, out.data, out.len);
    buf_free(&out);
    return ok;
}

static const PcxPageSpec pcx_indexed =  { 40, 30, 1, 8, 3, 2, 12, false, 0 };
static const PcxPageSpec pcx_ega     =  { 16, 12, 1, 4, 0, 0, 13, false, 0 };
static const PcxPageSpec pcx_mono    =  { 22,  6, 1, 1, 0, 0, 14, false, 0 };
static const PcxPageSpec pcx_rgb     =  { 24, 18, 3, 8, 0, 0, 15, false, 0 };
static const PcxPageSpec pcx_rgba    =  { 12, 10, 4, 8, 0, 0, 16, false, 0 };
static const PcxPageSpec pcx_rgi     =  { 10,  8, 4, 1, 0, 0, 17, false, 0 };
static const PcxPageSpec pcx_flat    =  { 200, 4, 1, 8, 0, 0, 18, true,  0 };

static const PcxPageSpec pcx_two_pages[] = {
    { 10, 10, 1, 8, 0, 0, 111, false, 0 },
    { 10, 10, 1, 8, 0, 0, 112, false, 0 },
};

static const PcxPageSpec pcx_dcx_pages[] = {
    { 20, 16, 1, 8, 0, 0, 101, false, 0 },
    { 12, 12, 1, 4, 1, 1, 102, false, 0 },
    {  8,  8, 3, 8, 0, 0, 103, false, 0 },
};

DEFINE_REQUIRE_FIXTURE(require_fixture_pcx_256_pcx)
{
    fixture_write_pcx("pcx_256.pcx", &pcx_indexed, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_pcx_ega_pcx)
{
    fixture_write_pcx("pcx_ega.pcx", &pcx_ega, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_pcx_mono_pcx)
{
    fixture_write_pcx("pcx_mono.pcx", &pcx_mono, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_pcx_rgb_pcx)
{
    fixture_write_pcx("pcx_rgb.pcx", &pcx_rgb, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_pcx_rgba_pcx)
{
    fixture_write_pcx("pcx_rgba.pcx", &pcx_rgba, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_pcx_rgi_pcx)
{
    fixture_write_pcx("pcx_rgi.pcx", &pcx_rgi, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_pcx_runs_pcx)
{
    fixture_write_pcx("pcx_runs.pcx", &pcx_flat, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_pcx_two_pcx)
{
    fixture_write_pcx("pcx_two.pcx", pcx_two_pages, 2);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_pcx_pages_dcx)
{
    fixture_write_dcx("pcx_pages.dcx", pcx_dcx_pages, 3);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_pcx_as_txt_txt)
{
    fixture_write_pcx("pcx_as_txt.txt", &pcx_indexed, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_pcx_planes_pcx)
{
    /* A header the type probe cannot confirm: the extension decides, and the
       decoder reports why the page is unreadable. */
    fixture_write_pcx_header("pcx_planes.pcx", &pcx_rgb, 5, 1, -1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_pcx_no_rle_pcx)
{
    fixture_write_pcx_header("pcx_no_rle.pcx", &pcx_rgb, 3, 0, -1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_pcx_stride_pcx)
{
    fixture_write_pcx_header("pcx_stride.pcx", &pcx_rgb, 1, 1, 10);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_pcx_index_dcx)
{
    fixture_write_dcx_bad_index("pcx_index.dcx", &pcx_rgb);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_pcx_cut_pcx)
{
    /* A PCX page cut in the middle of its scanline data. */
    Buf whole;
    buf_init(&whole);
    page_blob(&pcx_rgb, &whole);
    size_t cut = PCX_HEADER_BYTES + 7;
    fixture_write_raw("pcx_cut.pcx", whole.data, cut);
    buf_free(&whole);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_not_pcx_pcx)
{
    /* Bytes no PCX rule matches, carrying a PCX extension. */
    static const unsigned char junk[16] = {
        0x40, 0x41, 0x42, 0x43, 0x00, 0x01, 0x02, 0x03,
        0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B
    };
    fixture_write_raw("not_pcx.pcx", junk, sizeof junk);
}
