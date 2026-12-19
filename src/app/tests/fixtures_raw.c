#include "../definc.h"

#include "fixtures.h"
#include "fixtures_raw.h"

#include <stdio.h>
#include <string.h>

#include "../util.h"

/* --------------------------------------------------------------------------
   fixtures_raw.c - hand-written DNG files for the LibRaw decoder.

   IFD0 is the raw plane: NewSubfileType 0, DNGVersion 1.0, PhotometricInterpretation
   34892 (LibRaw's marker for an uncompressed raw IFD), three 16-bit little-endian
   samples per pixel, `bands` horizontal bands of h/bands rows each, every band a
   single value. No colour filter array is present, so the samples are read as
   straight RGB. IFD1, when present, is an uncompressed 8-bit RGB preview carrying
   the seeded fixture pixels verbatim. doc/decoders/raw.md.
   -------------------------------------------------------------------------- */

#define TIFF_SHORT     2
#define TIFF_LONG      4
#define TIFF_UNDEFINED 13

#define RAW_PHINT      34892   /* LibRaw: raw (not Bayer) uncompressed IFD */

unsigned int fixture_raw_band_value(int band)
{
    return (unsigned int)(band + 1) * 10000u;
}

static void put16(Buf* b, unsigned int v)
{
    char p[2] = { (char)(v & 0xFFu), (char)((v >> 8) & 0xFFu) };
    buf_append(b, p, 2);
}

static void put32(Buf* b, unsigned int v)
{
    char p[4] = { (char)(v & 0xFFu), (char)((v >> 8) & 0xFFu),
                  (char)((v >> 16) & 0xFFu), (char)((v >> 24) & 0xFFu) };
    buf_append(b, p, 4);
}

/* One IFD entry: tag, type, count, value (a value when it fits in four bytes,
   an offset into the file otherwise). */
static void put_entry(Buf* b, unsigned int tag, unsigned int type,
                      unsigned int count, unsigned int value)
{
    put16(b, tag);
    put16(b, type);
    put32(b, count);
    put32(b, value);
}

/* An IFD occupies 2 bytes of entry count, 12 per entry, and 4 for the offset of
   the next IFD. */
static unsigned int ifd_size(unsigned int entries)
{
    return 2 + entries * 12 + 4;
}

/* `written` bytes of raw data are present although the strip is declared
   `declared` bytes long. */
static bool write_dng(const char* name, int w, int h, int bands,
                      int tw, int th, unsigned int preview_seed,
                      unsigned int declared, unsigned int written)
{
    app_assert(name != NULL);
    app_assert(w > 0 && h > 0);
    app_assert(bands > 0 && h % bands == 0);
    app_assert(tw >= 0 && th >= 0);
    app_assert(written <= declared);

    const unsigned int thumb_size   = (unsigned int)tw * (unsigned int)th * 3u;
    const bool         has_preview  = tw > 0 && th > 0;
    const unsigned int raw_entries  = 11;
    const unsigned int thumb_entries = 10;

    const unsigned int raw_ifd  = 8;
    const unsigned int thumb_ifd = has_preview ? raw_ifd + ifd_size(raw_entries) : 0;
    const unsigned int raw_off   = raw_ifd + ifd_size(raw_entries)
                                 + (has_preview ? ifd_size(thumb_entries) : 0);
    const unsigned int thumb_off = raw_off + written;

    Buf  file;
    buf_init(&file);

    /* TIFF header: little endian, revision 42, first IFD at 8. */
    buf_append(&file, "II", 2);
    put16(&file, 42);
    put32(&file, raw_ifd);

    put16(&file, raw_entries);
    put_entry(&file, 254, TIFF_LONG, 1, 0);                        /* NewSubfileType */
    put_entry(&file, 256, TIFF_LONG, 1, (unsigned int)w);          /* ImageWidth */
    put_entry(&file, 257, TIFF_LONG, 1, (unsigned int)h);          /* ImageLength */
    put_entry(&file, 258, TIFF_SHORT, 1, 16);                      /* BitsPerSample */
    put_entry(&file, 259, TIFF_SHORT, 1, 1);                       /* Compression: none */
    put_entry(&file, 262, TIFF_SHORT, 1, RAW_PHINT);               /* PhotometricInterpretation */
    put_entry(&file, 273, TIFF_LONG, 1, raw_off);                  /* StripOffsets */
    put_entry(&file, 277, TIFF_SHORT, 1, 3);                       /* SamplesPerPixel */
    put_entry(&file, 278, TIFF_LONG, 1, (unsigned int)h);          /* RowsPerStrip */
    put_entry(&file, 279, TIFF_LONG, 1, declared);                 /* StripByteCounts */
    put_entry(&file, 50706, TIFF_UNDEFINED, 1, 1);                 /* DNGVersion 1.0 */
    put32(&file, thumb_ifd);                                       /* next IFD */

    if (has_preview) {
        put16(&file, thumb_entries);
        put_entry(&file, 254, TIFF_LONG, 1, 1);                    /* preview subfile */
        put_entry(&file, 256, TIFF_LONG, 1, (unsigned int)tw);
        put_entry(&file, 257, TIFF_LONG, 1, (unsigned int)th);
        put_entry(&file, 258, TIFF_SHORT, 1, 8);
        put_entry(&file, 259, TIFF_SHORT, 1, 1);
        put_entry(&file, 262, TIFF_SHORT, 1, 2);                   /* RGB */
        put_entry(&file, 273, TIFF_LONG, 1, thumb_off);
        put_entry(&file, 277, TIFF_SHORT, 1, 3);
        put_entry(&file, 278, TIFF_LONG, 1, (unsigned int)th);
        put_entry(&file, 279, TIFF_LONG, 1, thumb_size);
        put32(&file, 0);                                           /* no further IFD */
    }

    unsigned int samples = written / 2u;   /* 16-bit samples present */
    unsigned int block   = (unsigned int)h / (unsigned int)bands;
    for (int y = 0; y < h && samples > 0; ++y) {
        unsigned int value = fixture_raw_band_value(y / block);
        for (int x = 0; x < w && samples > 0; ++x) {
            put16(&file, value);
            put16(&file, value);
            put16(&file, value);
            samples -= 3u;
        }
    }

    for (int y = 0; y < th; ++y) {
        for (int x = 0; x < tw; ++x) {
            pixel_bgra want = fixture_expected_pixel(preview_seed, x, y);
            char px[3] = { (char)pixel_bgra_getr(want),
                           (char)pixel_bgra_getg(want),
                           (char)pixel_bgra_getb(want) };
            buf_append(&file, px, 3);
        }
    }

    size_t  len   = file.len;
    char*   bytes = buf_take(&file);
    bool    ok    = fixture_write_raw(name, bytes, len);
    free(bytes);

    if (!ok) util_set_error("the raw fixture %s could not be written", name);
    return ok;
}

bool fixture_write_dng(const char* name, int w, int h, int bands,
                       int tw, int th, unsigned int preview_seed)
{
    return write_dng(name, w, h, bands, tw, th, preview_seed,
                     (unsigned int)w * (unsigned int)h * 6u,
                     (unsigned int)w * (unsigned int)h * 6u);
}

bool fixture_write_dng_short(const char* name, int w, int h, int bands)
{
    unsigned int full = (unsigned int)w * (unsigned int)h * 6u;
    return write_dng(name, w, h, bands, 0, 0, 0, full, full / 2u);
}

/* A banded raw plane with a bitmap preview, one without a preview, and one
   whose raw strip is cut short. */
DEFINE_REQUIRE_FIXTURE(require_fixture_raw_bands_dng)
{
    fixture_write_dng("raw_bands.dng", 64, 48, 4, 16, 12, 301);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_raw_plain_dng)
{
    fixture_write_dng("raw_plain.dng", 32, 24, 2, 0, 0, 0);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_raw_short_dng)
{
    fixture_write_dng_short("raw_short.dng", 32, 32, 2);
}
