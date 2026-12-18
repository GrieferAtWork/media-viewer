#include "../definc.h"

#include "fixtures.h"
#include "fixtures_avif.h"
#include "fixtures_video.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../util.h"

/* --------------------------------------------------------------------------
   fixtures_avif.c - AVIF fixtures written by ffmpeg.exe, whose libaom-av1 encoder
   is the only AV1 encoder here (libavif is built for decoding). doc/media-fixtures.md.

    The picture of a fixture is either one flat colour or a grid of flat 8x8 blocks,
    and an animation frame N gets its own colour. Flat regions survive the lossy AV1
    stream: with crf 0 a decoded sample is at most one unit away from the value the
    fixture declares. A 4:2:0 colour plane is flat: chroma interpolation between two
    neighbouring block colours shifts samples by tens.
   -------------------------------------------------------------------------- */

const AvifSpec AVIF_RGB       = { "avif_rgb.avif",       32, 24, 110, 1, 0, false, false, false, 8, -1, false };
const AvifSpec AVIF_ALPHA     = { "avif_alpha.avif",     24, 16, 111, 1, 0, true,  false, false, 8, -1, false };
const AvifSpec AVIF_GRAY      = { "avif_gray.avif",      24, 24, 112, 1, 0, false, true,  false, 8, -1, true };
const AvifSpec AVIF_444       = { "avif_444.avif",       32, 16, 113, 1, 0, false, false, true,  8, -1, true };
const AvifSpec AVIF_10BIT     = { "avif_10bit.avif",     24, 16, 114, 1, 0, false, false, false, 10, -1, false };
const AvifSpec AVIF_ANIM      = { "avif_anim.avif",      16, 12, 115, 4, 2, false, false, false, 8, -1, false };
const AvifSpec AVIF_ANIM_LOOP = { "avif_anim_loop.avif", 16, 12, 116, 4, 2, false, false, false, 8, 2, false };

/* Block coordinates of a pixel. The alpha plane is always a grid of blocks; the
   colour plane is one only when the spec says so. */
static int block_x(int x) { return x / 8; }
static int block_y(int y) { return y / 8; }

/* The colour block (bx,by) of frame `frame` carries, as the fixture declares it.
   The results are in [16,255], so a lossy stream can never round one to zero. */
static void avif_block_colour(unsigned int seed, int frame, int bx, int by,
                              int* r, int* g, int* b)
{
    app_assert(r != NULL);
    app_assert(g != NULL);
    app_assert(b != NULL);

    unsigned int base = seed + (unsigned)frame * 53u;
    *r = (int)((bx * 31u + by * 17u + base) % 240u) + 16;
    *g = (int)((bx * 7u + by * 11u + base * 3u) % 240u) + 16;
    *b = (int)((bx * 13u + by * 5u + base * 5u) % 240u) + 16;
}

static int avif_block_gray(unsigned int seed, int bx, int by)
{
    return (int)((bx * 13u + by * 11u + seed) % 240u) + 16;
}

static unsigned int avif_block_alpha(unsigned int seed, int frame, int bx, int by)
{
    return (bx * 5u + by * 3u + seed + (unsigned)frame * 11u) & 0xFFu;
}

void fixture_avif_pixel(const AvifSpec* spec, int frame, int x, int y,
                        int* r, int* g, int* b, int* a)
{
    app_assert(spec != NULL);
    app_assert(r != NULL);
    app_assert(g != NULL);
    app_assert(b != NULL);
    app_assert(a != NULL);

    int cbx = spec->blocky ? block_x(x) : 0;
    int cby = spec->blocky ? block_y(y) : 0;

    if (spec->gray) {
        int v = avif_block_gray(spec->seed, cbx, cby);
        *r = v; *g = v; *b = v;
    } else {
        avif_block_colour(spec->seed, frame, cbx, cby, r, g, b);
    }

    *a = spec->alpha ? (int)avif_block_alpha(spec->seed, frame, block_x(x), block_y(y))
                     : 255;
}

/* The lavfi source of a fixture: nullsrc, converted to rgb24 (or gray for a
   monochrome picture), every block a flat colour; an animation's frame N adds
   53 to the base, so every frame has its own colour. Commas inside the
   expressions are escaped for the filter graph parser. */
static char* avif_source(const AvifSpec* spec)
{
    app_assert(spec != NULL);

    const char* bx = spec->blocky ? "floor(X/8)" : "0";
    const char* by = spec->blocky ? "floor(Y/8)" : "0";

    if (spec->gray)
        return heap_format("-f lavfi -i \"nullsrc=s=%dx%d:r=%d,format=gray,"
                           "geq=lum='mod(%s*13+%s*11+%u\\,240)+16\"",
                           spec->w, spec->h, spec->fps > 0 ? spec->fps : 1,
                           bx, by, spec->seed);

    return heap_format("-f lavfi -i \"nullsrc=s=%dx%d:r=%d,format=rgb24,"
                       "geq=r='mod(%s*31+%s*17+%u+N*53\\,240)+16':"
                       "g='mod(%s*7+%s*11+(%u+N*53)*3\\,240)+16':"
                       "b='mod(%s*13+%s*5+(%u+N*53)*5\\,240)+16\"",
                       spec->w, spec->h, spec->fps > 0 ? spec->fps : 1,
                       bx, by, spec->seed,
                       bx, by, spec->seed,
                       bx, by, spec->seed);
}

static char* avif_alpha_source(const AvifSpec* spec)
{
    app_assert(spec != NULL);
    return heap_format("-f lavfi -i \"nullsrc=s=%dx%d:r=%d,format=gray,"
                       "geq=lum='mod(floor(X/8)*5+floor(Y/8)*3+%u\\,256)'\"",
                       spec->w, spec->h, spec->fps > 0 ? spec->fps : 1, spec->seed);
}

/* true when the fixture file is already on disk. */
static bool fixture_file_present_avif(const char* name)
{
    app_assert(name != NULL);

    char* path = fixture_path(name);
    wchar_t* wide = wide_from_utf8(path);
    DWORD attr = GetFileAttributesW(wide);
    free(wide);
    free(path);

    return attr != INVALID_FILE_ATTRIBUTES;
}

bool fixture_write_avif(const AvifSpec* spec)
{
    app_assert(spec != NULL);
    app_assert(spec->w > 0 && spec->h > 0 && spec->frames > 0);
    if (fixture_file_present_avif(spec->name)) return true;

    char* out    = fixture_path(spec->name);
    char* source = avif_source(spec);
    char* loop   = spec->frames > 1 && spec->loop >= 0 ? heap_format("-loop %d", spec->loop)
                                                      : heap_strdup("");
    char* args;

    if (spec->alpha) {
        char* alpha = avif_alpha_source(spec);
        args = heap_format("%s %s -map 0:0 -map 1:0 -frames:v %d %s"
                           " -c:v libaom-av1 -c:v:1 libaom-av1 -crf 0"
                           " -pix_fmt %s -pix_fmt:1 gray \"%s\"",
                           source, alpha, spec->frames, loop,
                           spec->chroma444 ? "yuv444p" : "yuv420p", out);
        free(alpha);
    } else {
        const char* pix = spec->depth == 10 ? "yuv420p10"
                          : spec->chroma444 ? "yuv444p"
                          : "yuv420p";
        args = heap_format("%s -frames:v %d %s -c:v libaom-av1 -crf 0 -pix_fmt %s \"%s\"",
                           source, spec->frames, loop, pix, out);
    }

    free(loop);

    bool ok = fixture_run_ffmpeg(args);
    free(args);
    free(source);
    free(out);
    return ok;
}

/* The first `keep` bytes of a prepared fixture written under `name`; keep 0
   copies the whole file. */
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

    size_t  n = b.len;
    char* bytes = buf_take(&b);
    if (!bytes) { util_set_error("out of memory for %s", name); return false; }
    bool ok = fixture_write_raw(name, bytes, n);
    free(bytes);
    return ok;
}

DEFINE_REQUIRE_FIXTURE(require_fixture_avif_rgb_avif)
{
    if (!fixture_write_avif(&AVIF_RGB))
        printf("[fixtures] avif_rgb.avif: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_avif_alpha_avif)
{
    if (!fixture_write_avif(&AVIF_ALPHA))
        printf("[fixtures] avif_alpha.avif: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_avif_gray_avif)
{
    if (!fixture_write_avif(&AVIF_GRAY))
        printf("[fixtures] avif_gray.avif: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_avif_444_avif)
{
    if (!fixture_write_avif(&AVIF_444))
        printf("[fixtures] avif_444.avif: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_avif_10bit_avif)
{
    if (!fixture_write_avif(&AVIF_10BIT))
        printf("[fixtures] avif_10bit.avif: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_avif_anim_avif)
{
    if (!fixture_write_avif(&AVIF_ANIM))
        printf("[fixtures] avif_anim.avif: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_avif_anim_loop_avif)
{
    if (!fixture_write_avif(&AVIF_ANIM_LOOP))
        printf("[fixtures] avif_anim_loop.avif: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_avif_head_only_avif)
{
    /* The container header and nothing after it. */
    require_fixture_avif_rgb_avif();
    if (!write_prefix("avif_head_only.avif", AVIF_RGB.name, 12))
        printf("[fixtures] avif_head_only.avif: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_avif_cut_avif)
{
    /* A picture whose AV1 payload is cut in the middle. */
    require_fixture_avif_rgb_avif();

    size_t whole = 0;
    char* probe = fixture_path(AVIF_RGB.name);
    FILE* f = probe ? fopen(probe, "rb") : NULL;
    free(probe);
    if (f) {
        unsigned char block[4096];
        size_t got;
        while ((got = fread(block, 1, sizeof block, f)) > 0) whole += got;
        fclose(f);
    }
    if (whole > 12 && !write_prefix("avif_cut.avif", AVIF_RGB.name, whole / 2))
        printf("[fixtures] avif_cut.avif: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_avif_avis_head_avif)
{
    /* The image-sequence brand with no picture behind it. */
    static const unsigned char avis_head[12] = {
        0x00, 0x00, 0x00, 0x04, 'f', 't', 'y', 'p', 'a', 'v', 'i', 's'
    };
    if (!fixture_write_raw("avif_avis_head.avif", avis_head, sizeof avis_head))
        printf("[fixtures] avif_avis_head.avif: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_not_avif_avif)
{
    /* Bytes that name an AVIF file by extension and are none. */
    static const unsigned char junk[16] = {
        0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
        0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF
    };
    if (!fixture_write_raw("not_avif.avif", junk, sizeof junk))
        printf("[fixtures] not_avif.avif: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_avif_as_txt_txt)
{
    /* An AVIF picture under a text extension: the header decides. */
    require_fixture_avif_rgb_avif();
    if (!write_prefix("avif_as_txt.txt", AVIF_RGB.name, 0))
        printf("[fixtures] avif_as_txt.txt: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_avif_as_avifs_avifs)
{
    /* The same picture under the sequence extension. */
    require_fixture_avif_rgb_avif();
    if (!write_prefix("avif_as_avifs.avifs", AVIF_RGB.name, 0))
        printf("[fixtures] avif_as_avifs.avifs: %s\n", util_last_error());
}
