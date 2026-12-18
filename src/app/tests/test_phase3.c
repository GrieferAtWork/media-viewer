#include "../definc.h"
//

#include "test_phase3.h"
#include "test_core.h"
#include "fixtures.h"

#include <stdio.h>
#include <string.h>

#include "../mediatype.h"
#include "../loader.h"
#include "../stream.h"
#include "../config.h"
#include "../vieworder.h"
#include "../util.h"

/* Phase 3 tests are almost entirely pure unit tests: a 64-byte header plus a
   path, no file I/O and no window. Only T3.8, T3.10, T3.12 and T3.13 touch the
   fixture files. */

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

static bool detail_contains(const MediaProbe* p, const char* needle)
{
    const char* d = mediatype_error_text(p);
    return d != NULL && strstr(d, needle) != NULL;
}

/* How often the error text mentions the needle. */
static int detail_count(const MediaProbe* p, const char* needle)
{
    const char* d = mediatype_error_text(p);
    int n = 0;
    if (!d) return 0;
    while ((d = strstr(d, needle)) != NULL) { ++n; d += strlen(needle); }
    return n;
}

/* mediatype_detect zero-initialises the probe, so a probe reused for a second
   detection must be freed first; this helper keeps that discipline explicit. */
static void reprobe(MediaProbe* p, const char* path,
                    const unsigned char* head, size_t len)
{
    mediatype_probe_fini(p);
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
    require_fixture_notes_txt();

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
    static const unsigned char mkv_head[]  = { 0x1A,0x45,0xDF,0xA3, 0x84,0x42,0x82,0x84,
                                               'm','a','t','r','o','s','k','a' };
    static const unsigned char avi_head[]  = { 'R','I','F','F', 0x20,0,0,0, 'A','V','I',' ' };
    static const unsigned char flv_head[]  = { 'F','L','V', 1,0, 0,0,0x40 };
    static const unsigned char asf_head[]  = { 0x30,0x26,0xB2,0x75, 0x8E,0x66,0xCF,0x11,
                                               0xA6,0xD9,0x00,0xAA,0x00,0x62,0xCE,0x6C };
    static const unsigned char mpg_head[]  = { 0x00,0x00,0x01,0xBA, 0x02,0x00,0x20,0x13,
                                               0xFF,0xFF,0xE0,0x18 };
    static const unsigned char ogg_head[]  = { 'O','g','g','S', 0x00,0x00, 0x01,0x00,
                                               0x00,0x00,0x00,0x00, 0x1A,0x4B,0xC3,0x77 };
    static const unsigned char webp_head[] = { 'R','I','F','F', 0x2A,0x00,0x00,0x00,
                                               'W','E','B','P', 'V','P','8',' ' };
    static const unsigned char ts_head[]   = { 0x47,0x40,0x11,0x10, 0x00,0x42,0xF0,0x25 };
    static const unsigned char ico_head[]  = { 0,0, 1,0, 3,0, 0x10,0x10, 0,0,
                                               0x40,0,0,0, 0x16,0,0,0 };
    static const unsigned char cursor_head[] = { 0,0, 2,0, 1,0, 0x10,0x10 };
    static const char         txt_head[]   = "The quick brown fox jumps\n";
    /* Fuji RAF: the magic alone is enough for LibRaw's identify(). */
    static const unsigned char raf_head[]  = { 'F','U','J','I','F','I','L','M',
                                               0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,
                                               0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,
                                               0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,
                                               0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0 };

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
        { "movie.flv",   flv_head,  sizeof(flv_head),  FMT_FLV, KIND_VIDEO },
        { "movie.webm",  mkv_head,  sizeof(mkv_head),  FMT_MKV, KIND_VIDEO },
        { "movie.m4v",   mp4_head,  sizeof(mp4_head),  FMT_MP4, KIND_VIDEO },
        { "movie.wmv",   asf_head,  sizeof(asf_head),  FMT_ASF, KIND_VIDEO },
        { "movie.mpg",   mpg_head,  sizeof(mpg_head),  FMT_MPEG, KIND_VIDEO },
        { "movie.ogv",   ogg_head,  sizeof(ogg_head),  FMT_OGG, KIND_VIDEO },
        { "shot.webp",   webp_head, sizeof(webp_head), FMT_WEBP, KIND_IMAGE },
        /* MPEG-TS has no signature inside 64 bytes: 188-byte packets put the
           sync byte too far apart, so only the extension identifies it. */
        { "stream.m2ts", ts_head,   sizeof(ts_head),   FMT_MPEGTS, KIND_VIDEO },
        { "shell.ico",   ico_head,  sizeof(ico_head),  FMT_ICO, KIND_IMAGE },
        { "shot.nef",    raf_head,  sizeof(raf_head),  FMT_RAW, KIND_IMAGE }
    };

    for (size_t i = 0; i < countof(cases); ++i) {
        unsigned char head[MEDIATYPE_HEAD_BYTES];
        size_t len = 0;
        head_copy(head, cases[i].head, cases[i].len, &len);

        MediaProbe p;
        bool identified = mediatype_detect(cases[i].path, head, len, &p);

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
        mediatype_probe_fini(&p);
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
        mediatype_probe_fini(&p);

        head_text(head, "P2\n4 4\n255\n0 128\n", &len);
        mediatype_detect("ascii.pgm", head, len, &p);
        expect(p.format == FMT_PGM && p.kind == KIND_IMAGE,
               "ASCII PGM (P2) detected as %s", mediatype_format_name(p.format));
        expect(detail_contains(&p, "'P2'"),
               "the P2 description does not name the magic that matched: %s",
               mediatype_error_text(&p));
        mediatype_probe_fini(&p);

        head_text(head, "P1\n4 4\n0 1 0 1\n", &len);
        mediatype_detect("bitmap.pbm", head, len, &p);
        expect(p.kind == KIND_UNKNOWN, "PBM (P1) was detected as %s",
               mediatype_format_name(p.format));
        expect(detail_contains(&p, "PBM"),
               "the PBM rejection does not say why: %s", mediatype_error_text(&p));
        mediatype_probe_fini(&p);

        /* The PBM rejection is decisive: a '.ppm' name cannot rescue a file
           the header has already identified as an unsupported bitmap. */
        head_text(head, "P4\n4 4\n\x88\x11\n", &len);
        mediatype_detect("bitmap.ppm", head, len, &p);
        expect(p.kind == KIND_UNKNOWN && p.from_header,
               "a '.ppm' extension rescued a binary PBM bitmap");
        mediatype_probe_fini(&p);
    }

    /* Camera raw: LibRaw's identify() decides. A magic it recognises is
       conclusive; plain binary filler is not a raw format. */
    {
        unsigned char head[MEDIATYPE_HEAD_BYTES];
        size_t len = 0;
        MediaProbe p;

        head_copy(head, raf_head, sizeof(raf_head), &len);
        mediatype_detect("shot.RAF", head, len, &p);
        expect(p.format == FMT_RAW && p.kind == KIND_IMAGE && p.from_header,
               "a LibRaw-recognised raw header detected as %s",
               mediatype_format_name(p.format));
        expect(detail_contains(&p, "LibRaw"),
               "the raw description does not name the library: %s",
               mediatype_error_text(&p));
        mediatype_probe_fini(&p);

        memset(head, 0, sizeof(head));
        mediatype_detect("filler.bin", head, MEDIATYPE_HEAD_BYTES, &p);
        expect(p.format != FMT_RAW, "zero filler detected as raw");
        mediatype_probe_fini(&p);

        head_copy(head, bmp_head, sizeof(bmp_head), &len);
        mediatype_detect("photo.bmp", head, len, &p);
        expect(p.format == FMT_BMP, "a BMP header was taken for raw: %s",
               mediatype_format_name(p.format));
        mediatype_probe_fini(&p);
    }

    /* An icon directory is a 4-byte signature: 00 00 then type 1. A cursor
       (type 2) needs its entry count too: a raw TGA header starts with the same
       four bytes, so a type-2 match without a count is not decisive. */
    {
        unsigned char head[MEDIATYPE_HEAD_BYTES];
        size_t len = 0;
        MediaProbe p;

        head_copy(head, cursor_head, sizeof(cursor_head), &len);
        mediatype_detect("pointer.ico", head, len, &p);
        expect(p.format == FMT_CUR && p.kind == KIND_IMAGE && p.from_header,
               "a cursor header named '.ico' detected as %s", mediatype_format_name(p.format));
        expect(detail_contains(&p, "cursor header 00 00 02 00"),
               "the cursor detection does not name the header: %s", mediatype_error_text(&p));
        mediatype_probe_fini(&p);

        head_copy(head, cursor_head, 4, &len);
        mediatype_detect("pointer.cur", head, len, &p);
        expect(p.format == FMT_CUR && !p.header.conclusive,
               "a 4-byte cursor head was treated as conclusive");
        expect(detail_contains(&p, "truncated"),
               "the short cursor head is not reported as truncated: %s",
               mediatype_error_text(&p));
        mediatype_probe_fini(&p);
    }

    /* TGA has no magic: the sniff is structural. Type 11 (RLE greyscale) is a
       valid TGA, and a colormap flag bigger than 1 is not. */
    {
        unsigned char head[MEDIATYPE_HEAD_BYTES];
        size_t len = 0;
        MediaProbe p;

        unsigned char rle[18] = { 0 };
        rle[2]  = 11;            /* greyscale, RLE */
        rle[12] = 8;             /* width */
        rle[14] = 8;             /* height */
        rle[16] = 8;             /* bpp */
        head_copy(head, rle, sizeof(rle), &len);
        mediatype_detect("grey.rle", head, len, &p);
        expect(p.format == FMT_TGA && p.kind == KIND_IMAGE,
               "RLE greyscale TGA (type 11) detected as %s",
               mediatype_format_name(p.format));
        mediatype_probe_fini(&p);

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
        mediatype_probe_fini(&p);

        /* The paths below carry no media extension on purpose: the sniff is
           tested on its own, without the extension as a fallback. */

        /* Image type 8 (RLE colormap) does not exist in the TrueVision
           format: only 1, 2, 3, 9, 10 and 11 are decodable. */
        unsigned char t8[18] = { 0 };
        t8[1] = 1;               /* colormap present */
        t8[2] = 8;               /* RLE colormap */
        t8[5] = 1;               /* palette size 256 */
        t8[7] = 8;               /* palette entry bits */
        t8[12] = 8; t8[14] = 8; t8[16] = 8;
        head_copy(head, t8, sizeof(t8), &len);
        mediatype_detect("image_type_8", head, len, &p);
        expect(p.kind == KIND_UNKNOWN,
               "TGA image type 8 was read as %s", mediatype_format_name(p.format));
        mediatype_probe_fini(&p);

        /* A paletted image indexes one byte per pixel: a colormap with 24 bpp
           is self-contradictory and is not accepted. */
        unsigned char wide[18] = { 0 };
        wide[1] = 1; wide[2] = 1; wide[5] = 1; wide[7] = 8;
        wide[12] = 8; wide[14] = 8; wide[16] = 24;
        head_copy(head, wide, sizeof(wide), &len);
        mediatype_detect("palette_24bpp", head, len, &p);
        expect(p.kind == KIND_UNKNOWN,
               "a paletted TGA with 24 bits per pixel was read as %s",
               mediatype_format_name(p.format));
        mediatype_probe_fini(&p);

        /* A header with no size is a shape, not an image. */
        unsigned char zero[18] = { 0 };
        zero[2] = 2; zero[16] = 24;
        head_copy(head, zero, sizeof(zero), &len);
        mediatype_detect("zero_sized", head, len, &p);
        expect(p.kind == KIND_UNKNOWN,
               "a 0 x 0 TGA header was read as %s", mediatype_format_name(p.format));
        mediatype_probe_fini(&p);

        /* A paletted TGA (indexed, 8 bpp, 8-bit palette) is a valid TGA. */
        unsigned char pal[18] = { 0 };
        pal[1] = 1; pal[2] = 1; pal[5] = 1; pal[7] = 8;
        pal[12] = 8; pal[14] = 8; pal[16] = 8;
        head_copy(head, pal, sizeof(pal), &len);
        mediatype_detect("indexed", head, len, &p);
        expect(p.format == FMT_TGA && p.kind == KIND_IMAGE,
               "a paletted TGA was read as %s", mediatype_format_name(p.format));
        expect(detail_contains(&p, "structurally valid TGA header"),
               "the TGA description is not usable: %s", mediatype_error_text(&p));
        mediatype_probe_fini(&p);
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

    /* Every container FFmpeg demuxes has its canonical extensions in the table. */
    static const struct { const char* name; MediaFormat want; } ext_cases[] = {
        { "clip.webm",    FMT_MKV },  { "stereo.mk3d", FMT_MKV },
        { "clip.m4v",     FMT_MP4 },  { "phone.3gp",   FMT_MP4 },
        { "phone.3g2",    FMT_MP4 },
        { "clip.wmv",     FMT_ASF },  { "clip.asf",    FMT_ASF },
        { "clip.mpg",     FMT_MPEG }, { "disc.vob",    FMT_MPEG },
        { "broadcast.m2ts", FMT_MPEGTS }, { "broadcast.ts", FMT_MPEGTS },
        { "clip.ogv",     FMT_OGG }
    };
    for (size_t i = 0; i < countof(ext_cases); ++i) {
        expect(mediatype_format_from_extension(ext_cases[i].name) == ext_cases[i].want,
               "'%s' is not routed to %s", ext_cases[i].name,
               mediatype_format_name(ext_cases[i].want));
    }

    /* JPEG aliases: same container, different spelling. */
    static const char* jpg_aliases[] = {
        "photo.jpe", "photo.jif", "photo.jfif", "photo.jfi"
    };
    for (size_t i = 0; i < countof(jpg_aliases); ++i) {
        expect(mediatype_format_from_extension(jpg_aliases[i]) == FMT_JPG,
               "'%s' is not routed to jpg", jpg_aliases[i]);
    }
}

/* --------------------------------------------------- T3.2 header vs extension */

static void t3_2_header_beats_extension(void)
{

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
    expect(p.from_header, "the header did not win over the extension");
    expect(detail_contains(&p, "header wins"), "the description does not mention the extension conflict: %s",
           mediatype_error_text(&p));
    mediatype_probe_fini(&p);

    /* The reverse: a JPEG magic inside a .png file. */
    static const unsigned char jpg_sig[3] = { 0xFF, 0xD8, 0xFF };
    head_copy(head, jpg_sig, 3, &len);
    mediatype_detect("photo.png", head, len, &p);
    expect(p.format == FMT_JPG && p.from_header,
           "'photo.png' holding JPEG bytes was detected as %s",
           mediatype_format_name(p.format));
    mediatype_probe_fini(&p);

    /* A video header in a file with no media extension at all. */
    static const unsigned char ftyp[12] = { 0,0,0,0x10,'f','t','y','p','i','s','o','m' };
    head_copy(head, ftyp, 12, &len);
    mediatype_detect("stream", head, len, &p);
    expect(p.format == FMT_MP4 && p.kind == KIND_VIDEO,
           "the ftyp box was not detected as video (got %s)",
           mediatype_format_name(p.format));
    mediatype_probe_fini(&p);

    /* When the header says nothing, the extension is used. */
    head_text(head, "just some words, no magic", &len);
    mediatype_detect("script.txt", head, len, &p);
    expect(p.format == FMT_TXT && !p.from_header,
           "'script.txt' was not attributed to its extension");
    expect(detail_contains(&p, "file extension"),
           "the description does not say the extension decided: %s",
           mediatype_error_text(&p));
    mediatype_probe_fini(&p);

    /* Plain text under a media extension: the extension still decides, and the
       description says so - the decoder will produce the real error later. */
    head_text(head, "just some words, no magic", &len);
    mediatype_detect("photo.jpg", head, len, &p);
    expect(p.format == FMT_JPG && p.kind == KIND_IMAGE,
           "'photo.jpg' holding text was detected as %s", mediatype_format_name(p.format));
    expect(detail_contains(&p, "only look like"),
           "the description ignores that the contents are text: %s", mediatype_error_text(&p));
    mediatype_probe_fini(&p);

    /* MPEG-TS is the only format whose signature the head cannot see - its sync
       byte sits 188 bytes in - so there plainly-text content outweighs the
       extension: 'app.ts' is TypeScript, not a transport stream. */
    head_text(head, "export const flag = true;\n", &len);
    mediatype_detect("app.ts", head, len, &p);
    expect(p.format == FMT_TXT && p.kind == KIND_TEXT,
           "'app.ts' holding source text was detected as %s / %s",
           mediatype_format_name(p.format), mediatype_kind_name(p.kind));
    expect(detail_contains(&p, "the contents are plain text"),
           "the description does not say why '.ts' was ignored: %s",
           mediatype_error_text(&p));
    mediatype_probe_fini(&p);

    /* A transport stream keeps its extension: its head is binary. */
    static const unsigned char ts_sig[8] = { 0x47,0x40,0x11,0x10,0x00,0x42,0xF0,0x25 };
    head_copy(head, ts_sig, sizeof(ts_sig), &len);
    mediatype_detect("stream.ts", head, len, &p);
    expect(p.format == FMT_MPEGTS && p.kind == KIND_VIDEO,
           "'stream.ts' was detected as %s / %s",
           mediatype_format_name(p.format), mediatype_kind_name(p.kind));
    mediatype_probe_fini(&p);

    /* No extension and no magic: the plain-text rule identifies the file. */
    head_text(head, "README contents\n", &len);
    mediatype_detect("README", head, len, &p);
    expect(p.format == FMT_TXT && p.kind == KIND_TEXT && p.from_header,
           "'README' (no extension) was detected as %s", mediatype_format_name(p.format));
    expect(detail_contains(&p, "plain text"),
           "the description does not name the text rule: %s", mediatype_error_text(&p));
    mediatype_probe_fini(&p);
}

/* -------------------------------------------------------------- T3.3 unknown */

static void t3_3_unknown_format(void)
{
    require_fixture_mystery_dat();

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
    bool identified = mediatype_detect("mystery.dat", head, MEDIATYPE_HEAD_BYTES, &p);
    expect(!identified, "random bytes were identified as %s", mediatype_format_name(p.format));
    expect(p.kind == KIND_UNKNOWN && p.format == FMT_UNKNOWN,
           "the probe guessed %s / %s for an unrecognised file",
           mediatype_kind_name(p.kind), mediatype_format_name(p.format));
    expect(p.detail != NULL && p.detail[0] != '\0',
           "the error view has nothing to show for an unknown file");
    expect(detail_contains(&p, "unrecognised"),
           "the error text is not explicit about an unknown type: %s", mediatype_error_text(&p));
    expect(detail_contains(&p, "dat"),
           "the error text does not name the offending extension: %s", mediatype_error_text(&p));
    mediatype_probe_fini(&p);

    /* No extension to fall back on: the error says so. */
    mediatype_detect("mystery", head, MEDIATYPE_HEAD_BYTES, &p);
    expect(p.kind == KIND_UNKNOWN, "'mystery' without an extension was detected as %s",
           mediatype_format_name(p.format));
    expect(detail_contains(&p, "no extension"),
           "the error text ignores the missing extension: %s", mediatype_error_text(&p));
    mediatype_probe_fini(&p);

    /* XML that is not SVG is not media either. */
    head_text(head, "<?xml version=\"1.0\"?><config><a>1</a></config>", &len);
    mediatype_detect("settings.xml", head, len, &p);
    expect(p.kind == KIND_UNKNOWN, "non-SVG XML was treated as media (%s)",
           mediatype_format_name(p.format));
    expect(detail_contains(&p, "XML"),
           "the error text does not explain the XML case: %s", mediatype_error_text(&p));
    mediatype_probe_fini(&p);
}

/* ------------------------------------------------------ T3.4 truncated headers */

static void t3_4_truncated_headers(void)
{
    require_fixture_empty_png();
    require_fixture_one_byte_ppm();

    unsigned char head[MEDIATYPE_HEAD_BYTES];
    size_t len = 0;
    MediaProbe p;

    /* 3 bytes: "BM" is not enough to call the file binary, so the extension
       decides - but the header is still reported as truncated. */
    head_text(head, "BMx", &len);
    mediatype_detect("truncated.bmp", head, len, &p);
    expect(p.format == FMT_BMP && !p.from_header,
           "a 3-byte 'BM' head was treated as a conclusive BMP signature");
    expect(p.header.format == FMT_TXT && !p.header.conclusive,
           "a head of printable ASCII was read as the conclusive format %s",
           mediatype_format_name(p.header.format));
    expect(detail_contains(&p, "truncated") && detail_contains(&p, "3 of 26"),
           "the truncation is reported imprecisely: %s", mediatype_error_text(&p));
    mediatype_probe_fini(&p);

    /* A head that really is binary: the magic is there, the rest of the BMP
       header is not. */
    static const unsigned char short_bmp[3] = { 'B','M', 0x04 };
    head_copy(head, short_bmp, sizeof(short_bmp), &len);
    mediatype_detect("cut.bmp", head, len, &p);
    expect(p.format == FMT_BMP && p.from_header,
           "a real (truncated) BMP signature was not trusted: %s",
           mediatype_error_text(&p));
    expect(detail_contains(&p, "3 of 26"),
           "the BMP truncation is wrong: %s", mediatype_error_text(&p));
    mediatype_probe_fini(&p);

    /* 6 bytes of GIF: magic yes, logical screen descriptor no. */
    static const unsigned char short_gif[8] = { 'G','I','F','8','9','a', 8, 0 };
    head_copy(head, short_gif, sizeof(short_gif), &len);
    mediatype_detect("truncated.gif", head, len, &p);
    expect(p.format == FMT_GIF && p.from_header,
           "a 6-byte GIF header lost the GIF magic");
    expect(detail_contains(&p, "8 of 13"),
           "the GIF truncation is wrong: %s", mediatype_error_text(&p));
    mediatype_probe_fini(&p);

    /* 3 bytes of an icon directory: the fourth byte of the signature is missing,
       so the extension decides and the header is reported as truncated. */
    static const unsigned char short_ico[3] = { 0x00, 0x00, 0x01 };
    head_copy(head, short_ico, sizeof(short_ico), &len);
    mediatype_detect("cut.ico", head, len, &p);
    expect(p.format == FMT_ICO && !p.from_header,
           "a 3-byte icon head was read as a conclusive signature");
    expect(detail_contains(&p, "3 of 4"),
           "the icon truncation is wrong: %s", mediatype_error_text(&p));
    mediatype_probe_fini(&p);

    /* 1 byte: not even Netpbm's two-byte magic is present, so the extension
       decides - but the header is still reported as truncated. */
    head_text(head, "P", &len);
    mediatype_detect("one_byte.ppm", head, len, &p);
    expect(p.format == FMT_PPM && !p.from_header,
           "'one_byte.ppm' was detected as %s", mediatype_format_name(p.format));
    expect(detail_contains(&p, "truncated"),
           "a 1-byte Netpbm file is not reported as truncated: %s", mediatype_error_text(&p));
    mediatype_probe_fini(&p);

    /* Empty file, and a header that is exactly the minimum length. */
    memset(head, 0, sizeof(head));
    len = 0;
    mediatype_detect("empty.png", head, 0, &p);
    expect(p.format == FMT_PNG && p.kind == KIND_IMAGE,
           "'empty.png' (no bytes at all) was detected as %s",
           mediatype_format_name(p.format));
    expect(detail_contains(&p, "empty"), "an empty file is not described as empty: %s",
           mediatype_error_text(&p));
    mediatype_probe_fini(&p);

    static const unsigned char png_sig[8] = { 0x89,'P','N','G',0x0D,0x0A,0x1A,0x0A };
    head_copy(head, png_sig, 8, &len);
    mediatype_detect("exactly_png.png", head, len, &p);
    expect(!detail_contains(&p, "truncated"),
           "a complete PNG header was reported truncated: %s", mediatype_error_text(&p));
    mediatype_probe_fini(&p);

    /* A one-byte head is bounded by the length it was given, not by 64: only
       byte 0 is inspected, and a lone NUL matches nothing. */
    memset(head, 0, sizeof(head));
    mediatype_detect("tiny.bin", head, 1, &p);
    expect(p.kind == KIND_UNKNOWN, "a 1-byte head invented a media type (%s)",
           mediatype_format_name(p.format));
    mediatype_probe_fini(&p);
}

/* ----------------------------------------- T3.5 the view-order pattern */

static void t3_5_view_order_pattern(void)
{
    Config* cfg = app_config(test_app());

    /* The default pattern lists every extension the format table supports. */
    for (int i = 0; i < test_mediatype_supported_extension_count(); ++i) {
        const char* ext = test_mediatype_supported_extension(i);
        char* name = heap_format("file.%s", ext);
        expect(vo_name_matches(cfg, name),
               "the default pattern does not match 'file.%s'", ext);
        free(name);
    }

    expect(vo_name_matches(cfg, "notes.md"),
           "the default pattern does not match 'notes.md'");
    expect(!vo_name_matches(cfg, "notes.zzz"),
           "the default pattern matches 'notes.zzz', an unsupported extension");
    expect(vo_name_matches(cfg, "HOLIDAY.PNG"),
           "the pattern is case-sensitive: 'HOLIDAY.PNG' did not match");

    /* Wildcards: '*' is any run of characters, '?' exactly one. */
    expect(config_set(cfg, "view-order-pattern", "holiday*"), "the wildcard pattern was rejected");
    expect(vo_name_matches(cfg, "Holiday.jpg"), "'holiday*' does not match 'Holiday.jpg'");
    expect(!vo_name_matches(cfg, "other.jpg"), "'holiday*' matches 'other.jpg'");

    expect(config_set(cfg, "view-order-pattern", "?.png"), "'?.png' was rejected");
    expect(vo_name_matches(cfg, "a.png"), "'?.png' does not match 'a.png'");
    expect(!vo_name_matches(cfg, "ab.png"), "'?.png' matches 'ab.png'");

    /* Several items, whitespace between them ignored. */
    expect(config_set(cfg, "view-order-pattern", "*.jpg; *.txt"),
           "the pattern '*.jpg; *.txt' was rejected");
    expect(vo_name_matches(cfg, "holiday.jpg"), "'holiday.jpg' is out of the view-order");
    expect(vo_name_matches(cfg, "holiday.TXT"), "'holiday.TXT' is out of the view-order");
    expect(!vo_name_matches(cfg, "movie.mp4"), "movie.mp4 passed a pattern that does not name it");

    /* A wildcard matches the whole name, not a stretch of it. */
    expect(config_set(cfg, "view-order-pattern", "*.jpg"), "'*.jpg' was rejected");
    expect(!vo_name_matches(cfg, "holiday.jpg.txt"), "'*.jpg' matches the name 'holiday.jpg.txt'");

    /* The filter looks at the name only: what the file holds is decided when it
       is opened, not here. */
    expect(config_set(cfg, "view-order-pattern", "*.dat"), "'*.dat' was rejected");
    expect(vo_name_matches(cfg, "notes.dat"), "'*.dat' does not match 'notes.dat'");

    /* An empty pattern is not a value: the previous one stays in effect. */
    expect(!config_set(cfg, "view-order-pattern", ""), "an empty pattern was accepted");
    expect(cfg->view_order_pattern && strcmp(cfg->view_order_pattern, "*.dat") == 0,
           "the rejected pattern changed the value to '%s'",
           cfg->view_order_pattern ? cfg->view_order_pattern : "");
}

/* -------------------------------------------------- T3.6 the loader registry */

static void t3_6_registry_routing(void)
{

    for (MediaFormat f = 1; f < FMT_COUNT; ++f) {
        const Loader* l = loader_find_format(f);
        expect(l != NULL, "no handler claims format %s", mediatype_format_name(f));
        if (l) {
            expect(l->kind == mediatype_kind_of_format(f),
                   "the handler for %s is kind %s, but the format is %s",
                   mediatype_format_name(f), mediatype_kind_name(l->kind),
                   mediatype_kind_name(mediatype_kind_of_format(f)));
            expect(l->name != NULL && l->name[0] != '\0',
                   "the handler for %s has no name", mediatype_format_name(f));
        }
    }

    expect(loader_is_text(loader_find_format(FMT_TXT)),
           "txt is not routed to a text handler");

    expect(loader_find_format(FMT_UNKNOWN) == NULL,
           "unknown formats are routed to a handler");

    /* Routing a probe goes through the same lookup, so a probe and its handler
       can never disagree. */
    unsigned char head[MEDIATYPE_HEAD_BYTES];
    size_t len = 0;
    head_text(head, "P6\n4 4\n255\n", &len);
    MediaProbe p;
    mediatype_detect("pic.ppm", head, len, &p);
    const Loader* l = loader_find_format(p.format);
    expect(l != NULL && l->kind == KIND_IMAGE,
           "a PPM probe routes to %s", l ? l->name : "nothing");
    mediatype_probe_fini(&p);

    /* Formats that share a library but not a capability must not share a handler. */
    expect(loader_find_format(FMT_BMP) != loader_find_format(FMT_JPG),
           "bmp and jpg share a handler, so their differing capabilities cannot be encoded");
    expect(loader_find_format(FMT_PSD) != loader_find_format(FMT_TGA),
           "psd and tga share a handler, so their differing capabilities cannot be encoded");
    expect(loader_find_format(FMT_PPM) != loader_find_format(FMT_PGM),
           "ppm and pgm share a handler although they are separate decoders");
}

/* ------------------------------------- T3.7 capabilities are entry points */

static void t3_7_handler_capabilities(void)
{
    /* A handler's capabilities are the entry points it declares: no `next`
       means no animation, no `raster` means no raster on the fly, and a handler
       with neither `first` nor `raster` cannot decode anything at all. */

    /* Compiled-in decoders: stb (bmp, jpg, tga, psd, ppm, pgm). */
    static const MediaFormat wired[] = {
        FMT_BMP, FMT_JPG, FMT_TGA, FMT_PSD, FMT_PPM, FMT_PGM
    };
    for (int i = 0; i < (int)countof(wired); ++i) {
        const Loader* l = loader_find_format(wired[i]);
        expect(l != NULL, "no handler for %s", mediatype_format_name(wired[i]));
        if (!l) continue;

        expect(l->open && l->close && l->first,
               "the %s handler is missing part of its frame path",
               mediatype_format_name(wired[i]));
        expect(loader_decoder_ready(l),
               "%s is not reported as decodable", mediatype_format_name(wired[i]));
        expect(!loader_is_animated(l),
               "%s declares a frame sequence it cannot walk",
               mediatype_format_name(wired[i]));
        expect(l->seek == NULL,
              "%s declares frame seeking it does not implement",
              mediatype_format_name(wired[i]));
        expect(l->raster == NULL,
              "%s declares zoom rasterization it does not implement",
              mediatype_format_name(wired[i]));
    }

    /* libpng walks APNG frames; a still PNG hands out exactly one. */
    const Loader* png = loader_find_format(FMT_PNG);
    expect(png && loader_decoder_ready(png), "the libpng handler has no decoder");
    expect(png && png->next, "the libpng handler cannot walk frames");
    expect(png && png->seek, "the libpng handler cannot seek by frame index");
    expect(png && png->raster == NULL, "the libpng handler declares zoom rasterization");

    /* gif walks its frames and addresses them by index. */
    const Loader* gif = loader_find_format(FMT_GIF);
    expect(gif && loader_decoder_ready(gif), "the gif handler has no decoder");
    expect(gif && gif->next, "the gif handler cannot walk frames");
    expect(gif && gif->seek, "the gif handler cannot seek by frame index");
    expect(gif && gif->load == NULL, "the gif handler promises a preview it has none of");

    /* an icon walks its directory entries and addresses them by index. */
    const Loader* ico = loader_find_format(FMT_ICO);
    expect(ico && loader_decoder_ready(ico), "the icon handler has no decoder");
    expect(ico && ico->next, "the icon handler cannot walk its entries");
    expect(ico && ico->seek, "the icon handler cannot seek by entry index");
    expect(ico && ico->load == NULL, "the icon handler promises a preview it has none of");

    /* nanosvg rasterizes per paint: no frame path, no seeking. */
    const Loader* svg = loader_find_format(FMT_SVG);
    expect(svg && loader_decoder_ready(svg), "the nanosvg handler has no decoder");
    expect(svg && svg->first == NULL && svg->next == NULL && svg->seek == NULL,
           "the nanosvg handler declares a frame path");
    expect(svg && svg->raster != NULL, "the nanosvg handler has no raster entry");

    /* Registered but not yet decoded: the video containers. */
    static const MediaFormat unwired[] = {
        FMT_MP4, FMT_MKV, FMT_AVI, FMT_FLV
    };
    for (int i = 0; i < (int)countof(unwired); ++i) {
        const Loader* l = loader_find_format(unwired[i]);
        expect(l != NULL, "no handler for %s", mediatype_format_name(unwired[i]));
        if (l) {
            expect(!loader_decoder_ready(l),
                   "%s reports a decoder that is not compiled in",
                   mediatype_format_name(unwired[i]));
            expect(!loader_is_animated(l),
                   "%s reports animation without a decoder",
                   mediatype_format_name(unwired[i]));
        }
    }

    /* Text has no stream context: its handler carries only the text entry point. */
    const Loader* txt = loader_find_format(FMT_TXT);
    expect(txt && txt->text, "the txt handler has no text entry point");
    expect(txt && !txt->open && !txt->close && !txt->first && !txt->raster,
           "the txt handler declares a decoder it does not have");
    expect(loader_decoder_ready(txt), "txt is not reported as decodable");
}

/* --------------------------------------------------- T3.8 real fixture files */

static void t3_8_real_files_from_disk(void)
{
    require_fixture_clip_avi();
    require_fixture_clip_flv();
    require_fixture_clip_mkv();
    require_fixture_clip_mp4();
    require_fixture_container_m2ts();
    require_fixture_container_m4v();
    require_fixture_container_mpg();
    require_fixture_container_ogv();
    require_fixture_container_webm();
    require_fixture_container_wmv();
    require_fixture_extension_only_mov();
    require_fixture_icon3_ico();
    require_fixture_notes_txt();
    require_fixture_seed8_bmp();
    require_fixture_seed8_jpg();
    require_fixture_seed8_pgm();
    require_fixture_seed8_png();
    require_fixture_seed8_ppm();
    require_fixture_seed8_tga();
    require_fixture_square_svg();
    require_fixture_webp_still_webp();

    static const FileCase cases[] = {
        { "seed8.png",   FMT_PNG, KIND_IMAGE },
        { "seed8.bmp",   FMT_BMP, KIND_IMAGE },
        { "seed8.jpg",   FMT_JPG, KIND_IMAGE },
        { "seed8.ppm",   FMT_PPM, KIND_IMAGE },
        { "seed8.pgm",   FMT_PGM, KIND_IMAGE },
        { "seed8.tga",   FMT_TGA, KIND_IMAGE },
        { "icon3.ico",   FMT_ICO, KIND_IMAGE },
        { "square.svg",  FMT_SVG, KIND_IMAGE },
        { "notes.txt",   FMT_TXT, KIND_TEXT },
        { "clip.mp4",    FMT_MP4, KIND_VIDEO },
        { "clip.mkv",    FMT_MKV, KIND_VIDEO },
        { "clip.avi",    FMT_AVI, KIND_VIDEO },
        { "clip.flv",    FMT_FLV, KIND_VIDEO },
        { "container.webm", FMT_MKV, KIND_VIDEO },
        { "container.m4v",  FMT_MP4, KIND_VIDEO },
        { "container.wmv",  FMT_ASF, KIND_VIDEO },
        { "container.mpg",  FMT_MPEG, KIND_VIDEO },
        { "container.m2ts", FMT_MPEGTS, KIND_VIDEO },
        { "container.ogv",  FMT_OGG, KIND_VIDEO },
        { "webp_still.webp",  FMT_WEBP, KIND_IMAGE },
        { "extension_only.mov", FMT_MP4, KIND_VIDEO }  /* extension decides */
    };

    for (size_t i = 0; i < countof(cases); ++i) {
        char* path = fixture_path(cases[i].name);
        MediaProbe p;
        bool ok = test_mediatype_probe_file(path, &p);
        expect(ok, "could not probe %s: %s", cases[i].name, util_last_error());
        if (ok) {
            expect(p.format == cases[i].want && p.kind == cases[i].kind,
                   "%s probed as %s / %s, expected %s / %s",
                   cases[i].name, mediatype_format_name(p.format),
                   mediatype_kind_name(p.kind),
                   mediatype_format_name(cases[i].want),
                   mediatype_kind_name(cases[i].kind));
        }
        /* A probe owns heap strings on both paths, so it is released once here. */
        mediatype_probe_fini(&p);
        free(path);
    }
}

/* ---------------------------------------------- T3.9 text encodings are text */

static void t3_9_text_encodings(void)
{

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
    mediatype_probe_fini(&p);

    /* UTF-16LE: ASCII letters followed by NULs, NULs all on odd offsets. */
    static const unsigned char u16le[] = { 0xFF,0xFE,'h',0,'e',0,'l',0,'l',0,'o',0 };
    head_copy(head, u16le, sizeof(u16le), &len);
    mediatype_detect("wide.txt", head, len, &p);
    expect(p.kind == KIND_TEXT, "UTF-16LE text was detected as %s",
           mediatype_format_name(p.format));
    mediatype_probe_fini(&p);

    static const unsigned char u16be[] = { 0xFE,0xFF,0,'h',0,'e',0,'l',0,'l',0,'o' };
    head_copy(head, u16be, sizeof(u16be), &len);
    mediatype_detect("wide_be.txt", head, len, &p);
    expect(p.kind == KIND_TEXT, "UTF-16BE text was detected as %s",
           mediatype_format_name(p.format));
    mediatype_probe_fini(&p);

    /* UTF-32 has NULs on both parities, so only the content rule can recognise
       it: these paths deliberately have no extension to fall back on. */
    static const unsigned char u32le[] = { 'h',0,0,0,'e',0,0,0,'l',0,0,0,'l',0,0,0,'o',0,0,0 };
    head_copy(head, u32le, sizeof(u32le), &len);
    mediatype_detect("wide32le", head, len, &p);
    expect(p.format == FMT_TXT && p.kind == KIND_TEXT,
           "UTF-32LE text was detected as %s", mediatype_format_name(p.format));
    expect(detail_contains(&p, "plain text"),
           "UTF-32LE was not decided by the text rule: %s", mediatype_error_text(&p));
    mediatype_probe_fini(&p);

    static const unsigned char u32be[] = { 0,0,0,'h',0,0,0,'e',0,0,0,'l',0,0,0,'o',0,0,0 };
    head_copy(head, u32be, sizeof(u32be), &len);
    mediatype_detect("wide32be", head, len, &p);
    expect(p.format == FMT_TXT && p.kind == KIND_TEXT,
           "UTF-32BE text was detected as %s", mediatype_format_name(p.format));
    mediatype_probe_fini(&p);

    /* A form feed is whitespace, not a binary control byte. */
    head_text(head, "page one\r\n\fpage two\r\n", &len);
    mediatype_detect("pagedoc", head, len, &p);
    expect(p.kind == KIND_TEXT, "text containing a form feed was detected as %s",
           mediatype_format_name(p.format));
    mediatype_probe_fini(&p);

    /* CRLF and bare CR are still text. */
    head_text(head, "old mac line\014end\015", &len);
    mediatype_detect("old.txt", head, len, &p);
    expect(p.kind == KIND_TEXT, "CR-only text was detected as %s",
           mediatype_format_name(p.format));
    mediatype_probe_fini(&p);

    /* UTF-8 above 0x7F stays text. */
    static const unsigned char utf8_accent[] = { 'c','a','f',0xC3,0xA9,' ',
                                                 'n','a',0xC3,0xAF,'v','e','\n' };
    head_copy(head, utf8_accent, sizeof(utf8_accent), &len);
    mediatype_detect("utf8.txt", head, len, &p);
    expect(p.kind == KIND_TEXT, "UTF-8 accented text was detected as %s",
           mediatype_format_name(p.format));
    mediatype_probe_fini(&p);

    /* NULs on both parities are not a 16/32-bit encoding: unknown. */
    static const unsigned char mixed[] = { 'a',0,'b',0,0,'c',0,'d' };
    head_copy(head, mixed, sizeof(mixed), &len);
    mediatype_detect("broken.bin", head, len, &p);
    expect(p.kind == KIND_UNKNOWN, "a mixed-parity NUL blob was called %s",
           mediatype_format_name(p.format));
    mediatype_probe_fini(&p);

    /* All-NUL content is binary, not an empty text file. */
    memset(head, 0, sizeof(head));
    mediatype_detect("zeros.dat", head, 32, &p);
    expect(p.kind == KIND_UNKNOWN, "32 NUL bytes were called %s",
           mediatype_format_name(p.format));
    mediatype_probe_fini(&p);
}

/* ------------------------------------------------ T3.10 unreadable / missing */

static void t3_10_unreadable_file(void)
{
    require_fixture_empty_png();

    MediaProbe p = {0};
    char* missing = heap_join_path(selftest_media_dir(), "does_not_exist.png");
    bool ok = test_mediatype_probe_file(missing, &p);
    expect(!ok, "probing a non-existent file reported success");
    expect(util_last_error()[0] != '\0', "the read failure carries no message");
    /* The reason is copied into the probe itself, so the item that failed can
       be described even after another item has touched the global last error. */
    expect(p.kind == KIND_UNKNOWN && p.format == FMT_UNKNOWN,
           "a failed probe claims %s", mediatype_format_name(p.format));
    expect(detail_contains(&p, "could not read"),
           "the failed probe describes nothing: %s", mediatype_error_text(&p));
    /* The reason is a single sentence: the file name appears once, not once
       per layer of the read. */
    expect(detail_count(&p, "does_not_exist.png") == 1,
           "the failure names the file %d times: %s",
           detail_count(&p, "does_not_exist.png"), mediatype_error_text(&p));
    expect(strstr(mediatype_error_text(&p), selftest_media_dir()) == NULL,
           "the failure names the whole path: %s", mediatype_error_text(&p));
    mediatype_probe_fini(&p);
    free(missing);

    /* An empty file is detected by extension and reported as empty. */
    char* empty = fixture_path("empty.png");
    ok = test_mediatype_probe_file(empty, &p);
    expect(ok, "an existing empty file could not be probed: %s", util_last_error());
    expect(p.format == FMT_PNG && p.kind == KIND_IMAGE,
           "'empty.png' probed as %s", mediatype_format_name(p.format));
    mediatype_probe_fini(&p);
    free(empty);
}

/* ---------------------- T3.11 a binary magic needs a binary-looking head */

static void t3_11_binary_signature_gate(void)
{

    unsigned char head[MEDIATYPE_HEAD_BYTES];
    size_t len = 0;
    MediaProbe p;

    /* "BM" is a two-byte magic that plain text can spell. A head made only of
       printable ASCII has nothing that a decoder could be built on, so the
       text rule decides and the extension cannot be overridden. */
    head_text(head, "BMP files were introduced by Microsoft in 1990.", &len);
    mediatype_detect("notes", head, len, &p);
    expect(p.format == FMT_TXT && p.kind == KIND_TEXT,
           "a sentence beginning with 'BM' was detected as %s",
           mediatype_format_name(p.format));
    expect(p.header.format == FMT_TXT && !p.header.conclusive,
           "a head of printable ASCII produced the conclusive format %s",
           mediatype_format_name(p.header.format));
    mediatype_probe_fini(&p);

    /* The same coincidence with a media extension: the extension still decides,
       and it is not described as a header hit. */
    mediatype_detect("notes.bmp", head, len, &p);
    expect(p.format == FMT_BMP && !p.from_header,
           "'notes.bmp' full of sentences was identified by the header: %s",
           mediatype_error_text(&p));
    expect(detail_contains(&p, "file extension"),
           "the description does not say what decided it: %s", mediatype_error_text(&p));
    mediatype_probe_fini(&p);

    /* "P1"..."P6" behave the same way: the magic is two ASCII bytes. */
    head_text(head, "P6 is the hex code for magenta. P1 and P4 are bitmaps.", &len);
    mediatype_detect("colours", head, len, &p);
    expect(p.kind == KIND_TEXT && p.format == FMT_TXT,
           "text beginning with 'P6' was detected as %s",
           mediatype_format_name(p.format));
    mediatype_probe_fini(&p);

    /* A Netpbm header is text too, but it is a header: the magic plus the
       control bytes that separate the fields make it binary, so the header
       wins over a contradictory extension. */
    head_text(head, "P3\n4 4\n255\n0 0 0 255 255 255\n", &len);
    mediatype_detect("picture.txt", head, len, &p);
    expect(p.format == FMT_PPM && p.from_header,
           "an ASCII PPM header was not recognised: %s", mediatype_error_text(&p));
    mediatype_probe_fini(&p);

    /* SVG is the one format whose header may consist purely of ASCII text. */
    head_text(head, "<svg xmlns=\"http://www.w3.org/2000/svg\"></svg>", &len);
    mediatype_detect("icon", head, len, &p);
    expect(p.format == FMT_SVG && p.kind == KIND_IMAGE,
           "a pure-ASCII SVG was detected as %s", mediatype_format_name(p.format));
    mediatype_probe_fini(&p);

    /* Real headers carry NULs or high bytes, so the gate lets them through. */
    static const unsigned char real_bmp[26] = {
        'B','M', 0,0,0,0, 0,0,0,0,0,0, 0,0,0,0,0,0, 0x28,0,0,0, 4,0,0,0
    };
    head_copy(head, real_bmp, sizeof(real_bmp), &len);
    mediatype_detect("photo.txt", head, len, &p);
    expect(p.format == FMT_BMP && p.from_header,
           "a genuine BMP header was rejected by the binary check: %s",
           mediatype_error_text(&p));
    expect(detail_contains(&p, "the header wins"),
           "the conflicting extension is not mentioned: %s", mediatype_error_text(&p));
    mediatype_probe_fini(&p);
}

/* ---------------- T3.12 a file name with non-ASCII characters */

static void t3_12_non_ascii_file_name(void)
{
    require_fixture_seed8_png();

    char* name = heap_dup_w(L"\u30AA\u30F3\u25CB.png");   /* unicode name */
    expect(name != NULL, "could not build the unicode fixture name");

    /* A copy of an existing fixture, written under the unicode name. */
    char* path      = test_private_path(name);
    char* seed_path = fixture_path("seed8.png");
    size_t len = 0;
    char*  seed = heap_read_file(seed_path, &len);
    expect(seed != NULL && len > 0, "the seed fixture could not be read: %s",
           util_last_error());
    expect(heap_write_file(path, seed, len),
           "could not write the unicode-named fixture: %s", util_last_error());
    free(seed);
    free(seed_path);

    MediaProbe p = {0};
    expect(test_mediatype_probe_file(path, &p),
           "the unicode-named PNG could not be probed: %s", util_last_error());
    expect(p.format == FMT_PNG && p.kind == KIND_IMAGE,
           "the unicode-named PNG probed as %s", mediatype_format_name(p.format));
    mediatype_probe_fini(&p);

    /* The same name with a file that is not there: the reason quotes it once,
       in its UTF-8 spelling. */
    char* absent_name = heap_dup_w(L"\u30AA\u30F3\u25CB-missing.png");
    char* absent      = heap_join_path(selftest_media_dir(), absent_name);
    expect(!test_mediatype_probe_file(absent, &p),
          "probing a missing unicode-named file reported success");
    expect(detail_count(&p, absent_name) == 1,
           "the failure names the file %d times: %s",
           detail_count(&p, absent_name), mediatype_error_text(&p));
    mediatype_probe_fini(&p);

    free(name); free(path); free(absent_name); free(absent);
}

/* ---------------- T3.13 the raw rule pre-reads the head beyond 64 bytes */

static void t3_13_head_preload(void)
{
    require_fixture_seed8_png();
    /* Binary filler: no magic, so LibRaw's identify() is the rule that gets
       a chance, and the head grows to its probe size first. */
    static const size_t BIG = 3000;
    unsigned char* filler = (unsigned char*)malloc(BIG);
    expect(filler != NULL, "could not allocate the filler");
    for (size_t i = 0; i < BIG; ++i) filler[i] = (unsigned char)((i % 3) ? 0x00 : 0x01);

    char* tiny = heap_format("preload_tiny.bin");
    char* mid  = heap_format("preload_mid.bin");
    char* big  = heap_format("preload_big.bin");
    char* text = heap_format("preload_text.txt");

    expect(fixture_write_raw(tiny, filler, 40), "the tiny fixture could not be written");
    expect(fixture_write_raw(mid,  filler, 300), "the mid fixture could not be written");
    expect(fixture_write_raw(big,  filler, BIG), "the big fixture could not be written");
    static const char text_body[] = "The quick brown fox jumps over the lazy dog. "
                                    "The quick brown fox jumps over the lazy dog.\n";
    expect(fixture_write_raw(text, text_body, strlen(text_body)),
           "the text fixture could not be written");

    struct { const char* name; size_t want; } cases[] = {
        { tiny, 40   },   /* the file ends before the pre-read reaches 2048 */
        { mid,  300  },
        { big,  MEDIATYPE_HEAD_PROBE_BYTES }
    };

    for (size_t i = 0; i < countof(cases); ++i) {
        char* path = fixture_path(cases[i].name);
        MediaProbe p;
        expect(test_mediatype_probe_file(path, &p),
               "%s could not be probed: %s", util_last_error());
        expect(p.head != NULL, "%s has no head buffer", cases[i].name);
        expect(p.head_len == cases[i].want,
               "%s: the head holds %u bytes, expected %u",
               cases[i].name, (unsigned)p.head_len, (unsigned)cases[i].want);
        expect(p.kind == KIND_UNKNOWN, "%s: the filler was detected as %s",
               cases[i].name, mediatype_format_name(p.format));
        mediatype_probe_fini(&p);
        free(path);
    }

    /* A head that settles the format never triggers the pre-read. */
    {
        char* path = fixture_path("preload_text.txt");
        MediaProbe p;
        expect(test_mediatype_probe_file(path, &p),
               "%s could not be probed: %s", util_last_error());
        expect(p.head_len == MEDIATYPE_HEAD_BYTES,
               "a text head grew to %u bytes", (unsigned)p.head_len);
        mediatype_probe_fini(&p);
        free(path);

        path = fixture_path("seed8.png");
        expect(test_mediatype_probe_file(path, &p),
               "%s could not be probed: %s", util_last_error());
        expect(p.head_len == MEDIATYPE_HEAD_BYTES,
               "a PNG head grew to %u bytes", (unsigned)p.head_len);
        mediatype_probe_fini(&p);
        free(path);
    }

    /* source_open takes the grown head over, so reading the source reproduces
       the file from byte 0. */
    {
        char* path = fixture_path("preload_big.bin");
        MediaProbe p;
        expect(test_mediatype_probe_file(path, &p),
               "%s could not be probed: %s", util_last_error());

        ByteSource src;
        expect(source_open(&p, &src), "the source could not be opened: %s",
               util_last_error());
        expect(p.stream == NULL && p.head == NULL,
               "source_open left the probe holding the handle or the head");

        Buf b; buf_init(&b);
        unsigned char chunk[1024];
        size_t got;
        while ((got = source_read(&src, chunk, sizeof chunk)) > 0)
            buf_append(&b, chunk, got);
        expect(b.len == BIG, "the source delivered %u of %u bytes",
               (unsigned)b.len, (unsigned)BIG);

        size_t file_len = 0;
        char* whole = heap_read_file(path, &file_len);
        expect(whole != NULL && file_len == BIG, "the fixture could not be read back: %s",
               util_last_error());
        expect(b.data && memcmp(b.data, whole, BIG) == 0,
              "the bytes handed out by the source differ from the file");
        free(whole);
        buf_free(&b);
        source_close(&src);
        mediatype_probe_fini(&p);
        free(path);
    }

    free(filler); free(tiny); free(mid); free(big); free(text);
}

const Test phase3_tests[] = {
    UNIT_TEST("T3.1", "every supported format's magic is detected", t3_1_magic_table),
    UNIT_TEST("T3.2", "the header beats the extension", t3_2_header_beats_extension),
    UNIT_TEST("T3.3", "unknown formats report an error, never crash", t3_3_unknown_format),
    UNIT_TEST("T3.4", "empty and truncated headers are described", t3_4_truncated_headers),
    UNIT_TEST("T3.5", "the view-order pattern filters file names", t3_5_view_order_pattern),
    UNIT_TEST("T3.6", "the loader registry routes every format once", t3_6_registry_routing),
    UNIT_TEST("T3.7", "handler capabilities are its entry points", t3_7_handler_capabilities),
    UNIT_TEST("T3.8", "real fixture files probe from disk", t3_8_real_files_from_disk),
    UNIT_TEST("T3.9", "text encodings are all detected as text", t3_9_text_encodings),
    UNIT_TEST("T3.10", "an unreadable file is reported, not crashed on", t3_10_unreadable_file),
    UNIT_TEST("T3.11", "a binary magic needs a non-text byte in the head", t3_11_binary_signature_gate),
    UNIT_TEST("T3.12", "a file name with non-ASCII characters", t3_12_non_ascii_file_name),
    UNIT_TEST("T3.13", "the raw rule pre-reads the head beyond 64 bytes", t3_13_head_preload),
    TEST_TABLE_END,
};
