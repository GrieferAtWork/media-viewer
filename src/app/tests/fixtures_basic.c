#include "../definc.h"
//

#include "fixtures.h"
#include "fixtures_raw.h"
#include "../util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* --------------------------------------------------------------------------
   fixtures_basic.c - the fixture files of the core media types: seeded
   stills, text documents, media-view pairs and the type-probe stubs. Each
   require_fixture_<name>() writes one file, once. doc/selftest.md.
   -------------------------------------------------------------------------- */

DEFINE_REQUIRE_FIXTURE(require_fixture_seed8_png)
{
    fixture_write_png("seed8.png", 8, 8, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_seed8_bmp)
{
    fixture_write_bmp("seed8.bmp", 8, 8, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_seed8_jpg)
{
    fixture_write_jpg("seed8.jpg", 8, 8, 1, 90);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_seed8_ppm)
{
    fixture_write_ppm("seed8.ppm", 8, 8, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_seed8_pgm)
{
    fixture_write_pgm("seed8.pgm", 8, 8, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_seed8_tga)
{
    fixture_write_tga("seed8.tga", 8, 8, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_seed64_png)
{
    fixture_write_png("seed64.png", 64, 64, 7);
}

/* Decoders: one file per still shape (flat JPEG blocks, grayscale, alpha,
   16-bit). Quality 100 gives unit quantization tables and no chroma
   subsampling, so a flat 8x8 block survives the DCT and the YCbCr round trip
   exactly. Component counts stb's JPEG writer cannot produce: one channel
   and four. Flat 8x8 blocks at quality 100 keep the loss small: each sample
   comes back within one unit. */
DEFINE_REQUIRE_FIXTURE(require_fixture_blocks32_jpg)
{
    fixture_write_jpg_blocks("blocks32.jpg", 32, 32, 2, 100);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_gray_blocks32_jpg)
{
    fixture_write_jpg_gray_blocks("gray_blocks32.jpg", 32, 32, 2, 100);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_cmyk_blocks32_jpg)
{
    fixture_write_jpg_cmyk_blocks("cmyk_blocks32.jpg", 32, 32, 2, 100);
}

/* Decoded, handed over, then replaced by a truncated copy of itself inside
   the test that uses it: the re-decode reads a file whose scan is cut off. */
DEFINE_REQUIRE_FIXTURE(require_fixture_handover_jpg)
{
    fixture_write_jpg_blocks("handover.jpg", 32, 32, 2, 100);
}

/* A JPEG large enough that a decode spans several row blocks and several
   buffer refills: cancellation has something to stop in the middle of. */
DEFINE_REQUIRE_FIXTURE(require_fixture_seed256_jpg)
{
    fixture_write_jpg("seed256.jpg", 256, 256, 9, 80);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_gray8_png)
{
    fixture_write_png_gray("gray8.png", 8, 8, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_alpha8_png)
{
    fixture_write_png_alpha("alpha8.png", 8, 8, 4);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_sample16_png)
{
    fixture_write_png_16("sample16.png", 8, 8, 5);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_sample_psd)
{
    fixture_write_psd("sample.psd", 12, 9, 6, 0);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_dot_png)
{
    fixture_write_png("dot.png", 1, 1, 3);
}

/* The preview is exactly a quarter the side of the picture, so its pixels can
   be read off the screen one by one at 25% zoom. */
DEFINE_REQUIRE_FIXTURE(require_fixture_exif_preview_4x_jpg)
{
    fixture_write_jpg_preview("exif_preview_4x.jpg", 800, 800, 3, 100, 200, 200, 6);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_exif_preview_jpg)
{
    fixture_write_jpg_preview("exif_preview.jpg", 1200, 900, 4, 100, 32, 32, 9);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_preview_psd)
{
    fixture_write_psd("preview.psd", 1200, 900, 7, 12);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_seed16_png)
{
    fixture_write_png("seed16.png", 16, 16, 11);
}

/* A media whose Fit/Fill zoom in a square window is a whole number. */
DEFINE_REQUIRE_FIXTURE(require_fixture_media100x50_ppm)
{
    fixture_write_ppm("media100x50.ppm", 100, 50, 13);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_media1200x600_ppm)
{
    fixture_write_ppm("media1200x600.ppm", 1200, 600, 9);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_clear8_png)
{
    fixture_write_png_clear("clear8.png", 8, 8);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_clear200_png)
{
    fixture_write_png_clear("clear200.png", 200, 200);
}

/* A PPM whose header is complete and whose pixel data is absent: the geometry
   is readable, the decode is not. */
DEFINE_REQUIRE_FIXTURE(require_fixture_header_only_ppm)
{
    fixture_write_raw("header_only.ppm", "P6\n8 8\n255\n", 10);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_truncated_png)
{
    require_fixture_seed64_png();

    /* A PNG cut in the middle of its image data: libpng's own message is what
       the error view must show. */
    char* p = fixture_path("seed64.png");
    size_t len = 0;
    char* data = heap_read_file(p, &len);
    if (data && len > 40) fixture_write_raw("truncated.png", data, 40);
    free(data);
    free(p);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_truncated_jpg)
{
    require_fixture_blocks32_jpg();

    /* A JPEG with a complete header and a scan cut short after its first
       markers: the geometry reads, the pixel data does not. */
    char* p = fixture_path("blocks32.jpg");
    size_t len = 0;
    char* data = heap_read_file(p, &len);
    size_t sos = 0;
    if (data) {
        for (size_t i = 0; i + 1 < len; ++i) {
            if ((unsigned char)data[i] == 0xFF &&
                (unsigned char)data[i + 1] == 0xDA) { sos = i; break; }
        }
        if (sos && sos + 20 < len) fixture_write_raw("truncated.jpg", data, sos + 20);
    }
    free(data);
    free(p);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_header_only_jpg)
{
    require_fixture_blocks32_jpg();

    char* p = fixture_path("blocks32.jpg");
    size_t len = 0;
    char* data = heap_read_file(p, &len);
    if (data && len > 60) fixture_write_raw("header_only.jpg", data, 60);
    free(data);
    free(p);
}

/* Contents known verbatim, so the media-type probe can be asserted against
   them without any decoding. */
DEFINE_REQUIRE_FIXTURE(require_fixture_square_svg)
{
    fixture_write_svg("square.svg", 12, 9);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_notes_txt)
{
    fixture_write_txt("notes.txt", "line one\nline two\r\nline three\n");
}

/* Text-pane fixtures: the same three lines in every encoding the pane reads,
   and one CP1252 file whose é and curly quotes are not UTF-8. */
DEFINE_REQUIRE_FIXTURE(require_fixture_text_lf_txt)
{
    fixture_write_txt("text_lf.txt", "one\ntwo\nthree\n");
}

DEFINE_REQUIRE_FIXTURE(require_fixture_text_crlf_txt)
{
    fixture_write_txt("text_crlf.txt", "one\r\ntwo\r\nthree\r\n");
}

DEFINE_REQUIRE_FIXTURE(require_fixture_text_cr_txt)
{
    fixture_write_txt("text_cr.txt", "one\rtwo\rthree\r");
}

DEFINE_REQUIRE_FIXTURE(require_fixture_text_utf16le_txt)
{
    fixture_write_txt_utf16("text_utf16le.txt", L"one\ntwo\nthree\n", wcslen(L"one\ntwo\nthree\n"), false);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_text_utf16be_txt)
{
    fixture_write_txt_utf16("text_utf16be.txt", L"one\ntwo\nthree\n", wcslen(L"one\ntwo\nthree\n"), true);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_text_utf32le_txt)
{
    fixture_write_txt_utf32("text_utf32le.txt", L"one\ntwo\nthree\n", wcslen(L"one\ntwo\nthree\n"), false);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_text_utf32be_txt)
{
    fixture_write_txt_utf32("text_utf32be.txt", L"one\ntwo\nthree\n", wcslen(L"one\ntwo\nthree\n"), true);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_text_cp1252_txt)
{
    fixture_write_txt_cp1252("text_cp1252.txt", L"caf\u00e9 \u201ctwo\u201d \u20ac\u2019\n",
                             wcslen(L"caf\u00e9 \u201ctwo\u201d \u20ac\u2019\n"));
}

DEFINE_REQUIRE_FIXTURE(require_fixture_text_utf8bom_txt)
{
    fixture_write_raw("text_utf8bom.txt", "\xEF\xBB\xBFone\ntwo\nthree\n", 17);
}

/* NUL bytes belong to the text: the document is its length, not a terminator. */
DEFINE_REQUIRE_FIXTURE(require_fixture_text_utf16le_nul_txt)
{
    fixture_write_txt_utf16("text_utf16le_nul.txt", L"a\0b\n", 4, false);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_text_utf8_nul_txt)
{
    fixture_write_raw("text_utf8_nul.txt", "a\0b\n", 4);
}

/* Valid UTF-8 beside a byte that is not: the whole file is read as CP1252. */
DEFINE_REQUIRE_FIXTURE(require_fixture_mixed_utf8_txt)
{
    fixture_write_raw("mixed_utf8.txt", "caf\xC3\xA9 \xE9\xFF\n", 9);
}

/* Split-screen fixtures: a media file and the .txt of the same name. */
DEFINE_REQUIRE_FIXTURE(require_fixture_pair_png)
{
    fixture_write_png("pair.png", 120, 90, 31);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_pair_txt)
{
    fixture_write_txt("pair.txt", "the first line\nthe second line\n");
}

DEFINE_REQUIRE_FIXTURE(require_fixture_paircaps_png)
{
    fixture_write_png("PairCaps.PNG", 60, 40, 32);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_paircaps_txt)
{
    fixture_write_txt("paircaps.txt", "names match whatever the case\n");
}

DEFINE_REQUIRE_FIXTURE(require_fixture_lonely_png)
{
    fixture_write_png("lonely.png", 24, 20, 33);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_other_txt)
{
    fixture_write_txt("other.txt", "a different name\n");
}

DEFINE_REQUIRE_FIXTURE(require_fixture_video_av_txt)
{
    fixture_write_txt("video_av.txt", "the moving picture's description\n");
}

DEFINE_REQUIRE_FIXTURE(require_fixture_mdpair_png)
{
    fixture_write_png("mdpair.png", 40, 30, 36);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_mdpair_md)
{
    fixture_write_txt("mdpair.md", "# heading\nbody\n");
}

/* Shapes bigger than the display area, for the auto-positioned separator:
   3:4 and 4:1. */
DEFINE_REQUIRE_FIXTURE(require_fixture_tallpair_png)
{
    fixture_write_png("tallpair.png", 900, 1200, 37);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_tallpair_txt)
{
    fixture_write_txt("tallpair.txt", "a tall media and its description\n");
}

DEFINE_REQUIRE_FIXTURE(require_fixture_widepair_png)
{
    fixture_write_png("widepair.png", 1200, 300, 38);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_widepair_txt)
{
    fixture_write_txt("widepair.txt", "a wide media and its description\n");
}

/* A media decode the self-test can hold in flight, with its description beside
   it: the pair is split while the media is still being read. */
DEFINE_REQUIRE_FIXTURE(require_fixture_media1200x600_txt)
{
    fixture_write_txt("media1200x600.txt", "the description beside the picture\n");
}

/* A line long enough to wrap and a document long enough to scroll. */
DEFINE_REQUIRE_FIXTURE(require_fixture_wrappair_png)
{
    fixture_write_png("wrappair.png", 48, 32, 34);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_wrappair_txt)
{
    static char line[700];
    int n = 0;
    for (int i = 0; i < 100; ++i) n += sprintf(line + n, "word%d ", i);
    line[n] = '\n';
    line[n + 1] = 0;
    fixture_write_txt("wrappair.txt", line);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_scrollpair_png)
{
    fixture_write_png("scrollpair.png", 60, 40, 35);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_scrollpair_txt)
{
    static char many[4096];
    int n = 0;
    for (int i = 1; i <= 200; ++i) n += sprintf(many + n, "line %d\n", i);
    fixture_write_txt("scrollpair.txt", many);
}

static void put_head(const char* name, const void* head, size_t len)
{
    fixture_write_raw(name, head, len);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_png_named_as_txt_txt)
{
    static const unsigned char png_head[16] = {
        0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A,
        0x00, 0x00, 0x00, 0x0D, 'I', 'H', 'D', 'R'
    };
    put_head("png_named_as_txt.txt", png_head, sizeof png_head);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_clip_mp4)
{
    static const unsigned char mp4_head[16] = {
        0x00, 0x00, 0x00, 0x10, 'f', 't', 'y', 'p', 'i', 's', 'o', 'm',
        0x00, 0x00, 0x00, 0x01
    };
    put_head("clip.mp4", mp4_head, sizeof mp4_head);
}

/* A real EBML header: tag 1A 45 DF A3, its 4-byte size, the DocType tag
   42 82 and its 8-byte "matroska" value. */
DEFINE_REQUIRE_FIXTURE(require_fixture_clip_mkv)
{
    static const unsigned char mkv_head[16] = {
        0x1A, 0x45, 0xDF, 0xA3, 0x84, 0x42, 0x82, 0x84,
        'm',  'a',  't',  'r',  'o',  's',  'k',  'a'
    };
    put_head("clip.mkv", mkv_head, sizeof mkv_head);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_clip_avi)
{
    static const unsigned char avi_head[16] = {
        'R', 'I', 'F', 'F', 0x20, 0x00, 0x00, 0x00, 'A', 'V', 'I', ' ',
        0x00, 0x00, 0x00, 0x00
    };
    put_head("clip.avi", avi_head, sizeof avi_head);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_clip_flv)
{
    static const unsigned char flv_head[16] = {
        'F', 'L', 'V', 0x01, 0x00, 0x00, 0x00, 0x40,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
    };
    put_head("clip.flv", flv_head, sizeof flv_head);
}

/* No recognizable container bytes at all: only the extension identifies it,
   which exercises the fallback path on a real file. */
DEFINE_REQUIRE_FIXTURE(require_fixture_extension_only_mov)
{
    static const unsigned char mov_stub[4] = { 0x00, 0x00, 0x00, 0x01 };
    put_head("extension_only.mov", mov_stub, sizeof mov_stub);
}

/* Deliberately broken or truncated files. */
DEFINE_REQUIRE_FIXTURE(require_fixture_empty_png)
{
    fixture_write_raw("empty.png", NULL, 0);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_truncated_bmp_bmp)
{
    fixture_write_raw("truncated_bmp.bmp", "BMx", 3);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_truncated_gif_gif)
{
    static const unsigned char gif_head[13] = {
        'G', 'I', 'F', '8', '9', 'a', 0x04, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00
    };
    put_head("truncated_gif.gif", gif_head, 6);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_one_byte_ppm)
{
    fixture_write_raw("one_byte.ppm", "P", 1);
}

/* Deterministic "random" bytes: a high-byte/low-byte pattern with NULs on
   both parities, so no rule - not even the text heuristic - matches it. */
DEFINE_REQUIRE_FIXTURE(require_fixture_mystery_dat)
{
    unsigned char rnd[64];
    unsigned int s = 0x9E3779B9u;
    for (int i = 0; i < 64; ++i) {
        s = s * 1103515245u + 12345u;
        rnd[i] = (unsigned char)((s >> 16) & 0xFFu);
        if ((i % 7) == 0) rnd[i] = 0x00;
        if (rnd[i] == 0x01 || rnd[i] == 0x07) rnd[i] = 0x01; /* control byte */
    }
    fixture_write_raw("mystery.dat", rnd, sizeof rnd);
}
