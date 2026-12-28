#include "../definc.h"
//

#include "fixtures_tiff.h"
#include "fixtures.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../external/libtiff/include/tiffio.h"

#include "../util.h"
#include "../test_context.h"

/* --------------------------------------------------------------------------
 * | page                | stored as                                  |
 * |-------------------|----------------------------------------------|
 * | 8-bit palette      | one index per pixel, Colormap of 256 RGB    |
 * |                    | triples; the index is fixture_tiff_index     |
 * | 1-bit bilevel      | 0 = black, 1 = white, MSB first              |
 * | 8-bit gray         | the luminance of the seeded colour           |
 * | 8-bit RGB/RGBA     | fixture_expected_pixel; RGBA carries         |
 * |                    | associated (pre-multiplied) alpha from       |
 * |                    | fixture_alpha_at                             |

 * A page is written with TIFFWriteScanline row by row, or - when it has a tile
 * size - tile by tile. fixture_tiff_pixel is what the assertions read back.
 * -------------------------------------------------------------------------- */

/* libtiff's RGBA reader passes associated alpha through unchanged. */
static int assoc_channel(int v, int a)
{
    return (v * a + 127) / 255;
}

int fixture_tiff_index(int x, int y)
{
    return (x * 7 + y * 11) % 256;
}

pixel_bgra fixture_tiff_pixel(unsigned int seed, int x, int y, int samples, int bits,
                              bool palette, bool alpha)
{
    pixel_bgra px;

    if (palette) {
        px = fixture_expected_pixel(seed, fixture_tiff_index(x, y), 0);
        return alpha ? pixel_bgra_witha(px, (int)fixture_alpha_at(seed, x, y)) : px;
    }
    if (bits == 1) {
        int v = ((x + y) & 1) ? 255 : 0;
        return pixel_bgra_of(v, v, v, 255);
    }
    if (samples == 1) {
        int v = (int)fixture_gray_at(seed, x, y);
        return pixel_bgra_of(v, v, v, 255);
    }

    px = fixture_expected_pixel(seed, x, y);
    if (!alpha) return px;

    int a = (int)fixture_alpha_at(seed, x, y);
    return pixel_bgra_of(assoc_channel(pixel_bgra_getb(px), a),
                         assoc_channel(pixel_bgra_getg(px), a),
                         assoc_channel(pixel_bgra_getr(px), a),
                         a);
}

/* The samples stored for pixel (x,y) of a page. */
static void pixel_samples(const TiffPageSpec* s, int x, int y, int* v)
{
    if (s->palette)   { v[0] = fixture_tiff_index(x, y); return; }
    if (s->bits == 1) { v[0] = (x + y) & 1; return; }
    if (s->samples == 1) { v[0] = (int)fixture_gray_at(s->seed, x, y); return; }

    pixel_bgra px = fixture_expected_pixel(s->seed, x, y);

    if (s->samples == 4 && s->alpha) {
        int a = (int)fixture_alpha_at(s->seed, x, y);
        v[0] = assoc_channel(pixel_bgra_getr(px), a);
        v[1] = assoc_channel(pixel_bgra_getg(px), a);
        v[2] = assoc_channel(pixel_bgra_getb(px), a);
        v[3] = a;
        return;
    }
    v[0] = pixel_bgra_getr(px); v[1] = pixel_bgra_getg(px); v[2] = pixel_bgra_getb(px);
    if (s->samples == 4) v[3] = 255;
}

static bool tiff_set_fields(TIFF* tif, const TiffPageSpec* s)
{
    /* A tiled page still declares its whole size; the tiles only say how the
     * pixels are stored. */
    TIFFSetField(tif, TIFFTAG_IMAGEWIDTH,  (uint32_t)s->w);
    TIFFSetField(tif, TIFFTAG_IMAGELENGTH, (uint32_t)s->h);
    if (s->tile_w > 0) {
        TIFFSetField(tif, TIFFTAG_TILEWIDTH,  (uint32_t)s->tile_w);
        TIFFSetField(tif, TIFFTAG_TILELENGTH, (uint32_t)s->tile_h);
    } else if (s->rows_per_strip > 0) {
        TIFFSetField(tif, TIFFTAG_ROWSPERSTRIP, (uint32_t)s->rows_per_strip);
    }

    TIFFSetField(tif, TIFFTAG_BITSPERSAMPLE,   (uint16_t)s->bits);
    TIFFSetField(tif, TIFFTAG_SAMPLESPERPIXEL, (uint16_t)s->samples);
    TIFFSetField(tif, TIFFTAG_COMPRESSION,     (uint16_t)s->compression);
    TIFFSetField(tif, TIFFTAG_ORIENTATION,     ORIENTATION_TOPLEFT);

    if (s->palette) {
        uint16_t cr[256], cg[256], cb[256];
        for (int i = 0; i < 256; ++i) {
            pixel_bgra want = fixture_expected_pixel(s->seed, i, 0);
            cr[i] = pixel_bgra_getr(want); cg[i] = pixel_bgra_getg(want); cb[i] = pixel_bgra_getb(want);
        }
        TIFFSetField(tif, TIFFTAG_PHOTOMETRIC, PHOTOMETRIC_PALETTE);
        TIFFSetField(tif, TIFFTAG_COLORMAP, cr, cg, cb);
    } else if (s->samples == 1) {
        TIFFSetField(tif, TIFFTAG_PHOTOMETRIC, PHOTOMETRIC_MINISBLACK);
    } else {
        TIFFSetField(tif, TIFFTAG_PHOTOMETRIC, PHOTOMETRIC_RGB);
        if (s->samples == 4) {
            uint16_t extra[1] = { EXTRASAMPLE_ASSOCALPHA };
            TIFFSetField(tif, TIFFTAG_EXTRASAMPLES, (uint16_t)1, extra);
        }
    }
    return true;
}

static bool tiff_write_strips(TIFF* tif, const TiffPageSpec* s)
{
    size_t row_bytes = (size_t)((s->w * s->bits * s->samples + 7) / 8);
    unsigned char* row = (unsigned char*)malloc(row_bytes ? row_bytes : 1);
    if (!row) return false;

    bool ok = true;
    for (int y = 0; y < s->h && ok; ++y) {
        memset(row, 0, row_bytes);
        int bit = 0, byte = 0;
        for (int x = 0; x < s->w; ++x) {
            int v[4];
            pixel_samples(s, x, y, v);
            if (s->bits == 1) {
                if (v[0]) row[byte] |= (unsigned char)(1 << (7 - bit));
                if (++bit == 8) { bit = 0; ++byte; }
            } else {
                for (int c = 0; c < s->samples; ++c)
                    row[(size_t)x * (size_t)s->samples + (size_t)c] = (unsigned char)v[c];
            }
        }
        if (TIFFWriteScanline(tif, row, (uint32_t)y, 0) < 0) ok = false;
    }

    free(row);
    return ok;
}

static bool tiff_write_tiles(TIFF* tif, const TiffPageSpec* s)
{
    size_t tile_bytes = (size_t)((s->tile_w * s->tile_h * s->bits * s->samples + 7) / 8);
    unsigned char* tile = (unsigned char*)malloc(tile_bytes ? tile_bytes : 1);
    if (!tile) return false;

    int across = (s->w + s->tile_w - 1) / s->tile_w;

    bool ok = true;
    for (int ty = 0; ty < s->h && ok; ty += s->tile_h) {
        for (int tx = 0; tx < s->w; tx += s->tile_w) {
            memset(tile, 0, tile_bytes);
            for (int yy = 0; yy < s->tile_h; ++yy) {
                int sy = ty + yy;
                if (sy >= s->h) break;
                int bit = 0, byte = 0;
                for (int xx = 0; xx < s->tile_w; ++xx) {
                    int sx = tx + xx;
                    if (sx >= s->w) break;
                    int v[4];
                    pixel_samples(s, sx, sy, v);
                    if (s->bits == 1) {
                        if (v[0]) tile[byte] |= (unsigned char)(1 << (7 - bit));
                        if (++bit == 8) { bit = 0; ++byte; }
                    } else {
                        for (int c = 0; c < s->samples; ++c)
                            tile[(size_t)yy * (size_t)s->tile_w * (size_t)s->samples
                                 + (size_t)xx * (size_t)s->samples + (size_t)c] = (unsigned char)v[c];
                    }
                }
            }
            if (TIFFWriteEncodedTile(tif, (uint32_t)((ty / s->tile_h) * across + tx / s->tile_w),
                                    tile, (tmsize_t)tile_bytes) < 0) { ok = false; break; }
        }
    }

    free(tile);
    return ok;
}

/* JBIG has no scanline encoder in libtiff: the picture goes out as one strip
 * holding the whole BIE. */
static bool tiff_write_jbig_strip(TIFF* tif, const TiffPageSpec* s)
{
    size_t row_bytes = (size_t)((s->w + 7) / 8);
    size_t strip_bytes = row_bytes * (size_t)s->h;
    unsigned char* strip = (unsigned char*)malloc(strip_bytes ? strip_bytes : 1);
    if (!strip) return false;

    memset(strip, 0, strip_bytes);
    for (int y = 0; y < s->h; ++y) {
        int bit = 0, byte = 0;
        for (int x = 0; x < s->w; ++x) {
            int v[4];
            pixel_samples(s, x, y, v);
            if (v[0]) strip[(size_t)y * row_bytes + (size_t)byte] |= (unsigned char)(1 << (7 - bit));
            if (++bit == 8) { bit = 0; ++byte; }
        }
    }

    bool ok = TIFFWriteEncodedStrip(tif, 0, strip, (tmsize_t)strip_bytes) >= 0;
    free(strip);
    return ok;
}

static bool tiff_write_page(TIFF* tif, const TiffPageSpec* s)
{
    app_assert(tif != NULL);
    app_assert(s != NULL);

    if (!tiff_set_fields(tif, s)) return false;
    if (s->compression == COMPRESSION_JBIG) return tiff_write_jbig_strip(tif, s);
    return s->tile_w > 0 ? tiff_write_tiles(tif, s) : tiff_write_strips(tif, s);
}

/* A page written through libtiff with BitsPerSample rewritten in the directory:
 * the pixels stay byte-aligned, only the declared sample width changes. */
static bool fixture_write_tiff_declared_bits(const char* source, const char* name, int bits)
{
    app_assert(source != NULL);
    app_assert(name != NULL);
    app_assert(bits > 0 && bits <= 255);

    char*  path  = fixture_path(source);
    size_t len   = 0;
    char*  bytes = heap_read_file(path, &len);
    free(path);
    if (!bytes || len < 14) { free(bytes); return false; }

    unsigned char* data = (unsigned char*)bytes;
    if (data[0] != 'I' || data[1] != 'I') { free(bytes); return false; }

    size_t ifd = (size_t)data[4] | ((size_t)data[5] << 8) |
                 ((size_t)data[6] << 16) | ((size_t)data[7] << 24);
    if (ifd + 2 > len) { free(bytes); return false; }

    size_t entries = (size_t)data[ifd] | ((size_t)data[ifd + 1] << 8);
    bool found = false;
    for (size_t i = 0; i < entries && !found; ++i) {
        size_t e = ifd + 2 + i * 12;
        if (e + 12 > len) break;
        if ((unsigned)(data[e] | (data[e + 1] << 8)) != 258) continue;   /* BitsPerSample */

        unsigned count = (unsigned)(data[e + 4] | ((data[e + 5] << 8) | ((data[e + 6] << 16) | ((size_t)data[e + 7] << 24))));
        size_t where = e + 8;
        if (count > 2)
            where = (size_t)(data[e + 8] | ((data[e + 9] << 8) | ((data[e + 10] << 16) | ((size_t)data[e + 11] << 24))));
        if (where + 2 * count > len) break;

        for (unsigned s = 0; s < count; ++s) {
            data[where + 2 * (size_t)s]     = (unsigned char)bits;
            data[where + 2 * (size_t)s + 1] = 0;
        }
        found = true;
    }

    bool ok = found && fixture_write_raw(name, bytes, len);
    free(bytes);
    return ok;
}

bool fixture_write_tiff(const char* name, const TiffPageSpec* pages, int count)
{
    app_assert(pages != NULL);
    app_assert(count > 0);

    char* path = fixture_path(name);
    TIFF* tif = TIFFOpen(path, "w");
    free(path);
    if (!tif) return false;

    bool ok = true;
    for (int i = 0; i < count && ok; ++i) {
        if (!tiff_write_page(tif, &pages[i])) ok = false;
        if (ok && i + 1 < count) ok = TIFFWriteDirectory(tif) != 0;
    }

    TIFFClose(tif);
    return ok;
}

bool fixture_write_tiff_big(const char* name, const TiffPageSpec* page)
{
    app_assert(page != NULL);

    char* path = fixture_path(name);
    TIFF* tif = TIFFOpen(path, "w8");   /* '8': BigTIFF */
    free(path);
    if (!tif) return false;

    bool ok = tiff_write_page(tif, page);
    TIFFClose(tif);
    return ok;
}

bool fixture_write_tiff_be(const char* name, const TiffPageSpec* page)
{
    app_assert(page != NULL);

    char* path = fixture_path(name);
    TIFF* tif = TIFFOpen(path, "wb");   /* 'b': big-endian */
    free(path);
    if (!tif) return false;

    bool ok = tiff_write_page(tif, page);
    TIFFClose(tif);
    return ok;
}

static const TiffPageSpec tiff_rgb      = { 24, 18, 3, 8, COMPRESSION_NONE,     false, false, 0,  0,  0, 21 };
static const TiffPageSpec tiff_gray     = { 16, 12, 1, 8, COMPRESSION_NONE,     false, false, 0,  0,  0, 22 };
static const TiffPageSpec tiff_mono     = { 12, 10, 1, 1, COMPRESSION_NONE,     false, false, 0,  0,  0, 23 };
static const TiffPageSpec tiff_cmap     = { 20, 16, 1, 8, COMPRESSION_NONE,     true,  false, 0,  0,  0, 24 };
static const TiffPageSpec tiff_rgba     = { 12, 10, 4, 8, COMPRESSION_NONE,     false, true,  0,  0,  0, 25 };
static const TiffPageSpec tiff_packbits = { 200, 4, 3, 8, COMPRESSION_PACKBITS, false, false, 0,  0,  0, 26 };
static const TiffPageSpec tiff_lzw      = { 32, 24, 3, 8, COMPRESSION_LZW,      false, false, 0,  0,  0, 27 };
static const TiffPageSpec tiff_jbig     = { 12, 10, 1, 1, COMPRESSION_JBIG,     false, false, 10, 0,  0, 30 };
static const TiffPageSpec tiff_lzma     = { 40, 32, 3, 8, COMPRESSION_LZMA,     false, false, 0,  0,  0, 31 };
static const TiffPageSpec tiff_zstd     = { 40, 32, 3, 8, COMPRESSION_ZSTD,     false, false, 0,  0,  0, 32 };
static const TiffPageSpec tiff_lerc     = { 40, 32, 3, 8, COMPRESSION_LERC,     false, false, 0,  0,  0, 33 };
static const TiffPageSpec tiff_strips   = { 16, 12, 3, 8, COMPRESSION_NONE,     false, false, 2,  0,  0, 28 };
static const TiffPageSpec tiff_tiles    = { 64, 64, 3, 8, COMPRESSION_NONE,     false, false, 0, 32, 32, 29 };

static const TiffPageSpec tiff_pages[2] = {
    { 20, 16, 3, 8, COMPRESSION_NONE, false, false, 0, 0, 0, 101 },
    { 12,  8, 1, 8, COMPRESSION_NONE, false, false, 0, 0, 0, 102 },
};

DEFINE_REQUIRE_FIXTURE(require_fixture_tiff_rgb_tif)
{
    fixture_write_tiff("tiff_rgb.tif", &tiff_rgb, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_tiff_gray_tif)
{
    fixture_write_tiff("tiff_gray.tif", &tiff_gray, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_tiff_mono_tif)
{
    fixture_write_tiff("tiff_mono.tif", &tiff_mono, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_tiff_cmap_tif)
{
    fixture_write_tiff("tiff_cmap.tif", &tiff_cmap, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_tiff_rgba_tif)
{
    fixture_write_tiff("tiff_rgba.tif", &tiff_rgba, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_tiff_packbits_tif)
{
    fixture_write_tiff("tiff_packbits.tif", &tiff_packbits, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_tiff_lzw_tif)
{
    fixture_write_tiff("tiff_lzw.tif", &tiff_lzw, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_tiff_jbig_tif)
{
    fixture_write_tiff("tiff_jbig.tif", &tiff_jbig, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_tiff_lzma_tif)
{
    fixture_write_tiff("tiff_lzma.tif", &tiff_lzma, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_tiff_zstd_tif)
{
    fixture_write_tiff("tiff_zstd.tif", &tiff_zstd, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_tiff_lerc_tif)
{
    fixture_write_tiff("tiff_lerc.tif", &tiff_lerc, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_tiff_strips_tif)
{
    fixture_write_tiff("tiff_strips.tif", &tiff_strips, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_tiff_tiles_tif)
{
    fixture_write_tiff("tiff_tiles.tif", &tiff_tiles, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_tiff_two_tif)
{
    fixture_write_tiff("tiff_two.tif", tiff_pages, 2);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_tiff_as_txt_txt)
{
    fixture_write_tiff("tiff_as_txt.txt", &tiff_rgb, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_tiff_big_tiff)
{
    fixture_write_tiff_big("tiff_big.tiff", &tiff_rgb);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_tiff_be_tif)
{
    fixture_write_tiff_be("tiff_be.tif", &tiff_rgb);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_tiff_12bit_tif)
{
    /* tiff_gray.tif with BitsPerSample rewritten to 12: libtiff reads the
     * directory and then refuses the raster. */
    require_fixture_tiff_gray_tif();
    fixture_write_tiff_declared_bits("tiff_gray.tif", "tiff_12bit.tif", 12);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_tiff_dng_tif)
{
    /* A DNG behind a TIFF extension: libtiff reads its directory but cannot
     * rasterise the raw photometric interpretation, so libraw decodes it. */
    require_fixture_raw_plain_dng();

    char*  path  = fixture_path("raw_plain.dng");
    size_t len   = 0;
    char*  bytes = heap_read_file(path, &len);
    free(path);
    if (bytes && len) fixture_write_raw("tiff_dng.tif", bytes, len);
    free(bytes);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_tiff_cut_tif)
{
    /* A TIFF cut short at the end: libtiff writes pixel data before the
     * directory, so the tail of the file (the last directory) is missing. */
    require_fixture_tiff_rgb_tif();

    char* path = fixture_path("tiff_rgb.tif");
    FILE* f = file_open_read(app_config(test_app()), path);
    if (f) {
        fseek(f, 0, SEEK_END);
        long long len = ftell(f);
        fseek(f, 0, SEEK_SET);
        unsigned char* whole = (unsigned char*)malloc((size_t)len);
        if (whole && fread(whole, 1, (size_t)len, f) == (size_t)len) {
            long long cut = len - 300;   /* the last 300 bytes are gone */
            if (cut > 0) fixture_write_raw("tiff_cut.tif", whole, (size_t)cut);
        }
        free(whole);
        fclose(f);
    }
    free(path);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_tiff_no_dir_tif)
{
    /* A directory count no TIFF can satisfy, behind a valid header. */
    unsigned char head[16];
    memset(head, 0, sizeof head);
    head[0] = 'I'; head[1] = 'I';
    head[2] = 42; head[3] = 0;
    head[4] = 8; head[5] = 0; head[6] = 0; head[7] = 0;   /* IFD at byte 8 */
    head[8] = 0xFF; head[9] = 0xFF;                       /* 65535 entries */
    fixture_write_raw("tiff_no_dir.tif", head, sizeof head);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_not_tiff_tif)
{
    /* Bytes no TIFF header rule matches, carrying a TIFF extension. */
    static const unsigned char junk[16] = {
        0x40, 0x41, 0x42, 0x43, 0x00, 0x01, 0x02, 0x03,
        0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B
    };
    fixture_write_raw("not_tiff.tif", junk, sizeof junk);
}
