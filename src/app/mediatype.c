#include "definc.h"

#include <windows.h>
#include <stddef.h>
#include <stdlib.h>
#include <limits.h>
#include <string.h>

#include "mediatype.h"
#include "config.h"
#include "util.h"
#include "../external/libraw/raw_probe.h"   /* is_raw_image_header(): LibRaw's identify() */
#ifndef WITHOUT_TESTS
#include "test_context.h"   /* test_app(): the app the suite runs on */
#endif // !WITHOUT_TESTS

/* --------------------------------------------------------------------------
   Rules run from the most specific magic to the most general. The sniff is pure:
   it opens no file and allocates nothing.
   -------------------------------------------------------------------------- */

static bool head_has(const unsigned char* h, size_t len, size_t at, const char* lit)
{
    size_t n = strlen(lit);
    return h && at + n <= len && memcmp(h + at, lit, n) == 0;
}

static bool head_has_n(const unsigned char* h, size_t len, size_t at,
                       const unsigned char* lit, size_t n)
{
    return h && at + n <= len && memcmp(h + at, lit, n) == 0;
}

static bool head_contains_ci(const unsigned char* h, size_t len, const char* lit)
{
    if (!h) return false;
    size_t n = strlen(lit);
    if (n == 0 || n > len) return false;
    for (size_t i = 0; i + n <= len; ++i) {
        bool ok = true;
        for (size_t j = 0; j < n; ++j) {
            unsigned char a = h[i + j], b = (unsigned char)lit[j];
            if (a >= 'A' && a <= 'Z') a = (unsigned char)(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = (unsigned char)(b - 'A' + 'a');
            if (a != b) { ok = false; break; }
        }
        if (ok) return true;
    }
    return false;
}

/* Bytes a conclusive header needs for the format to be trusted. */
static int min_header_bytes(MediaFormat fmt)
{
    switch (fmt) {
        case FMT_BMP: return 26;
        case FMT_PNG: return 8;
        case FMT_JPG: return 3;
        case FMT_GIF: return 13;
        case FMT_PSD: return 26;
        case FMT_MKV: return 16;
        case FMT_MP4: return 12;
        case FMT_AVI: return 12;
        case FMT_FLV: return 3;
        case FMT_ASF: return 4;
        case FMT_MPEG: return 4;
        case FMT_OGG: return 4;
        case FMT_WEBP: return 12;
        case FMT_TGA: return 18;
        case FMT_PPM: return 2;
        case FMT_PGM: return 2;
        case FMT_ICO: return 4;
        case FMT_CUR: return 6;
        case FMT_ANI: return 12;
        case FMT_SVG: return 4;
        case FMT_RAW: return 64;
        case FMT_PCX: return 128;
        case FMT_TIFF: return 8;
        case FMT_JBIG: return 20;
        case FMT_LERC: return 10;
        case FMT_JP2:  return 12;
        case FMT_FF:   return 16;
        case FMT_JXR:  return 4;
        case FMT_AVIF: return 12;
        case FMT_WBMP: return 4;
        case FMT_RAST: return 32;
        case FMT_SGI:  return 512;
        case FMT_DDS:  return 128;
        case FMT_TXT:  return 1;
        default:      return 0;
    }
}

static HeaderProbe probe_result(MediaFormat fmt, const char* rule)
{
    HeaderProbe r;
    r.format     = fmt;
    r.kind       = mediatype_kind_of_format(fmt);
    r.conclusive = (fmt != FMT_UNKNOWN);
    r.rule       = rule;
    return r;
}

/* Header identified the family but no handler can decode it: conclusive, so the
   extension is not consulted. */
static HeaderProbe probe_unsupported(const char* rule)
{
    HeaderProbe r = probe_result(FMT_UNKNOWN, rule);
    r.conclusive = true;
    return r;
}

/* A magic match counts only when the head holds a control byte (<0x20) or a
   byte >=0x7F. A match inside pure printable ASCII is not trusted. SVG is
   exempt: an SVG file is text. */
static bool head_is_binary(const unsigned char* h, size_t len)
{
    for (size_t i = 0; i < len; ++i)
        if (h[i] < 0x20 || h[i] >= 0x7F) return true;
    return false;
}

/* Text with nothing to confuse it with a container: no NUL and no control byte
   besides whitespace. MPEG-TS packets are full of NULs, so a real stream never
   passes here while a '.ts' source file does. */
static bool head_is_unambiguous_text(const unsigned char* h, size_t len)
{
    if (len == 0) return false;
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = h[i];
        if (c == 9 || c == 10 || c == 12 || c == 13) continue;
        if (c < 32) return false;
    }
    return true;
}

/* TGA has no leading magic: it is identified structurally from the 18-byte
   TrueVision header stb_image reads (id length, colormap flag/type/size/bits,
   origin, width, height, bits per pixel, descriptor). The accepted combinations
   are the ones stbi__tga_info accepts. */
static bool looks_like_tga(const unsigned char* h, size_t len)
{
    if (len < 18) return false;

    int cmap_flag = h[1];
    if (cmap_flag > 1) return false;              /* stb: only RGB or indexed */

    int type = h[2];
    int w    = h[12] | (h[13] << 8);
    int ht   = h[14] | (h[15] << 8);
    int bpp  = h[16];
    if (w == 0 || ht == 0) return false;

    if (cmap_flag == 1) {
        /* paletted: raw (1) or RLE (9); palette entries are 8/15/16/24/32 bits
           and the index is one or two bytes wide */
        if (type != 1 && type != 9) return false;
        int cbits = h[7];
        if (cbits != 8 && cbits != 15 && cbits != 16 &&
            cbits != 24 && cbits != 32) return false;
        if (h[5] == 0 && h[6] == 0) return false; /* empty palette: nothing to index */
        if (bpp != 8 && bpp != 16) return false;
    } else {
        /* no palette: 2 raw RGB, 3 raw greyscale, 10/11 their RLE variants */
        if (type != 2 && type != 3 && type != 10 && type != 11) return false;
        if (h[3] != 0 || h[4] != 0 || h[5] != 0 || h[6] != 0) return false;
        if (bpp != 8 && bpp != 15 && bpp != 16 && bpp != 24 && bpp != 32) return false;
    }

    return true;
}

/* PCX has no magic longer than its header byte: 0A, a version, the run-length
   flag 1 and a plane depth, followed by the image's corners. The planes and the
   scanline width sit further in the 128-byte header and are checked only when
   the head reached them. */
static bool looks_like_pcx(const unsigned char* h, size_t len)
{
    if (len < 4 || h[0] != 0x0A) return false;
    if (h[1] > 5) return false;
    if (h[2] != 1) return false;
    if (h[3] != 1 && h[3] != 2 && h[3] != 4 && h[3] != 8) return false;

    if (len >= 12) {
        int xmin = h[4]  | (h[5]  << 8);
        int ymin = h[6]  | (h[7]  << 8);
        int xmax = h[8]  | (h[9]  << 8);
        int ymax = h[10] | (h[11] << 8);
        if (xmax < xmin || ymax < ymin) return false;
    }
    if (len >= 66) {
        int planes = h[65];
        if (planes < 1 || planes > 4) return false;
    }
    return true;
}

/* JBIG (ITU-T T.82) has no magic: a BIE starts with its 20-byte BIH, which is
   recognised structurally - the same field checks libjbig itself makes before
   it starts decoding. */
static bool looks_like_jbig(const unsigned char* h, size_t len)
{
    if (len < 20) return false;

    int dl = h[0], d = h[1];
    if (d < dl || d > 31) return false;
    if (h[2] == 0) return false;              /* planes */
    if (h[3] != 0) return false;              /* reserved */

    unsigned xd = ((unsigned)h[4] << 24) | ((unsigned)h[5] << 16) |
                  ((unsigned)h[6] << 8)  | (unsigned)h[7];
    unsigned yd = ((unsigned)h[8] << 24) | ((unsigned)h[9] << 16) |
                  ((unsigned)h[10] << 8) | (unsigned)h[11];
    unsigned l0 = ((unsigned)h[12] << 24) | ((unsigned)h[13] << 16) |
                  ((unsigned)h[14] << 8)  | (unsigned)h[15];
    if (!xd || !yd || !l0) return false;

    if (h[16] > 127) return false;            /* mx */
    int order = h[18] & 7;
    if (order == 1 || order == 7) return false;   /* illegal SDE orderings */
    if ((h[18] & 0xF0) != 0) return false;
    if ((h[19] & 0x80) != 0) return false;
    return true;
}

/* Read one septet number ("MBI" integer) out of the head: 7 data bits per
   byte, bit 7 set when another septet follows, most significant first. Fails
   when the head ends inside the number, when it runs past `max_septets`, or
   when it starts with a zero septet. */
static bool head_septet(const unsigned char* h, size_t len, size_t* at,
                       unsigned int* out, int max_septets)
{
    unsigned int value = 0;
    int count = 0;

    while (*at < len) {
        unsigned char b = h[*at];
        ++*at;
        if (++count > max_septets) return false;
        if (count == 1 && b == 0) return false;
        value = (value << 7) | (unsigned int)(b & 0x7Fu);
        if (!(b & 0x80u)) { *out = value; return true; }
    }
    return false;   /* the number runs past the head */
}

/* WBMP (the WAP wireless bitmap): no magic, so the structure decides - the type
   field 0, the extended header (WBMP type 0 carries the single zero byte), then
   the width and the height as septets ("MBI" integers), all of them inside the
   head. Septets are 7 data bits per byte with bit 7 set on all but the last,
   so a rule that accepted any septet would claim almost any binary head. */
static bool looks_like_wbmp(const unsigned char* h, size_t len)
{
    if (len < 4 || h[0] != 0 || h[1] != 0) return false;   /* type 0, empty extended header */

    size_t at = 2;
    unsigned int w, ht;
    if (!head_septet(h, len, &at, &w,  5)) return false;
    if (!head_septet(h, len, &at, &ht, 5)) return false;

    if (w == 0 || ht == 0) return false;
    if (w > (unsigned int)INT_MAX || ht > (unsigned int)INT_MAX) return false;
    return true;
}

/* A Lerc blob carries its codec key: 'Lerc2 ' for the Lerc 2.x stream,
   'CntZImage ' for the Lerc 1.0 one. */
static bool looks_like_lerc(const unsigned char* h, size_t len, const char** out_key)
{
    if (head_has_n(h, len, 0, (const unsigned char*)"Lerc2 ", 6)) {
        *out_key = "Lerc2";
        return true;
    }
    if (head_has_n(h, len, 0, (const unsigned char*)"CntZImage ", 10)) {
        *out_key = "CntZImage";
        return true;
    }
    return false;
}

/* Skip a byte-order mark / leading whitespace; return the offset of the first
   meaningful byte. Returns len when the head is all whitespace. */
static int skip_bom_and_ws(const unsigned char* h, size_t len)
{
    size_t i = 0;
    if (head_has_n(h, len, 0, (const unsigned char*)"\xEF\xBB\xBF", 3)) i = 3;
    else if (head_has_n(h, len, 0, (const unsigned char*)"\x00\x00\xFE\xFF", 4)) i = 4;
    else if (head_has_n(h, len, 0, (const unsigned char*)"\xFF\xFE\x00\x00", 4)) i = 4;
    else if (head_has_n(h, len, 0, (const unsigned char*)"\xFE\xFF", 2)) i = 2;
    while (i < len && (h[i] == ' ' || h[i] == '\t' || h[i] == '\r' ||
                       h[i] == '\n' || h[i] == '\f')) ++i;
    return (int)i;
}

/* Do the NULs line up with a 16- or 32-bit encoding? UTF-16 puts them on one
   side of every code unit; UTF-32 leaves at least one byte of every 4-byte
   code unit free (the high bytes of a BMP character are always zero). */
static bool nuls_are_utf16_or_utf32(const unsigned char* h, size_t len)
{
    int per4[4] = { 0, 0, 0, 0 };
    int odd = 0, even = 0;

    for (size_t i = 0; i < len; ++i) {
        if (h[i]) continue;
        ++per4[i & 3];
        if (i & 1) ++odd; else ++even;
    }

    if (odd == 0 || even == 0) return true;             /* UTF-16 */
    if (len >= 4) {
        for (int r = 0; r < 4; ++r)
            if (per4[r] == 0) return true;             /* UTF-32, one empty byte per unit */
    }
    return false;
}

/* The text rule: accepts plain text and UTF-8/ANSI/UTF-16/UTF-32; rejects
   anything with an unexplained control byte or a NUL pattern that is not a
   valid 16/32-bit encoding. */
static bool looks_like_text(const unsigned char* h, size_t len)
{
    if (len == 0) return false;

    if (head_has_n(h, len, 0, (const unsigned char*)"\xEF\xBB\xBF", 3)) return true;

    size_t nul_count = 0;
    for (size_t i = 0; i < len; ++i)
        if (h[i] == 0) ++nul_count;

    if (nul_count) {
        if (len < 2 || !nuls_are_utf16_or_utf32(h, len)) return false;

        size_t non_nul = 0, textish = 0;
        for (size_t i = 0; i < len; ++i) {
            unsigned char c = h[i];
            if (c == 0) continue;
            ++non_nul;
            if (c == 9 || c == 10 || c == 12 || c == 13 || c >= 32) ++textish;
        }
        if (non_nul == 0) return false;          /* nothing but NULs: not text */
        if (textish * 2 < non_nul) return false; /* mostly control bytes: binary */
        return true;
    }

    for (size_t i = 0; i < len; ++i) {
        unsigned char c = h[i];
        if (c == 9 || c == 10 || c == 12 || c == 13) continue;   /* tab, LF, FF, CR */
        if (c >= 32) continue;              /* printable ASCII or any >= 0x80 byte */
        return false;
    }
    return true;
}

/* Read more of the file into the probe's head buffer, up to `want` bytes. Does
   nothing without a handle or when the head already reaches `want`; a file
   shorter than `want` yields what it has. */
static void head_preload(MediaProbe* p, FILE* stream, size_t want)
{
    if (!stream || !p->head || p->head_len >= want) return;

    unsigned char* grown = (unsigned char*)realloc(p->head, want);
    if (!grown) return;                    /* the head already read stays in place */
    p->head = grown;
    p->head_len += fread(p->head + p->head_len, 1, want - p->head_len, stream);
}

static HeaderProbe mediatype_probe_header(MediaProbe* p, FILE* stream)
{
    const unsigned char* head = p->head;
    size_t head_len = p->head_len;

    if (head_len == 0) return probe_result(FMT_UNKNOWN, "the file is empty");

    if (head_is_binary(head, head_len)) {
        /* WBMP has no magic. A .wbmp name decides as soon as the type field is
           0; without the name the septet structure does, and only after every
           rule whose head also starts with a zero byte. */
        if (head[0] == 0 && mediatype_format_from_extension(p->path) == FMT_WBMP)
            return probe_result(FMT_WBMP, "the WBMP type byte 0 and the '.wbmp' extension");

        if (head_has(head, head_len, 0, "BM"))
            return probe_result(FMT_BMP, "magic 'BM'");

        if (head_has_n(head, head_len, 0, (const unsigned char*)"\x89PNG\r\n\x1a\n", 8))
            return probe_result(FMT_PNG,
                                "PNG signature 89 50 4E 47 0D 0A 1A 0A");

        if (head_has_n(head, head_len, 0, (const unsigned char*)"\xFF\xD8\xFF", 3))
            return probe_result(FMT_JPG, "JPEG signature FF D8 FF");

        /* JPEG 2000: a JP2 file opens with its signature box - a box length,
           the 'jP  ' box type and the 0D 0A 87 0A signature - a bare codestream
           with the two-byte SOC marker FF 4F. */
        if (head_has(head, head_len, 4, "jP  ") &&
            head_has_n(head, head_len, 8, (const unsigned char*)"\x0D\x0A\x87\x0A", 4))
            return probe_result(FMT_JP2, "JP2 signature box 'jP  ' at offset 4");
        if (head_has_n(head, head_len, 0, (const unsigned char*)"\xFF\x4F", 2))
            return probe_result(FMT_JP2, "JPEG 2000 codestream marker FF 4F");

        /* JPEG XL: a bare codestream starts with FF 0A, a container with the
           12-byte signature box 00 00 00 0C 'JXL ' 0D 0A 87 0A. */
        if (head_has_n(head, head_len, 0, (const unsigned char*)"\xFF\x0A", 2))
            return probe_result(FMT_JXL, "JPEG XL codestream marker FF 0A");
        if (head_has_n(head, head_len, 0,
                       (const unsigned char*)"\x00\x00\x00\x0C\x4A\x58\x4C\x20"
                                             "\x0D\x0A\x87\x0A", 12))
            return probe_result(FMT_JXL, "JXL container signature box");

        /* farbfeld: the magic is plain ascii, so the binary gate applies. */
        if (head_has(head, head_len, 0, "farbfeld"))
            return probe_result(FMT_FF, "farbfeld magic 'farbfeld'");

        if (head_has(head, head_len, 0, "GIF89a") || head_has(head, head_len, 0, "GIF87a"))
            return probe_result(FMT_GIF, "magic 'GIF89a'/'GIF87a'");

        /* Sun Raster: the magic is big-endian; a little-endian head is none. */
        if (head_has_n(head, head_len, 0, (const unsigned char*)"\x59\xA6\x6A\x95", 4))
            return probe_result(FMT_RAST, "Sun Raster magic 59 A6 6A 95");

        /* SGI: the magic is big-endian 01 DA; DA 01 is not one. The header is
           512 bytes, so all of it is read before the format is trusted. */
        if (head_has_n(head, head_len, 0, (const unsigned char*)"\x01\xDA", 2)) {
            head_preload(p, stream, 512);
            return probe_result(FMT_SGI, "SGI magic 01 DA");
        }

        /* DDS: the ascii magic "DDS " followed by its 124-byte header size. */
        if (head_has_n(head, head_len, 0, (const unsigned char*)"DDS \x7C\x00\x00\x00", 8)) {
            head_preload(p, stream, 128);
            return probe_result(FMT_DDS, "magic 'DDS ' with a 124-byte header");
        }

        if (head_has(head, head_len, 0, "8BPS"))
            return probe_result(FMT_PSD, "magic '8BPS'");

        /* EBML top-level tag. */
        if (head_has_n(head, head_len, 0, (const unsigned char*)"\x1A\x45\xDF\xA3", 4))
            return probe_result(FMT_MKV, "EBML tag 1A 45 DF A3");

        /* AVIF: an ISOBMFF container whose major brand is the AV1 image format;
           'avis' is the image-sequence brand of an animated AVIF. */
        if (head_has(head, head_len, 4, "ftyp") &&
            (head_has(head, head_len, 8, "avif") || head_has(head, head_len, 8, "avis")))
            return probe_result(FMT_AVIF, "ISO box 'ftyp' at offset 4 with brand 'avif'/'avis'");

        if (head_has(head, head_len, 4, "ftyp"))
            return probe_result(FMT_MP4, "ISO box 'ftyp' at offset 4");

        if (head_has(head, head_len, 0, "RIFF") && head_has(head, head_len, 8, "AVI "))
            return probe_result(FMT_AVI, "magic 'RIFF' + 'AVI ' at offset 8");

        if (head_has(head, head_len, 0, "FLV"))
            return probe_result(FMT_FLV, "magic 'FLV'");

        /* ASF header GUID, stored mixed-endian: 30 26 B2 75 ... */
        if (head_has_n(head, head_len, 0, (const unsigned char*)"\x30\x26\xB2\x75", 4))
            return probe_result(FMT_ASF, "ASF header GUID 30 26 B2 75");

        /* MPEG program stream: a sequence header (BA) or a GOP header (B3).
           MPEG-TS has no signature inside the head: its packets are 188 bytes
           wide, so only the extension identifies it. */
        if (head_has_n(head, head_len, 0, (const unsigned char*)"\x00\x00\x01\xBA", 4))
            return probe_result(FMT_MPEG, "MPEG sequence header 00 00 01 BA");
        if (head_has_n(head, head_len, 0, (const unsigned char*)"\x00\x00\x01\xB3", 4))
            return probe_result(FMT_MPEG, "MPEG GOP header 00 00 01 B3");

        if (head_has(head, head_len, 0, "OggS"))
            return probe_result(FMT_OGG, "magic 'OggS'");

        /* WebP: a RIFF chunk whose fourcc at offset 8 is 'WEBP'. */
        if (head_has(head, head_len, 0, "RIFF") && head_has(head, head_len, 8, "WEBP"))
            return probe_result(FMT_WEBP, "magic 'RIFF' + 'WEBP' at offset 8");

        /* The icon directory header: reserved 00 00, type 1 (icon) or 2 (cursor),
           followed by the entry count. A raw TGA header starts with the same four
           bytes as a cursor and a JBIG picture header (no resolution layers, one
           plane) starts with those of an icon, so the count decides. An animated
           cursor is a RIFF container carrying 'ACON'. */
        if (head_has_n(head, head_len, 0, (const unsigned char*)"\x00\x00\x01\x00", 4) &&
            head_len >= 6 && (head[4] || head[5]))
            return probe_result(FMT_ICO, "icon header 00 00 01 00 with a directory entry");
        if (head_has(head, head_len, 0, "RIFF") && head_has(head, head_len, 8, "ACON"))
            return probe_result(FMT_ANI, "magic 'RIFF' + 'ACON' at offset 8");
        if (head_len >= 6 && head[0] == 0 && head[1] == 0 && head[2] == 2 && head[3] == 0 &&
            (head[4] || head[5]))
            return probe_result(FMT_CUR, "cursor header 00 00 02 00");

        /* PCX: the container magic of a multi-page .dcx, or a page header. The
           whole 128-byte header is read before the fields are checked. */
        if (head_has_n(head, head_len, 0, (const unsigned char*)"\xB1\x68\xDE\x3A", 4))
            return probe_result(FMT_PCX, "DCX container magic B1 68 DE 3A");
        if (head[0] == 0x0A) {
            head_preload(p, stream, 128);
            head     = p->head;
            head_len = p->head_len;
            if (looks_like_pcx(head, head_len))
                return probe_result(FMT_PCX, "PCX header 0A with run-length encoded planes");
        }


        /* Netpbm: only P2/P3/P5/P6 are decodable; P1/P4 (PBM) are unsupported. */
        if (head_len >= 2 && head[0] == 'P' && head[1] >= '1' && head[1] <= '6') {
            switch (head[1]) {
                case '2': return probe_result(FMT_PGM, "Netpbm magic 'P2' (PGM)");
                case '5': return probe_result(FMT_PGM, "Netpbm magic 'P5' (PGM)");
                case '3': return probe_result(FMT_PPM, "Netpbm magic 'P3' (PPM)");
                case '6': return probe_result(FMT_PPM, "Netpbm magic 'P6' (PPM)");
                default:  return probe_unsupported(
                                "Netpbm bitmap magic 'P1'/'P4' (PBM) is not supported");
            }
        }

        if (looks_like_tga(head, head_len))
            return probe_result(FMT_TGA, "structurally valid TGA header");

        /* LibRaw's own identify(): it picks a decoder for the header it was
           handed, so a picked decoder means the head is a raw format LibRaw
           understands. identify() walks the tables after the magic, so the head
           is pre-read to its probe size first. Raw formats are TIFF containers,
           so the verdict counts only when the name does not already name TIFF or
           text: a plain `.tif` is a TIFF. */
        head_preload(p, stream, MEDIATYPE_HEAD_PROBE_BYTES);
        head     = p->head;
        head_len = p->head_len;
        MediaFormat ext_format = mediatype_format_from_extension(p->path);
        if (is_raw_image_header(head, head_len) &&
            ext_format != FMT_TIFF && ext_format != FMT_TXT)
            return probe_result(FMT_RAW, "header identified by LibRaw as camera raw");

        /* JPEG XR: the HD Photo container starts with its little-endian byte
           order mark 'II' and the compression marker BC. */
        if (head_len >= 3 && head[0] == 'I' && head[1] == 'I' && head[2] == 0xBC)
            return probe_result(FMT_JXR, "JPEG XR header 'II' with marker BC at offset 2");

        /* TIFF: the byte-order mark 'II'/'MM' followed by the version - 42 for
           classic TIFF, 43 for BigTIFF - in the file's own byte order. */
        if (head_len >= 4 && head[0] == head[1] && (head[0] == 'I' || head[0] == 'M')) {
            unsigned int version = head[0] == 'M'
                                 ? (head[2] << 8) | head[3]
                                 : (head[3] << 8) | head[2];
            if (version == 42)
                return probe_result(FMT_TIFF, "TIFF header 'II'/'MM' with version 42");
            if (version == 43)
                return probe_result(FMT_TIFF, "BigTIFF header 'II'/'MM' with version 43");
        }

        /* JBIG: no magic, so the 20-byte BIH of the first BIE decides. */
#if MEDIATYPE_HEAD_PROBE_BYTES < 20
        head_preload(p, stream, 20);
        head     = p->head;
        head_len = p->head_len;
#endif /* MEDIATYPE_HEAD_PROBE_BYTES < 20 */
        if (looks_like_jbig(head, head_len))
            return probe_result(FMT_JBIG, "JBIG picture header (BIH) with picture geometry");

        /* WBMP: no magic, so the type byte plus the septets decide. */
        if (looks_like_wbmp(head, head_len))
            return probe_result(FMT_WBMP,
                                "WBMP header: type 0, extended header, width and "
                                "height septets");

        /* Lerc: the blob key at offset 0 says which codec the stream is. */
        {
            const char* key = NULL;
            if (looks_like_lerc(head, head_len, &key))
                return probe_result(FMT_LERC,
                                    key[0] == 'L' ? "Lerc blob key 'Lerc2 '"
                                                  : "Lerc blob key 'CntZImage '");
        }

    }

    {
        int at = skip_bom_and_ws(head, head_len);
        if (head_has(head, head_len, (size_t)at, "<svg"))
            return probe_result(FMT_SVG, "tag '<svg'");
        if (head_has(head, head_len, (size_t)at, "<?xml")) {
            if (head_contains_ci(head, head_len, "svg"))
                return probe_result(FMT_SVG,
                                    "XML declaration carrying an <svg> element");
            return probe_unsupported("XML that is not an SVG document");
        }
    }

    /* The text rule decides only when neither the header nor the extension
       identified the file. */
    if (looks_like_text(head, head_len)) {
        HeaderProbe r = probe_result(FMT_TXT,
                                     "content looks like plain text");
        r.conclusive = false;
        return r;
    }

    return probe_result(FMT_UNKNOWN, "no known header signature");
}

/* ---------------------------------------------------------------- formats */

static const char* g_format_names[] = {
    "unknown", "bmp", "jpg", "png", "gif", "svg", "psd", "tga", "ppm", "pgm",
    "ico", "cur", "ani", "txt", "mp4", "mkv", "avi", "flv", "asf", "mpeg",
    "mpegts", "ogg", "webp", "raw", "pcx", "tiff", "jbig", "lerc", "jp2", "jxl",
    "farbfeld", "jxr", "avif", "wbmp", "sun raster", "sgi", "dds"
};

static const MediaKind g_format_kinds[] = {
    KIND_UNKNOWN, KIND_IMAGE, KIND_IMAGE, KIND_IMAGE, KIND_IMAGE, KIND_IMAGE,
    KIND_IMAGE, KIND_IMAGE, KIND_IMAGE, KIND_IMAGE, KIND_IMAGE, KIND_IMAGE,
    KIND_IMAGE, KIND_TEXT, KIND_VIDEO, KIND_VIDEO, KIND_VIDEO, KIND_VIDEO,
    KIND_VIDEO, KIND_VIDEO, KIND_VIDEO, KIND_VIDEO, KIND_IMAGE, KIND_IMAGE,
    KIND_IMAGE, KIND_IMAGE, KIND_IMAGE, KIND_IMAGE, KIND_IMAGE, KIND_IMAGE,
    KIND_IMAGE, KIND_IMAGE, KIND_IMAGE, KIND_IMAGE, KIND_IMAGE, KIND_IMAGE, KIND_IMAGE
};

/* Supported extensions. The header beats the extension. Every container here is
   one FFmpeg demuxes: mp4/mov (ISOMBFF), matroska/webm, avi, flv, asf, MPEG
   program streams, MPEG-TS and Ogg. */
static const struct { const char* ext; MediaFormat fmt; } g_ext_table[] = {
    {"bmp",  FMT_BMP}, {"jpg",  FMT_JPG}, {"jpeg", FMT_JPG}, {"jpe",  FMT_JPG},
    {"jif",  FMT_JPG}, {"jfif", FMT_JPG}, {"jfi",  FMT_JPG}, {"png",  FMT_PNG},
    {"apng", FMT_PNG}, {"gif",  FMT_GIF}, {"svg",  FMT_SVG}, {"psd",  FMT_PSD},
    {"tga",  FMT_TGA}, {"ppm",  FMT_PPM}, {"pgm",  FMT_PGM}, {"ico",  FMT_ICO},
    {"cur",  FMT_CUR}, {"ani",  FMT_ANI},
    {"pcx",  FMT_PCX}, {"pcc",  FMT_PCX}, {"dcx",  FMT_PCX},
    {"tif",  FMT_TIFF}, {"tiff", FMT_TIFF},
    {"jbg",  FMT_JBIG}, {"jbig", FMT_JBIG},
    {"lerc1", FMT_LERC}, {"lerc2", FMT_LERC},
    {"j2c",  FMT_JP2}, {"j2k",  FMT_JP2}, {"jp2",  FMT_JP2}, {"jpf",  FMT_JP2},
    {"jpm",  FMT_JP2}, {"jpg2", FMT_JP2}, {"jpc",  FMT_JP2}, {"jpx",  FMT_JP2},
    {"jpt",  FMT_JP2},
    {"jxl",  FMT_JXL},
    {"ff",   FMT_FF},
    {"jxr",  FMT_JXR}, {"hdp", FMT_JXR}, {"wdp", FMT_JXR},
    {"avif", FMT_AVIF}, {"avifs", FMT_AVIF},
    {"wbmp", FMT_WBMP},
    {"ras",  FMT_RAST}, {"sun",   FMT_RAST}, {"sunras", FMT_RAST},
    {"im1",  FMT_RAST}, {"im8",   FMT_RAST}, {"im24",   FMT_RAST}, {"im32", FMT_RAST},
    {"sgi",  FMT_SGI}, {"rgb",   FMT_SGI},  {"rgba",   FMT_SGI},
    {"bw",   FMT_SGI}, {"int",   FMT_SGI},  {"inta",   FMT_SGI},
    {"dds",  FMT_DDS},
    {"txt",  FMT_TXT}, {"md",   FMT_TXT},
    {"mp4",  FMT_MP4}, {"mov",  FMT_MP4}, {"m4v",  FMT_MP4}, {"3gp",  FMT_MP4},
    {"3g2",  FMT_MP4},
    {"mkv",  FMT_MKV}, {"mk3d", FMT_MKV}, {"webm", FMT_MKV},
    {"avi",  FMT_AVI}, {"flv",  FMT_FLV},
    {"asf",  FMT_ASF}, {"wmv",  FMT_ASF},
    {"mpg",  FMT_MPEG}, {"mpeg", FMT_MPEG}, {"m2v",  FMT_MPEG}, {"vob",  FMT_MPEG},
    {"ts",   FMT_MPEGTS}, {"mts", FMT_MPEGTS}, {"m2ts", FMT_MPEGTS},
    {"ogv",  FMT_OGG},
    {"webp", FMT_WEBP},
    /* Camera raw: the extensions every raw format is known under. The header
       still decides when it is conclusive. Kept in step with
       RAW_IMAGE_FORMAT_EXTENSIONS (config_keys.c). */
    {"3fr",  FMT_RAW}, {"ari",  FMT_RAW}, {"arw",  FMT_RAW}, {"bay",  FMT_RAW},
    {"braw", FMT_RAW}, {"crw",  FMT_RAW}, {"cr2",  FMT_RAW}, {"cr3",  FMT_RAW},
    {"cap",  FMT_RAW}, {"data", FMT_RAW}, {"dcs",  FMT_RAW}, {"dcr",  FMT_RAW},
    {"dng",  FMT_RAW}, {"drf",  FMT_RAW}, {"eip",  FMT_RAW}, {"erf",  FMT_RAW},
    {"fff",  FMT_RAW}, {"gpr",  FMT_RAW}, {"iiq",  FMT_RAW}, {"k25",  FMT_RAW},
    {"kdc",  FMT_RAW}, {"mdc",  FMT_RAW}, {"mef",  FMT_RAW}, {"mos",  FMT_RAW},
    {"mrw",  FMT_RAW}, {"nef",  FMT_RAW}, {"nrw",  FMT_RAW}, {"obm",  FMT_RAW},
    {"orf",  FMT_RAW}, {"pef",  FMT_RAW}, {"ptx",  FMT_RAW}, {"pxn",  FMT_RAW},
    {"r3d",  FMT_RAW}, {"raf",  FMT_RAW}, {"raw",  FMT_RAW}, {"rwl",  FMT_RAW},
    {"rw2",  FMT_RAW}, {"rwz",  FMT_RAW}, {"sr2",  FMT_RAW}, {"srf",  FMT_RAW},
    {"srw",  FMT_RAW}, {"x3f",  FMT_RAW}
};

MediaFormat mediatype_format_from_extension(const char* path)
{
    if (!path) return FMT_UNKNOWN;
    const char* dot = strrchr(path, '.');
    if (!dot || dot[1] == '\0') return FMT_UNKNOWN;

    for (size_t i = 0; i < countof(g_ext_table); ++i) {
        if (_stricmp(dot + 1, g_ext_table[i].ext) == 0) return g_ext_table[i].fmt;
    }
    return FMT_UNKNOWN;
}

MediaKind mediatype_kind_of_format(MediaFormat fmt)
{
    if (fmt <= FMT_UNKNOWN || fmt >= FMT_COUNT) return KIND_UNKNOWN;
    return g_format_kinds[fmt];
}

const char* mediatype_format_name(MediaFormat fmt)
{
    if (fmt <= FMT_UNKNOWN || fmt >= FMT_COUNT) return "unknown";
    return g_format_names[fmt];
}

const char* mediatype_kind_name(MediaKind kind)
{
    switch (kind) {
        case KIND_IMAGE: return "image";
        case KIND_TEXT:  return "text";
        case KIND_VIDEO: return "video";
        default:         return "unknown";
    }
}

/* -------------------------------------------------------------- full probe */

/* Build the probe from a head already read. `stream` is the handle the head came
   from (NULL when the head is the caller's own bytes): the raw rule pre-reads
   further through it. */
static bool mediatype_probe_stream(const char* path, const unsigned char* head,
                                   size_t head_len, FILE* stream, MediaProbe* out)
{
    app_assert(out != NULL);
    app_assert(path != NULL);
    memset(out, 0, sizeof(*out));

    out->head     = (unsigned char*)malloc(head_len ? head_len : 1);
    if (!out->head) head_len = 0;      /* nothing held: the sniff sees an empty head */
    if (head && head_len) memcpy(out->head, head, head_len);
    out->head_len = head_len;

    out->path      = heap_strdup(path);
    out->header    = mediatype_probe_header(out, stream);
    head_len       = out->head_len;   /* the raw rule may have pre-read more */
    out->extension = heap_strdup("");

    const char* dot = path ? strrchr(path, '.') : NULL;
    if (dot && dot[1]) {
        free(out->extension);
        out->extension = heap_strdup(dot + 1);
    }

    MediaFormat ext = mediatype_format_from_extension(path);

    /* MPEG-TS is the one format the head can never confirm - its sync byte sits
       188 bytes in - so there plainly-text bytes outweigh the extension:
       'app.ts' is TypeScript, not a transport stream. */
    bool text_displaces_extension = ext != FMT_UNKNOWN && ext != FMT_TXT &&
                                    min_header_bytes(ext) == 0 &&
                                    head_is_unambiguous_text(head, head_len);

    if (out->header.conclusive) {
        /* A real signature is decisive: a header always beats the extension. */
        out->format      = out->header.format;
        out->kind        = out->header.kind;
        out->from_header = true;
    } else if (ext != FMT_UNKNOWN && !text_displaces_extension) {
        out->format      = ext;
        out->kind        = mediatype_kind_of_format(ext);
        out->from_header = false;
    } else if (out->header.format != FMT_UNKNOWN) {
        /* No signature, no known extension: the weak "looks like text" rule. */
        out->format      = out->header.format;
        out->kind        = out->header.kind;
        out->from_header = true;
    } else {
        out->format      = FMT_UNKNOWN;
        out->kind        = KIND_UNKNOWN;
        out->from_header = false;
    }

    Buf b; buf_init(&b);

    if (out->kind == KIND_UNKNOWN) {
        buf_append_str(&b, "unrecognised file type: ");
        buf_append_str(&b, out->header.rule);

        if (out->header.conclusive && ext != FMT_UNKNOWN) {
            /* The extension names a supported type; the header rules it out. */
            buf_append_str(&b, "; the extension '.");
            buf_append_str(&b, out->extension);
            buf_append_str(&b, "' (");
            buf_append_str(&b, mediatype_format_name(ext));
            buf_append_str(&b, ") is supported, but the header rules it out");
        } else if (out->extension[0]) {
            buf_append_str(&b, " and the extension '.");
            buf_append_str(&b, out->extension);
            buf_append_str(&b, "' is not a supported media type");
        } else {
            buf_append_str(&b, " and there is no extension to fall back on");
        }
    } else {
        buf_append_str(&b, mediatype_kind_name(out->kind));
        buf_append_str(&b, " (");
        buf_append_str(&b, mediatype_format_name(out->format));
        buf_append_str(&b, ") identified by ");
        buf_append_str(&b, out->from_header ? out->header.rule : "the file extension");

        if (out->from_header && ext != FMT_UNKNOWN && ext != out->header.format) {
            buf_append_str(&b, "; the extension '");
            buf_append_str(&b, out->extension);
            buf_append_str(&b, "' says ");
            buf_append_str(&b, mediatype_format_name(ext));
            buf_append_str(&b, out->header.conclusive ? ", but the header wins"
                                                     : ", but the contents are plain text");
        }

        if (!out->from_header && out->header.format != FMT_UNKNOWN &&
            out->header.format != out->format) {
            buf_append_str(&b, "; the contents only look like ");
            buf_append_str(&b, mediatype_format_name(out->header.format));
            buf_append_str(&b, " (");
            buf_append_str(&b, out->header.rule);
            buf_append_str(&b, "), so the extension decides");
        }

        int need = min_header_bytes(out->format);
        if (need > 0 && head_len > 0 && head_len < (size_t)need) {
            char* n = heap_format("%u of %u", (unsigned)head_len, (unsigned)need);
            buf_append_str(&b, "; the header is truncated (");
            buf_append_str(&b, n);
            buf_append_str(&b, " bytes readable)");
            free(n);
        }
    }

    /* The unknown-kind branch already carries "the file is empty". */
    if (head_len == 0 && out->kind != KIND_UNKNOWN)
        buf_append_str(&b, "; the file is empty");

    out->detail  = buf_take(&b);
    return out->kind != KIND_UNKNOWN;
}

bool mediatype_detect(const char* path, const unsigned char* head, size_t head_len,
                      MediaProbe* out)
{
    if (head_len > MEDIATYPE_HEAD_BYTES) head_len = MEDIATYPE_HEAD_BYTES;
    return mediatype_probe_stream(path, head, head_len, NULL, out);
}

/* Read the head from the file and detect. The open handle stays in the probe
   for the decoder that reads the same file. false on a read error (util_last_error()). */
bool mediatype_probe_file(Config* cfg, const char* path, MediaProbe* out)
{
    app_assert(path != NULL);
    app_assert(out != NULL);
    memset(out, 0, sizeof(*out));

    FILE* f = file_open_read(cfg, path);
    if (!f) {
        /* The read failure goes into the probe's own detail. */
        out->path        = heap_strdup(path);
        out->extension   = heap_strdup("");
        out->format      = FMT_UNKNOWN;
        out->kind        = KIND_UNKNOWN;
        out->header.rule = "the file could not be read";
        /* The reader's message already names the file. */
        out->detail      = heap_strdup(util_last_error());
        return false;
    }

    unsigned char head[MEDIATYPE_HEAD_BYTES];
    size_t head_len = fread(head, 1, MEDIATYPE_HEAD_BYTES, f);

    /* Detection zeroes the probe, so the handle is recorded afterwards. */
    mediatype_probe_stream(path, head, head_len, f, out);
    out->stream = f;
    return true;
}

void mediatype_probe_fini(MediaProbe* p)
{
    app_assert(p != NULL);
    if (p->stream) fclose(p->stream);
    free(p->path);
    free(p->detail);
    free(p->extension);
    free(p->head);
    DBG_memset(p, sizeof(MediaProbe));
}

const char* mediatype_error_text(const MediaProbe* p)
{
    app_assert(p != NULL);
    return error_get(p->detail);
}

#ifndef WITHOUT_TESTS
bool test_mediatype_probe_file(const char* path, MediaProbe* out)
{
    return mediatype_probe_file(app_config(test_app()), path, out);
}

int test_mediatype_supported_extension_count(void)
{
    return (int)countof(g_ext_table);
}

const char* test_mediatype_supported_extension(int index)
{
    if (index < 0 || index >= test_mediatype_supported_extension_count()) return NULL;
    return g_ext_table[index].ext;
}
#endif // !WITHOUT_TESTS
