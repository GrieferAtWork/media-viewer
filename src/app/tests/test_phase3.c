#include "../definc.h"
//

#include "test_phase3.h"
#include "test_core.h"
#include "fixtures.h"

#include <stdio.h>
#include <string.h>

#include "../mediatype.h"
#include "../loader.h"
#include "../config.h"
#include "../util.h"

/* Phase 3 tests are almost entirely pure unit tests: a 64-byte header plus a
   path, no file I/O and no window. Only T3.9, T3.11 touch the fixture files. */

static void head_copy(unsigned char* head, const unsigned char* bytes, size_t n,
                      size_t* out_len)
{
    memset(head, 0, MEDIATYPE_HEAD_BYTES);
    if (n > MEDIATYPE_HEAD_BYTES) n = MEDIATYPE_HEAD_BYTES;
    memcpy(head, bytes, n);
    *out_len = n;
}

static void head_text(unsigned char* head, const char* text, size_t* out_len)
{
    head_copy(head, (const unsigned char*)text, strlen(text), out_len);
}

static int detail_contains(const MediaProbe* p, const char* needle)
{
    const char* d = mediatype_error_text(p);
    return d && strstr(d, needle) != NULL;
}

/* mediatype_detect zero-initialises the probe, so a probe reused for a second
   detection must be freed first; this helper keeps that discipline explicit. */
static void reprobe(MediaProbe* p, const char* path,
                    const unsigned char* head, size_t len)
{
    mediatype_probe_free(p);
    mediatype_detect(path, head, len, p);
}

/* One (path, header, expected format/kind) row of a detection table. */
typedef struct MagicCase {
    const char*          path;
    const unsigned char* head;
    size_t               len;
    MediaFormat          want;
    MediaKind            kind;
} MagicCase;

typedef struct FileCase {
    const char*  name;
    MediaFormat  want;
    MediaKind    kind;
} FileCase;

/* -------------------------------------------------------------- T3.1 magic table */

static void t3_1_magic_table(void)
{
    config_reset();

    static const unsigned char bmp_head[]  = { 'B','M', 0,0,0,0, 0,0,0,0,0,0,
                                               0,0,0,0,0,0, 0x28,0,0,0,
                                               8,0,0,0, 8,0,0,0, 24,0 };
    static const unsigned char jpg_head[]  = { 0xFF, 0xD8, 0xFF, 0xE0, 'E','x','i','f' };
    static const unsigned char png_head[]  = { 0x89,'P','N','G',0x0D,0x0A,0x1A,0x0A };
    static const unsigned char gif_head[]  = { 'G','I','F','8','9','a', 8,0, 8,0, 0,0,0 };
    static const unsigned char svg_head[]  = { '<','s','v','g',' ','x','m','l','n','s' };
    static const unsigned char psd_head[]  = { '8','B','P','S', 1,0, 0,0, 0,0,0,0,
                                               3,0, 8,0, 8,0, 8,0, 0,0,0,0,0,0 };
    static const unsigned char tga_head[]  = { 0,0, 2, 0,0, 0,0, 0, 0,0, 0,0,
                                               8,0, 8,0, 32, 0 };
    static const unsigned char ppm_head[]  = { 'P','6','\n','8',' ','8','\n','2','5','5','\n' };
    static const unsigned char pgm_head[]  = { 'P','5','\n','8',' ','8','\n','2','5','5','\n' };
    static const unsigned char mp4_head[]  = { 0,0,0,0x10,'f','t','y','p','i','s','o','m' };
    static const unsigned char mov_head[]  = { 0,0,0,0x18,'f','t','y','p','m','o','v',' ' };
    static const unsigned char mkv_head[]  = { 0x1A,0x45,0xDF,0xA4, 0,0,0,0 };
    static const unsigned char avi_head[]  = { 'R','I','F','F', 0x20,0,0,0, 'A','V','I',' ' };
    static const unsigned char flv_head[]  = { 'F','L','V', 1,0, 0,0,0x40 };
    static const char         txt_head[]   = "The quick brown fox jumps\n";

    static const MagicCase cases[] = {
        { "photo.bmp",   bmp_head,  sizeof(bmp_head),  FMT_BMP, KIND_IMAGE },
        { "photo.jpg",   jpg_head,  sizeof(jpg_head),  FMT_JPG, KIND_IMAGE },
        { "photo.jpeg",  jpg_head,  sizeof(jpg_head),  FMT_JPG, KIND_IMAGE },
        { "photo.png",   png_head,  sizeof(png_head),  FMT_PNG, KIND_IMAGE },
        { "clip.gif",    gif_head,  sizeof(gif_head),  FMT_GIF, KIND_IMAGE },
        { "vector.svg",  svg_head,  sizeof(svg_head),  FMT_SVG, KIND_IMAGE },
        { "layer.psd",   psd_head,  sizeof(psd_head),  FMT_PSD, KIND_IMAGE },
        { "old.tga",     tga_head,  sizeof(tga_head),  FMT_TGA, KIND_IMAGE },
        { "pic.ppm",     ppm_head,  sizeof(ppm_head),  FMT_PPM, KIND_IMAGE },
        { "gray.pgm",    pgm_head,  sizeof(pgm_head),  FMT_PGM, KIND_IMAGE },
        { "notes.txt",   (const unsigned char*)txt_head, sizeof(txt_head) - 1, FMT_TXT, KIND_TEXT },
        { "movie.mp4",   mp4_head,  sizeof(mp4_head),  FMT_MP4, KIND_VIDEO },
        { "movie.mov",   mov_head,  sizeof(mov_head),  FMT_MP4, KIND_VIDEO },
        { "movie.mkv",   mkv_head,  sizeof(mkv_head),  FMT_MKV, KIND_VIDEO },
        { "movie.avi",   avi_head,  sizeof(avi_head),  FMT_AVI, KIND_VIDEO },
        { "movie.flv",   flv_head,  sizeof(flv_head),  FMT_FLV, KIND_VIDEO }
    };

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        unsigned char head[MEDIATYPE_HEAD_BYTES];
        size_t len = 0;
        head_copy(head, cases[i].head, cases[i].len, &len);

        MediaProbe p;
        int identified = mediatype_detect(cases[i].path, head, len, &p);

        expect(identified, "%s: nothing detected (%s)", cases[i].path,
               mediatype_error_text(&p));
        expect(p.format == cases[i].want, "%s: detected as %s, expected %s",
               cases[i].path, mediatype_format_name(p.format),
               mediatype_format_name(cases[i].want));
        expect(p.kind == cases[i].kind, "%s: kind is %s, expected %s",
               cases[i].path, mediatype_kind_name(p.kind),
               mediatype_kind_name(cases[i].kind));
        expect(p.header.rule != NULL && p.header.rule[0] != '\0',
               "%s: the sniff recorded no rule", cases[i].path);
        expect(p.detail != NULL && p.detail[0] != '\0',
               "%s: the probe has no description for the error view", cases[i].path);
        expect(p.allowed == 1, "%s: the default config filters this kind out",
               cases[i].path);
        mediatype_probe_free(&p);
    }

    /* Netpbm: P2/P5 are PGM and P3/P6 are PPM. P1/P4 are PBM bitmaps, which no
       handler in the registry supports, so they are not guessed as PPM. */
    {
        unsigned char head[MEDIATYPE_HEAD_BYTES];
        size_t len = 0;
        MediaProbe p;

        head_text(head, "P3\n4 4\n255\n0 0 0 255 255 255\n", &len);
        mediatype_detect("ascii.ppm", head, len, &p);
        expect(p.format == FMT_PPM && p.kind == KIND_IMAGE,
               "ASCII PPM (P3) detected as %s", mediatype_format_name(p.format));
        expect(detail_contains(&p, "'P3'"),
               "the P3 description does not name the magic that matched: %s",
               mediatype_error_text(&p));
        mediatype_probe_free(&p);

        head_text(head, "P2\n4 4\n255\n0 128\n", &len);
        mediatype_detect("ascii.pgm", head, len, &p);
        expect(p.format == FMT_PGM && p.kind == KIND_IMAGE,
               "ASCII PGM (P2) detected as %s", mediatype_format_name(p.format));
        expect(detail_contains(&p, "'P2'"),
               "the P2 description does not name the magic that matched: %s",
               mediatype_error_text(&p));
        mediatype_probe_free(&p);

        head_text(head, "P1\n4 4\n0 1 0 1\n", &len);
        mediatype_detect("bitmap.pbm", head, len, &p);
        expect(p.kind == KIND_UNKNOWN, "PBM (P1) was detected as %s",
               mediatype_format_name(p.format));
        expect(detail_contains(&p, "PBM"),
               "the PBM rejection does not say why: %s", mediatype_error_text(&p));
        mediatype_probe_free(&p);

        /* The PBM rejection is decisive: a '.ppm' name cannot rescue a file
           the header has already identified as an unsupported bitmap. */
        head_text(head, "P4\n4 4\n\x88\x11\n", &len);
        mediatype_detect("bitmap.ppm", head, len, &p);
        expect(p.kind == KIND_UNKNOWN && p.from_header == 1,
               "a '.ppm' extension rescued a binary PBM bitmap");
        mediatype_probe_free(&p);
    }

    /* TGA has no magic: the sniff is structural. Type 11 (RLE greyscale) is a
       valid TGA, and a colormap flag bigger than 1 is not. */
    {
        unsigned char head[MEDIATYPE_HEAD_BYTES];
        size_t len = 0;
        MediaProbe p;

        unsigned char rle[18] = { 0 };
        rle[2]  = 11;            /* greyscale, RLE */
        rle[12] = 8;             /* width  */
        rle[14] = 8;             /* height */
        rle[16] = 8;             /* bpp    */
        head_copy(head, rle, sizeof(rle), &len);
        mediatype_detect("grey.rle", head, len, &p);
        expect(p.format == FMT_TGA && p.kind == KIND_IMAGE,
               "RLE greyscale TGA (type 11) detected as %s",
               mediatype_format_name(p.format));
        mediatype_probe_free(&p);

        unsigned char bad[18] = { 0 };
        bad[1] = 2;              /* colormap flag > 1: stb rejects this */
        bad[2] = 2;
        bad[5] = 16;             /* a nonzero palette size makes it look plausible */
        bad[12] = 8; bad[14] = 8; bad[16] = 24;
        head_copy(head, bad, sizeof(bad), &len);
        mediatype_detect("header.bin", head, len, &p);
        expect(p.kind == KIND_UNKNOWN,
               "a TGA header with an impossible colormap flag was read as %s",
               mediatype_format_name(p.format));
        mediatype_probe_free(&p);
    }

    /* Case-insensitive extensions. */
    expect(mediatype_format_from_extension("PHOTO.JPG") == FMT_JPG,
           "the extension table is not case-insensitive");
    expect(mediatype_format_from_extension("noextension") == FMT_UNKNOWN,
           "a path without an extension produced a media type");
    expect(mediatype_format_from_extension("file.") == FMT_UNKNOWN,
           "an empty extension produced a media type");
    expect(mediatype_format_from_extension("archive.zip") == FMT_UNKNOWN,
           "'zip' is not a supported media extension");
}

/* ------------------------------------------------------ T3.2 animated PNG sniff */

/* Append a PNG chunk to a 64-byte sniff buffer; the CRC is left at zero since
   the probe never looks at it. Returns the offset of the next chunk. */
static size_t png_chunk(unsigned char* head, size_t at, const char* type,
                        const unsigned char* data, size_t dlen)
{
    head[at]     = (unsigned char)((dlen >> 24) & 0xFFu);
    head[at + 1] = (unsigned char)((dlen >> 16) & 0xFFu);
    head[at + 2] = (unsigned char)((dlen >> 8) & 0xFFu);
    head[at + 3] = (unsigned char)(dlen & 0xFFu);
    memcpy(head + at + 4, type, 4);
    if (data && dlen) memcpy(head + at + 8, data, dlen);
    return at + 12 + dlen;
}

static void t3_2_apng_vs_png(void)
{
    config_reset();

    static const unsigned char ihdr_data[13] = {
        0,0,0,8, 0,0,0,8, 8, 6, 0, 0, 0
    };
    static const unsigned char actl_data[8] = { 0,0,0,3, 0,0,0,3 };

    unsigned char head[MEDIATYPE_HEAD_BYTES];
    memset(head, 0, sizeof(head));
    memcpy(head, "\x89PNG\r\n\x1a\n", 8);
    size_t next = png_chunk(head, 8, "IHDR", ihdr_data, sizeof(ihdr_data));   /* -> 33 */

    /* acTL right after IHDR: inside the 64-byte sniff. */
    size_t actl_at = png_chunk(head, next, "acTL", actl_data, sizeof(actl_data));
    MediaProbe apng;
    mediatype_detect("anim.png", head, actl_at, &apng);
    expect(apng.format == FMT_PNG, "an APNG header was detected as %s",
           mediatype_format_name(apng.format));
    expect(apng.header.animated == 1, "the acTL chunk was not seen in the APNG header");
    expect(apng.header.complete == 1, "a PNG signature + IHDR is not a complete header");

    /* Same file with the acTL chunk replaced by IEND: still a PNG, not animated. */
    png_chunk(head, next, "IEND", NULL, 0);
    MediaProbe plain;
    mediatype_detect("still.png", head, actl_at, &plain);
    expect(plain.format == FMT_PNG, "the plain PNG header was detected as %s",
           mediatype_format_name(plain.format));
    expect(plain.header.animated == 0, "a plain PNG is flagged as animated");

    /* A chunk whose declared data extends beyond the 64-byte window: the walk
       stops at the end of the sniff, so an acTL behind it is invisible (the
       PNG decoder re-checks the chunk stream when it loads the file). */
    memset(head, 0, sizeof(head));
    memcpy(head, "\x89PNG\r\n\x1a\n", 8);
    next = png_chunk(head, 8, "IHDR", ihdr_data, sizeof(ihdr_data));
    head[next]     = 0; head[next + 1] = 0; head[next + 2] = 0; head[next + 3] = 40;
    memcpy(head + next + 4, "tEXt", 4);
    /* the acTL chunk would start at 85, past the sniff */
    MediaProbe late;
    mediatype_detect("anim2.png", head, MEDIATYPE_HEAD_BYTES, &late);
    expect(late.format == FMT_PNG && late.header.animated == 0,
           "the sniff claimed animation from a window that does not contain acTL");
    expect(late.header.complete == 1, "a complete PNG signature was reported as truncated");

    /* An implausible chunk length stops the walk instead of looping on it. */
    unsigned char corrupt[MEDIATYPE_HEAD_BYTES];
    memset(corrupt, 0, sizeof(corrupt));
    memcpy(corrupt, "\x89PNG\r\n\x1a\n", 8);
    corrupt[8] = 0xFF; corrupt[9] = 0xFF; corrupt[10] = 0xFF; corrupt[11] = 0xFF;
    memcpy(corrupt + 12, "acTL", 4);
    MediaProbe bad;
    mediatype_detect("broken.png", corrupt, MEDIATYPE_HEAD_BYTES, &bad);
    expect(bad.format == FMT_PNG, "a corrupt PNG chunk length lost the PNG magic");
    expect(bad.header.animated == 0, "a corrupt chunk length invented animation");

    mediatype_probe_free(&apng);
    mediatype_probe_free(&plain);
    mediatype_probe_free(&late);
    mediatype_probe_free(&bad);
}

/* --------------------------------------------------- T3.3 header vs extension */

static void t3_3_header_beats_extension(void)
{
    config_reset();

    unsigned char head[MEDIATYPE_HEAD_BYTES];
    size_t len = 0;
    MediaProbe p;

    /* A PNG under a .txt name: the bytes decide. */
    static const unsigned char png_sig[8] = { 0x89,'P','N','G',0x0D,0x0A,0x1A,0x0A };
    head_copy(head, png_sig, 8, &len);
    mediatype_detect("holiday.txt", head, len, &p);
    expect(p.format == FMT_PNG && p.kind == KIND_IMAGE,
           "'holiday.txt' holding a PNG was detected as %s / %s",
           mediatype_format_name(p.format), mediatype_kind_name(p.kind));
    expect(p.from_header == 1, "the header did not win over the extension");
    expect(detail_contains(&p, "header wins"), "the description does not mention the extension conflict: %s",
           mediatype_error_text(&p));
    mediatype_probe_free(&p);

    /* The reverse: a JPEG magic inside a .png file. */
    static const unsigned char jpg_sig[3] = { 0xFF, 0xD8, 0xFF };
    head_copy(head, jpg_sig, 3, &len);
    mediatype_detect("photo.png", head, len, &p);
    expect(p.format == FMT_JPG && p.from_header == 1,
           "'photo.png' holding JPEG bytes was detected as %s",
           mediatype_format_name(p.format));
    mediatype_probe_free(&p);

    /* A video header in a file with no media extension at all. */
    static const unsigned char ftyp[12] = { 0,0,0,0x10,'f','t','y','p','i','s','o','m' };
    head_copy(head, ftyp, 12, &len);
    mediatype_detect("stream", head, len, &p);
    expect(p.format == FMT_MP4 && p.kind == KIND_VIDEO,
           "the ftyp box was not detected as video (got %s)",
           mediatype_format_name(p.format));
    mediatype_probe_free(&p);

    /* When the header says nothing, the extension is used. */
    head_text(head, "just some words, no magic", &len);
    mediatype_detect("script.txt", head, len, &p);
    expect(p.format == FMT_TXT && p.from_header == 0,
           "'script.txt' was not attributed to its extension");
    expect(detail_contains(&p, "file extension"),
           "the description does not say the extension decided: %s",
           mediatype_error_text(&p));
    mediatype_probe_free(&p);

    /* Plain text under a media extension: the extension still decides, and the
       description says so - the decoder will produce the real error later. */
    head_text(head, "just some words, no magic", &len);
    mediatype_detect("photo.jpg", head, len, &p);
    expect(p.format == FMT_JPG && p.kind == KIND_IMAGE,
           "'photo.jpg' holding text was detected as %s", mediatype_format_name(p.format));
    expect(detail_contains(&p, "only look like"),
           "the description ignores that the contents are text: %s", mediatype_error_text(&p));
    mediatype_probe_free(&p);

    /* No extension and no magic: the plain-text rule identifies the file. */
    head_text(head, "README contents\n", &len);
    mediatype_detect("README", head, len, &p);
    expect(p.format == FMT_TXT && p.kind == KIND_TEXT && p.from_header == 1,
           "'README' (no extension) was detected as %s", mediatype_format_name(p.format));
    expect(detail_contains(&p, "plain text"),
           "the description does not name the text rule: %s", mediatype_error_text(&p));
    mediatype_probe_free(&p);
}

/* -------------------------------------------------------------- T3.4 unknown */

static void t3_4_unknown_format(void)
{
    config_reset();

    unsigned char head[MEDIATYPE_HEAD_BYTES];
    size_t len = 0;
    unsigned int s = 0x9E3779B9u;
    for (size_t i = 0; i < MEDIATYPE_HEAD_BYTES; ++i) {
        s = s * 1103515245u + 12345u;
        head[i] = (unsigned char)((s >> 16) & 0xFFu);
        if ((i % 7) == 0) head[i] = 0x00;      /* NULs on both parities */
        if (head[i] < 32 && head[i] != 9 && head[i] != 10 && head[i] != 13)
            head[i] = 0x01;                   /* control bytes: not text */
    }

    MediaProbe p;
    int identified = mediatype_detect("mystery.dat", head, MEDIATYPE_HEAD_BYTES, &p);
    expect(identified == 0, "random bytes were identified as %s", mediatype_format_name(p.format));
    expect(p.kind == KIND_UNKNOWN && p.format == FMT_UNKNOWN,
           "the probe guessed %s / %s for an unrecognised file",
           mediatype_kind_name(p.kind), mediatype_format_name(p.format));
    expect(p.detail != NULL && p.detail[0] != '\0',
           "the error view has nothing to show for an unknown file");
    expect(detail_contains(&p, "unrecognised"),
           "the error text is not explicit about an unknown type: %s", mediatype_error_text(&p));
    expect(detail_contains(&p, "dat"),
           "the error text does not name the offending extension: %s", mediatype_error_text(&p));
    expect(p.allowed == 0, "an unknown file is not filtered out");
    expect(mediatype_allowed(&p, 1) == 1,
           "the initial file is filtered out even though it is unknown");
    mediatype_probe_free(&p);

    /* No extension to fall back on: the error says so. */
    mediatype_detect("mystery", head, MEDIATYPE_HEAD_BYTES, &p);
    expect(p.kind == KIND_UNKNOWN, "'mystery' without an extension was detected as %s",
           mediatype_format_name(p.format));
    expect(detail_contains(&p, "no extension"),
           "the error text ignores the missing extension: %s", mediatype_error_text(&p));
    mediatype_probe_free(&p);

    /* XML that is not SVG is not media either. */
    head_text(head, "<?xml version=\"1.0\"?><config><a>1</a></config>", &len);
    mediatype_detect("settings.xml", head, len, &p);
    expect(p.kind == KIND_UNKNOWN, "non-SVG XML was treated as media (%s)",
           mediatype_format_name(p.format));
    expect(detail_contains(&p, "XML"),
           "the error text does not explain the XML case: %s", mediatype_error_text(&p));
    mediatype_probe_free(&p);
}

/* ------------------------------------------------------ T3.5 truncated headers */

static void t3_5_truncated_headers(void)
{
    config_reset();

    unsigned char head[MEDIATYPE_HEAD_BYTES];
    size_t len = 0;
    MediaProbe p;

    /* 3 bytes: the magic is there, the rest of the BMP header is not. */
    head_text(head, "BMx", &len);
    mediatype_detect("truncated.bmp", head, len, &p);
    expect(p.format == FMT_BMP && p.from_header == 1,
           "a 3-byte BMP header was not recognised as BMP");
    expect(p.header.complete == 0, "a 3-byte BMP header was called complete");
    expect(detail_contains(&p, "truncated") && detail_contains(&p, "3 of 26"),
           "the truncation is reported imprecisely: %s", mediatype_error_text(&p));
    mediatype_probe_free(&p);

    /* 6 bytes of GIF: magic yes, logical screen descriptor no. */
    head_text(head, "GIF89a", &len);
    mediatype_detect("truncated.gif", head, len, &p);
    expect(p.format == FMT_GIF, "a 6-byte GIF header lost the GIF magic");
    expect(detail_contains(&p, "6 of 13"),
           "the GIF truncation is wrong: %s", mediatype_error_text(&p));
    mediatype_probe_free(&p);

    /* 1 byte: not even Netpbm's two-byte magic is present, so the extension
       decides - but the header is still reported as truncated. */
    head_text(head, "P", &len);
    mediatype_detect("one_byte.ppm", head, len, &p);
    expect(p.format == FMT_PPM && p.from_header == 0,
           "'one_byte.ppm' was detected as %s", mediatype_format_name(p.format));
    expect(detail_contains(&p, "truncated"),
           "a 1-byte Netpbm file is not reported as truncated: %s", mediatype_error_text(&p));
    mediatype_probe_free(&p);

    /* Empty file, and a header that is exactly the minimum length. */
    memset(head, 0, sizeof(head));
    len = 0;
    mediatype_detect("empty.png", head, 0, &p);
    expect(p.format == FMT_PNG && p.kind == KIND_IMAGE,
           "'empty.png' (no bytes at all) was detected as %s",
           mediatype_format_name(p.format));
    expect(detail_contains(&p, "empty"), "an empty file is not described as empty: %s",
           mediatype_error_text(&p));
    mediatype_probe_free(&p);

    static const unsigned char png_sig[8] = { 0x89,'P','N','G',0x0D,0x0A,0x1A,0x0A };
    head_copy(head, png_sig, 8, &len);
    mediatype_detect("exactly_png.png", head, len, &p);
    expect(p.header.complete == 1, "an 8-byte PNG signature is not a complete PNG header");
    expect(!detail_contains(&p, "truncated"),
           "a complete PNG header was reported truncated: %s", mediatype_error_text(&p));
    mediatype_probe_free(&p);

    /* A one-byte head is bounded by the length it was given, not by 64: only
       byte 0 is inspected, and a lone NUL matches nothing. */
    memset(head, 0, sizeof(head));
    mediatype_detect("tiny.bin", head, 1, &p);
    expect(p.kind == KIND_UNKNOWN, "a 1-byte head invented a media type (%s)",
           mediatype_format_name(p.format));
    mediatype_probe_free(&p);
}

/* ------------------------------------------------- T3.6 disabled categories */

static void t3_6_disabled_categories(void)
{
    config_reset();

    static const unsigned char png_sig[8] = { 0x89,'P','N','G',0x0D,0x0A,0x1A,0x0A };
    static const unsigned char mp4_sig[12] = { 0,0,0,0x10,'f','t','y','p','i','s','o','m' };
    static const unsigned char txt_body[21] = {
        'n','o','t','e','s',' ','a','b','o','u','t',' ','t','h','e',' ','p','h','o','t','o'
    };

    MediaProbe img = {0}, vid = {0}, txt = {0};
    unsigned char head[MEDIATYPE_HEAD_BYTES];
    size_t len = 0;

    head_copy(head, png_sig, sizeof(png_sig), &len);
    reprobe(&img, "holiday.png", head, len);
    head_copy(head, mp4_sig, sizeof(mp4_sig), &len);
    reprobe(&vid, "movie.mp4", head, len);
    head_copy(head, txt_body, sizeof(txt_body), &len);
    reprobe(&txt, "holiday.txt", head, len);

    expect(img.kind == KIND_IMAGE && img.allowed == 1, "images are not enabled by default");
    expect(vid.kind == KIND_VIDEO && vid.allowed == 1, "videos are not enabled by default");
    expect(txt.kind == KIND_TEXT  && txt.allowed == 1, "text is not enabled by default");

    expect(config_set_bool("enable-videos", 0) == 1, "enable-videos could not be turned off");
    head_copy(head, mp4_sig, sizeof(mp4_sig), &len);
    reprobe(&vid, "movie.mp4", head, len);
    expect(vid.allowed == 0, "a video survived the disabled video category");
    expect(mediatype_allowed(&vid, 1) == 1,
           "the initial file was filtered out although videos are disabled");
    head_copy(head, png_sig, sizeof(png_sig), &len);
    reprobe(&img, "holiday.png", head, len);
    expect(img.allowed == 1, "disabling videos also disabled images");
    head_copy(head, txt_body, sizeof(txt_body), &len);
    reprobe(&txt, "holiday.txt", head, len);
    expect(txt.allowed == 1, "disabling videos also disabled text");

    expect(config_set_bool("enable-images", 0) == 1, "enable-images could not be turned off");
    head_copy(head, png_sig, sizeof(png_sig), &len);
    reprobe(&img, "holiday.png", head, len);
    expect(img.allowed == 0, "an image survived the disabled image category");
    expect(mediatype_allowed(&img, 1) == 1, "the initial image was filtered out");

    expect(config_set_bool("enable-text", 0) == 1, "enable-text could not be turned off");
    head_copy(head, txt_body, sizeof(txt_body), &len);
    reprobe(&txt, "holiday.txt", head, len);
    expect(txt.allowed == 0, "text survived the disabled text category");
    expect(mediatype_allowed(&txt, 1) == 1, "the initial text file was filtered out");

    expect(config_set_bool("enable-images", 1) == 1 &&
           config_set_bool("enable-videos", 1) == 1 &&
           config_set_bool("enable-text", 1) == 1,
           "the categories could not be re-enabled");
    head_copy(head, png_sig, sizeof(png_sig), &len);
    reprobe(&img, "holiday.png", head, len);
    expect(img.allowed == 1, "re-enabling images did not restore them");

    mediatype_probe_free(&img);
    mediatype_probe_free(&vid);
    mediatype_probe_free(&txt);
    config_reset();
}

/* -------------------------------------------------- T3.7 the loader registry */

static void t3_7_registry_routing(void)
{
    config_reset();

    expect(loader_count() > 0, "the loader registry is empty");
    expect(loader_registry_consistent() == 1,
           "the registry has a gap or a double claim (%d formats claimed, %d supported)",
           loader_formats_covered(), FMT_COUNT - 1);

    for (int f = 1; f < FMT_COUNT; ++f) {
        const Loader* l = loader_find_format((MediaFormat)f);
        expect(l != NULL, "no handler claims format %s", mediatype_format_name((MediaFormat)f));
        if (l) {
            expect(l->kind == mediatype_kind_of_format((MediaFormat)f),
                   "the handler for %s is kind %s, but the format is %s",
                   mediatype_format_name((MediaFormat)f), mediatype_kind_name(l->kind),
                   mediatype_kind_name(mediatype_kind_of_format((MediaFormat)f)));
            expect(l->name != NULL && l->name[0] != '\0',
                   "the handler for %s has no name", mediatype_format_name((MediaFormat)f));
        }
    }

    expect(loader_find_format(FMT_UNKNOWN) == NULL,
           "unknown formats are routed to a handler");
    expect(loader_find_kind(KIND_UNKNOWN) == NULL,
           "there is a handler for the unknown kind");
    expect(loader_find_kind(KIND_IMAGE) != NULL, "no handler for images");
    expect(loader_find_kind(KIND_TEXT)  != NULL, "no handler for text");
    expect(loader_find_kind(KIND_VIDEO) != NULL, "no handler for video");

    /* Routing a probe goes through the same lookup, so a probe and its handler
       can never disagree. */
    unsigned char head[MEDIATYPE_HEAD_BYTES];
    size_t len = 0;
    head_text(head, "P6\n4 4\n255\n", &len);
    MediaProbe p;
    mediatype_detect("pic.ppm", head, len, &p);
    const Loader* l = loader_for_probe(&p);
    expect(l != NULL && l->kind == KIND_IMAGE,
           "a PPM probe routes to %s", l ? l->name : "nothing");
    mediatype_probe_free(&p);

    /* Adding one struct to the table is all a new format needs: every lookup
       and every capability assertion above is derived from the table, and no
       code path branches on a format name. */
    expect(loader_at(0) == loader_find_format(FMT_BMP),
           "handler 0 does not cover BMP, so routing is not table-driven");
    expect(loader_at(loader_count()) == NULL, "loader_at does not bound-check its index");

    /* One handler per library entry point: formats that share a library but not
       a capability must not share a handler. */
    expect(loader_find_format(FMT_BMP) != loader_find_format(FMT_JPG),
           "bmp and jpg share a handler, so their differing capabilities cannot be encoded");
    expect(loader_find_format(FMT_PSD) != loader_find_format(FMT_TGA),
           "psd and tga share a handler, so their differing capabilities cannot be encoded");
    expect(loader_find_format(FMT_PPM) != loader_find_format(FMT_PGM),
           "ppm and pgm share a handler although they are separate decoders");
}

/* ------------------------------------------- T3.8 capability flags = UI rules */

static void t3_8_handler_capabilities(void)
{
    config_reset();

    const Loader* svg = loader_find_format(FMT_SVG);
    expect(svg != NULL, "no SVG handler");
    if (svg) {
        expect(svg->rasterize_at_zoom == 1, "SVG is not rasterized on the fly");
        expect(svg->keep_full_resolution == 0, "SVG keeps a full-resolution copy in memory");
        expect(svg->preloadable == 0, "SVG is on the preload list");
    }

    const Loader* png = loader_find_format(FMT_PNG);
    expect(png && png->supports_animation == 1, "PNG cannot carry animation");
    expect(png && png->keep_full_resolution == 1, "PNG does not keep the native resolution");
    expect(png && png->preloadable == 1, "PNG is not preloadable");

    const Loader* gif = loader_find_format(FMT_GIF);
    expect(gif && gif->supports_animation == 1, "GIF cannot carry animation");

    const Loader* bmp = loader_find_format(FMT_BMP);
    expect(bmp && bmp->supports_animation == 0, "BMP is flagged as animatable");
    expect(bmp && bmp->supports_thumbnail == 0, "BMP is credited with a thumbnail it cannot have");
    expect(bmp && bmp->preloadable == 1, "still images are not preloadable");

    const Loader* jpg = loader_find_format(FMT_JPG);
    expect(jpg && jpg->supports_thumbnail == 1, "JPEG claims no EXIF thumbnail source");

    const Loader* psd = loader_find_format(FMT_PSD);
    expect(psd && psd->supports_thumbnail == 1, "PSD claims no embedded thumbnail");

    const Loader* tga = loader_find_format(FMT_TGA);
    expect(tga && tga->supports_thumbnail == 0, "TGA is credited with a thumbnail");
    const Loader* ppm = loader_find_format(FMT_PPM);
    expect(ppm && ppm->supports_thumbnail == 0, "PPM is credited with a thumbnail");
    const Loader* pgm = loader_find_format(FMT_PGM);
    expect(pgm && pgm->supports_thumbnail == 0, "PGM is credited with a thumbnail");

    /* There is deliberately no "seekable" flag: every animation and video is
       streamable, and whether frames are cached or re-parsed is the
       "Stream animations" config option, not a per-format property. */
    const Loader* mov = loader_find_format(FMT_MP4);
    expect(mov && mov->supports_animation == 1, "video is not flagged as time-based media");
    expect(mov && mov->supports_thumbnail == 1, "video claims no poster frame");
    expect(mov && mov->keep_full_resolution == 0, "video keeps full frames in memory");
    expect(mov && mov->preloadable == 0, "video is on the preload list");

    const Loader* txt = loader_find_format(FMT_TXT);
    expect(txt && txt->kind == KIND_TEXT, "the text handler has the wrong kind");
    expect(txt && txt->supports_animation == 0, "text is flagged as animated");
    expect(txt && txt->keep_full_resolution == 0, "text keeps a bitmap in memory");

    /* No decoder is wired up yet (that is Phase 4+), and the app says so. */
    for (int i = 0; i < loader_count(); ++i)
        expect(loader_decoder_ready(loader_at(i)) == 0,
               "handler %s reports a ready decoder before Phase 4", loader_at(i)->name);
}

/* --------------------------------------------------- T3.9 real fixture files */

static void t3_9_real_files_from_disk(void)
{
    config_reset();

    static const FileCase cases[] = {
        { "seed8.png",   FMT_PNG, KIND_IMAGE },
        { "seed8.bmp",   FMT_BMP, KIND_IMAGE },
        { "seed8.jpg",   FMT_JPG, KIND_IMAGE },
        { "seed8.ppm",   FMT_PPM, KIND_IMAGE },
        { "seed8.pgm",   FMT_PGM, KIND_IMAGE },
        { "seed8.tga",   FMT_TGA, KIND_IMAGE },
        { "square.svg",  FMT_SVG, KIND_IMAGE },
        { "notes.txt",   FMT_TXT, KIND_TEXT },
        { "clip.mp4",    FMT_MP4, KIND_VIDEO },
        { "clip.mkv",    FMT_MKV, KIND_VIDEO },
        { "clip.avi",    FMT_AVI, KIND_VIDEO },
        { "clip.flv",    FMT_FLV, KIND_VIDEO },
        { "clip.mov",    FMT_MP4, KIND_VIDEO }   /* extension decides: no bytes */
    };

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        char* path = fixture_path(cases[i].name);
        MediaProbe p;
        int ok = mediatype_probe_file(path, &p);
        expect(ok == 1, "could not probe %s: %s", cases[i].name, util_last_error());
        if (ok) {
            expect(p.format == cases[i].want && p.kind == cases[i].kind,
                   "%s probed as %s / %s, expected %s / %s",
                   cases[i].name, mediatype_format_name(p.format),
                   mediatype_kind_name(p.kind),
                   mediatype_format_name(cases[i].want),
                   mediatype_kind_name(cases[i].kind));
            mediatype_probe_free(&p);
        }
        free(path);
    }
}

/* ---------------------------------------------- T3.10 text encodings are text */

static void t3_10_text_encodings(void)
{
    config_reset();

    unsigned char head[MEDIATYPE_HEAD_BYTES];
    size_t len = 0;
    MediaProbe p;

    static const unsigned char utf8_bom[] = { 0xEF, 0xBB, 0xBF,
                                              'B','O','M','-', 'p','r','e','f','i','x','e','d',
                                              ' ','t','e','x','t','\n' };
    head_copy(head, utf8_bom, sizeof(utf8_bom), &len);
    mediatype_detect("with_bom.txt", head, len, &p);
    expect(p.kind == KIND_TEXT, "a UTF-8 BOM file was detected as %s",
           mediatype_format_name(p.format));
    mediatype_probe_free(&p);

    /* UTF-16LE: ASCII letters followed by NULs, NULs all on odd offsets. */
    static const unsigned char u16le[] = { 0xFF,0xFE,'h',0,'e',0,'l',0,'l',0,'o',0 };
    head_copy(head, u16le, sizeof(u16le), &len);
    mediatype_detect("wide.txt", head, len, &p);
    expect(p.kind == KIND_TEXT, "UTF-16LE text was detected as %s",
           mediatype_format_name(p.format));
    mediatype_probe_free(&p);

    static const unsigned char u16be[] = { 0xFE,0xFF,0,'h',0,'e',0,'l',0,'l',0,'o' };
    head_copy(head, u16be, sizeof(u16be), &len);
    mediatype_detect("wide_be.txt", head, len, &p);
    expect(p.kind == KIND_TEXT, "UTF-16BE text was detected as %s",
           mediatype_format_name(p.format));
    mediatype_probe_free(&p);

    /* UTF-32 has NULs on both parities, so only the content rule can recognise
       it: these paths deliberately have no extension to fall back on. */
    static const unsigned char u32le[] = { 'h',0,0,0,'e',0,0,0,'l',0,0,0,'l',0,0,0,'o',0,0,0 };
    head_copy(head, u32le, sizeof(u32le), &len);
    mediatype_detect("wide32le", head, len, &p);
    expect(p.format == FMT_TXT && p.kind == KIND_TEXT,
           "UTF-32LE text was detected as %s", mediatype_format_name(p.format));
    expect(detail_contains(&p, "plain text"),
           "UTF-32LE was not decided by the text rule: %s", mediatype_error_text(&p));
    mediatype_probe_free(&p);

    static const unsigned char u32be[] = { 0,0,0,'h',0,0,0,'e',0,0,0,'l',0,0,0,'o',0,0,0 };
    head_copy(head, u32be, sizeof(u32be), &len);
    mediatype_detect("wide32be", head, len, &p);
    expect(p.format == FMT_TXT && p.kind == KIND_TEXT,
           "UTF-32BE text was detected as %s", mediatype_format_name(p.format));
    mediatype_probe_free(&p);

    /* A form feed is whitespace, not a binary control byte. */
    head_text(head, "page one\r\n\fpage two\r\n", &len);
    mediatype_detect("pagedoc", head, len, &p);
    expect(p.kind == KIND_TEXT, "text containing a form feed was detected as %s",
           mediatype_format_name(p.format));
    mediatype_probe_free(&p);

    /* CRLF and bare CR are still text. */
    head_text(head, "old mac line\014end\015", &len);
    mediatype_detect("old.txt", head, len, &p);
    expect(p.kind == KIND_TEXT, "CR-only text was detected as %s",
           mediatype_format_name(p.format));
    mediatype_probe_free(&p);

    /* UTF-8 above 0x7F stays text. */
    static const unsigned char utf8_accent[] = { 'c','a','f',0xC3,0xA9,' ',
                                                 'n','a',0xC3,0xAF,'v','e','\n' };
    head_copy(head, utf8_accent, sizeof(utf8_accent), &len);
    mediatype_detect("utf8.txt", head, len, &p);
    expect(p.kind == KIND_TEXT, "UTF-8 accented text was detected as %s",
           mediatype_format_name(p.format));
    mediatype_probe_free(&p);

    /* NULs on both parities are not a 16/32-bit encoding: unknown. */
    static const unsigned char mixed[] = { 'a',0,'b',0,0,'c',0,'d' };
    head_copy(head, mixed, sizeof(mixed), &len);
    mediatype_detect("broken.bin", head, len, &p);
    expect(p.kind == KIND_UNKNOWN, "a mixed-parity NUL blob was called %s",
           mediatype_format_name(p.format));
    mediatype_probe_free(&p);

    /* All-NUL content is binary, not an empty text file. */
    memset(head, 0, sizeof(head));
    mediatype_detect("zeros.dat", head, 32, &p);
    expect(p.kind == KIND_UNKNOWN, "32 NUL bytes were called %s",
           mediatype_format_name(p.format));
    mediatype_probe_free(&p);
}

/* ------------------------------------------------ T3.11 unreadable / missing */

static void t3_11_unreadable_file(void)
{
    config_reset();

    MediaProbe p = {0};
    char* missing = heap_join_path(selftest_media_dir(), "does_not_exist.png");
    int ok = mediatype_probe_file(missing, &p);
    expect(ok == 0, "probing a non-existent file reported success");
    expect(util_last_error()[0] != '\0', "the read failure carries no message");
    /* The reason is copied into the probe itself, so the item that failed can
       be described even after another item has touched the global last error. */
    expect(p.kind == KIND_UNKNOWN && p.format == FMT_UNKNOWN,
           "a failed probe claims %s", mediatype_format_name(p.format));
    expect(detail_contains(&p, "could not read"),
           "the failed probe describes nothing: %s", mediatype_error_text(&p));
    mediatype_probe_free(&p);
    free(missing);

    /* An empty file is readable: it is detected by extension and described as
       empty rather than as an error. */
    char* empty = fixture_path("empty.png");
    ok = mediatype_probe_file(empty, &p);
    expect(ok == 1, "an existing empty file could not be probed: %s", util_last_error());
    expect(p.format == FMT_PNG && p.kind == KIND_IMAGE,
           "'empty.png' probed as %s", mediatype_format_name(p.format));
    expect(p.allowed == 1, "the empty PNG is filtered out of the view-order");
    mediatype_probe_free(&p);
    free(empty);
}

void register_phase3_tests(void)
{
    test_register("T3.1",  "every supported format's magic is detected",     t3_1_magic_table);
    test_register("T3.2",  "APNG is animation, plain PNG is not",            t3_2_apng_vs_png);
    test_register("T3.3",  "the header beats the extension",                t3_3_header_beats_extension);
    test_register("T3.4",  "unknown formats report an error, never crash",   t3_4_unknown_format);
    test_register("T3.5",  "empty and truncated headers are described",      t3_5_truncated_headers);
    test_register("T3.6",  "disabled media categories filter files",         t3_6_disabled_categories);
    test_register("T3.7",  "the loader registry routes every format once",   t3_7_registry_routing);
    test_register("T3.8",  "handler capabilities encode the UI rules",       t3_8_handler_capabilities);
    test_register("T3.9",  "real fixture files probe from disk",             t3_9_real_files_from_disk);
    test_register("T3.10", "text encodings are all detected as text",        t3_10_text_encodings);
    test_register("T3.11", "an unreadable file is reported, not crashed on", t3_11_unreadable_file);
}
