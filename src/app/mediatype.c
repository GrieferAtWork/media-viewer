#include "definc.h"
//

#include <windows.h>
#include <stddef.h>
#include <string.h>

#include "mediatype.h"
#include "config.h"
#include "util.h"

/* --------------------------------------------------------------------------
   Rules are ordered from the most specific magic to the most general. The
   sniff is pure: it never opens a file and never allocates, so it can be
   unit-tested with a 64-byte array (see test_phase3.c).
   -------------------------------------------------------------------------- */

static int head_has(const unsigned char* h, size_t len, size_t at, const char* lit)
{
    if (!h) return 0;
    size_t n = strlen(lit);
    if (at + n > len) return 0;
    for (size_t i = 0; i < n; ++i)
        if (h[at + i] != (unsigned char)lit[i]) return 0;
    return 1;
}

static int head_has_n(const unsigned char* h, size_t len, size_t at,
                      const unsigned char* lit, size_t n)
{
    if (!h) return 0;
    if (at + n > len) return 0;
    for (size_t i = 0; i < n; ++i)
        if (h[at + i] != lit[i]) return 0;
    return 1;
}

static int head_contains(const unsigned char* h, size_t len, const char* lit)
{
    if (!h) return 0;
    size_t n = strlen(lit);
    if (n == 0 || n > len) return 0;
    for (size_t i = 0; i + n <= len; ++i)
        if (head_has(h, len, i, lit)) return 1;
    return 0;
}

static int head_contains_ci(const unsigned char* h, size_t len, const char* lit)
{
    if (!h) return 0;
    size_t n = strlen(lit);
    if (n == 0 || n > len) return 0;
    for (size_t i = 0; i + n <= len; ++i) {
        int ok = 1;
        for (size_t j = 0; j < n; ++j) {
            unsigned char a = h[i + j], b = (unsigned char)lit[j];
            if (a >= 'A' && a <= 'Z') a = (unsigned char)(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = (unsigned char)(b - 'A' + 'a');
            if (a != b) { ok = 0; break; }
        }
        if (ok) return 1;
    }
    return 0;
}

static HeaderProbe probe_result(MediaFormat fmt, int complete,
                                const char* rule)
{
    HeaderProbe r;
    r.format    = fmt;
    r.kind      = mediatype_kind_of_format(fmt);
    r.complete  = complete;
    r.conclusive = (fmt != FMT_UNKNOWN);
    r.rule      = rule;
    return r;
}

/* The header identified the family but no handler can decode it. The answer is
   settled, so the extension must not second-guess it. */
static HeaderProbe probe_unsupported(const char* rule)
{
    HeaderProbe r = probe_result(FMT_UNKNOWN, 0, rule);
    r.conclusive = 1;
    return r;
}

/* A binary header always carries at least one byte that cannot occur in plain
   text: a control byte (below 0x20, or 0x7F) or a byte >= 0x80. A magic that
   matches inside a head made purely of printable ASCII is a coincidence - a
   text file can begin with "BM" or with "P3", and the sniff would then decide
   against the extension. SVG is exempt: an SVG file is text. */
static int head_is_binary(const unsigned char* h, size_t len)
{
    for (size_t i = 0; i < len; ++i)
        if (h[i] < 0x20 || h[i] >= 0x7F) return 1;
    return 0;
}

/* TGA has no leading magic, so it is identified structurally, using the
   18-byte TrueVision header that stb_image reads:
      0 id_length, 1 colormap_flag, 2 image_type, 3-4 colormap_start,
      5-6 colormap_size, 7 colormap_bits, 8-9 x_origin, 10-11 y_origin,
      12-13 width, 14-15 height, 16 bits_per_pixel, 17 descriptor.
   A self-consistent header of that shape is the signature. The accepted
   combinations are exactly the ones stbi__tga_info accepts, so what the sniff
   calls TGA is also what the decoder can read. Byte 0 (id_length) is
   arbitrary: stb simply skips that many bytes. */
static int looks_like_tga(const unsigned char* h, size_t len)
{
    if (len < 18) return 0;

    int cmap_flag = h[1];
    if (cmap_flag > 1) return 0;              /* stb: only RGB or indexed */

    int type = h[2];
    int w    = h[12] | (h[13] << 8);
    int ht   = h[14] | (h[15] << 8);
    int bpp  = h[16];
    if (w == 0 || ht == 0) return 0;

    if (cmap_flag == 1) {
        /* paletted: raw (1) or RLE (9); palette entries are 8/15/16/24/32 bits
           and the index is one or two bytes wide */
        if (type != 1 && type != 9) return 0;
        int cbits = h[7];
        if (cbits != 8 && cbits != 15 && cbits != 16 &&
            cbits != 24 && cbits != 32) return 0;
        if (h[5] == 0 && h[6] == 0) return 0; /* empty palette: nothing to index */
        if (bpp != 8 && bpp != 16) return 0;
    } else {
        /* no palette: 2 raw RGB, 3 raw greyscale, 10/11 their RLE variants */
        if (type != 2 && type != 3 && type != 10 && type != 11) return 0;
        if (h[3] != 0 || h[4] != 0 || h[5] != 0 || h[6] != 0) return 0;
        if (bpp != 8 && bpp != 15 && bpp != 16 && bpp != 24 && bpp != 32) return 0;
    }

    return 1;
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
static int nuls_are_utf16_or_utf32(const unsigned char* h, size_t len)
{
    int per4[4] = { 0, 0, 0, 0 };
    int odd = 0, even = 0;

    for (size_t i = 0; i < len; ++i) {
        if (h[i]) continue;
        ++per4[i & 3];
        if (i & 1) ++odd; else ++even;
    }

    if (odd == 0 || even == 0) return 1;             /* UTF-16 */
    if (len >= 4) {
        for (int r = 0; r < 4; ++r)
            if (per4[r] == 0) return 1;             /* UTF-32, one empty byte per unit */
    }
    return 0;
}

/* Plain text, UTF-8/ANSI/UTF-16/UTF-32: no magic bytes, so this is the
   fallback rule. It rejects anything with an unexplained control byte or a
   NUL pattern that is not a valid 16/32-bit encoding. */
static int looks_like_text(const unsigned char* h, size_t len)
{
    if (len == 0) return 0;

    if (head_has_n(h, len, 0, (const unsigned char*)"\xEF\xBB\xBF", 3)) return 1;

    size_t nul_count = 0;
    for (size_t i = 0; i < len; ++i)
        if (h[i] == 0) ++nul_count;

    if (nul_count) {
        if (len < 2 || !nuls_are_utf16_or_utf32(h, len)) return 0;

        size_t non_nul = 0, textish = 0;
        for (size_t i = 0; i < len; ++i) {
            unsigned char c = h[i];
            if (c == 0) continue;
            ++non_nul;
            if (c == 9 || c == 10 || c == 12 || c == 13 || c >= 32) ++textish;
        }
        if (non_nul == 0) return 0;          /* nothing but NULs: not text */
        if (textish * 2 < non_nul) return 0; /* mostly control bytes: binary */
        return 1;
    }

    for (size_t i = 0; i < len; ++i) {
        unsigned char c = h[i];
        if (c == 9 || c == 10 || c == 12 || c == 13) continue;   /* tab, LF, FF, CR */
        if (c >= 32) continue;              /* printable ASCII or any >= 0x80 byte */
        return 0;
    }
    return 1;
}

/* How many bytes a conclusive header needs before the format can be trusted.
   A sniff that matches the magic but stops short of this is "truncated", and
   the loader (Phase 4+) will produce a real decoder error for it. */
static int min_header_bytes(MediaFormat fmt)
{
    switch (fmt) {
        case FMT_BMP: return 26;
        case FMT_PNG: return 8;
        case FMT_JPG: return 3;
        case FMT_GIF: return 13;
        case FMT_PSD: return 26;
        case FMT_MKV: return 4;
        case FMT_MP4: return 12;
        case FMT_AVI: return 12;
        case FMT_FLV: return 3;
        case FMT_TGA: return 18;
        case FMT_PPM: return 2;
        case FMT_PGM: return 2;
        case FMT_SVG: return 4;
        case FMT_TXT: return 1;
        default:      return 0;
    }
}

HeaderProbe mediatype_probe_header(const unsigned char* head, size_t head_len)
{
    if (head_len > MEDIATYPE_HEAD_BYTES) head_len = MEDIATYPE_HEAD_BYTES;

    if (head_len == 0) return probe_result(FMT_UNKNOWN, 0, "the file is empty");

    if (head_is_binary(head, head_len)) {
        if (head_has(head, head_len, 0, "BM"))
            return probe_result(FMT_BMP, head_len >= 26, "magic 'BM'");

        if (head_has_n(head, head_len, 0, (const unsigned char*)"\x89PNG\r\n\x1a\n", 8))
            return probe_result(FMT_PNG, head_len >= 8,
                                "PNG signature 89 50 4E 47 0D 0A 1A 0A");

        if (head_has_n(head, head_len, 0, (const unsigned char*)"\xFF\xD8\xFF", 3))
            return probe_result(FMT_JPG, head_len >= 3, "JPEG signature FF D8 FF");

        if (head_has(head, head_len, 0, "GIF89a") || head_has(head, head_len, 0, "GIF87a"))
            return probe_result(FMT_GIF, head_len >= 13, "magic 'GIF89a'/'GIF87a'");

        if (head_has(head, head_len, 0, "8BPS"))
            return probe_result(FMT_PSD, head_len >= 26, "magic '8BPS'");

        /* EBML top-level tag. The DocType follows immediately in every real
           Matroska/WebM file, but four bytes are enough to name the family. */
        if (head_has_n(head, head_len, 0, (const unsigned char*)"\x1A\x45\xDF\xA3", 4))
            return probe_result(FMT_MKV, head_len >= 16, "EBML tag 1A 45 DF A3");

        if (head_has(head, head_len, 4, "ftyp"))
            return probe_result(FMT_MP4, head_len >= 12, "ISO box 'ftyp' at offset 4");

        if (head_has(head, head_len, 0, "RIFF") && head_has(head, head_len, 8, "AVI "))
            return probe_result(FMT_AVI, head_len >= 12, "magic 'RIFF' + 'AVI ' at offset 8");

        if (head_has(head, head_len, 0, "FLV"))
            return probe_result(FMT_FLV, head_len >= 3, "magic 'FLV'");

        /* Netpbm: only P2/P3/P5/P6 are decodable (stb's stbi__pnm_test rejects
           P1/P4). PBM bitmaps are therefore not recognised at all rather than
           promised as PPM. The rule names the magic byte that actually matched. */
        if (head_len >= 2 && head[0] == 'P' && head[1] >= '1' && head[1] <= '6') {
            switch (head[1]) {
                case '2': return probe_result(FMT_PGM, head_len >= 2, "Netpbm magic 'P2' (PGM)");
                case '5': return probe_result(FMT_PGM, head_len >= 2, "Netpbm magic 'P5' (PGM)");
                case '3': return probe_result(FMT_PPM, head_len >= 2, "Netpbm magic 'P3' (PPM)");
                case '6': return probe_result(FMT_PPM, head_len >= 2, "Netpbm magic 'P6' (PPM)");
                default:  return probe_unsupported(
                                "Netpbm bitmap magic 'P1'/'P4' (PBM) is not supported");
            }
        }

        if (looks_like_tga(head, head_len))
            return probe_result(FMT_TGA, head_len >= 18, "structurally valid TGA header");
    }

    {
        int at = skip_bom_and_ws(head, head_len);
        if (head_has(head, head_len, (size_t)at, "<svg"))
            return probe_result(FMT_SVG, head_len >= (size_t)at + 4, "tag '<svg'");
        if (head_has(head, head_len, (size_t)at, "<?xml")) {
            if (head_contains_ci(head, head_len, "svg"))
                return probe_result(FMT_SVG, head_len >= (size_t)at + 5,
                                    "XML declaration carrying an <svg> element");
            return probe_unsupported("XML that is not an SVG document");
        }
    }

    /* Plain text has no magic, so this is a weak rule: it only decides when
       neither a signature nor the extension identifies the file. */
    if (looks_like_text(head, head_len)) {
        HeaderProbe r = probe_result(FMT_TXT, head_len >= 1,
                                     "content looks like plain text");
        r.conclusive = 0;
        return r;
    }

    return probe_result(FMT_UNKNOWN, 0, "no known header signature");
}

/* ---------------------------------------------------------------- formats */

static const char* g_format_names[] = {
    "unknown", "bmp", "jpg", "png", "gif", "svg", "psd", "tga", "ppm", "pgm",
    "txt", "mp4", "mkv", "avi", "flv"
};

static const MediaKind g_format_kinds[] = {
    KIND_UNKNOWN, KIND_IMAGE, KIND_IMAGE, KIND_IMAGE, KIND_IMAGE, KIND_IMAGE,
    KIND_IMAGE, KIND_IMAGE, KIND_IMAGE, KIND_IMAGE, KIND_TEXT,
    KIND_VIDEO, KIND_VIDEO, KIND_VIDEO, KIND_VIDEO
};

/* Supported extensions. Header magic still wins over the extension, so a
   file with the wrong extension is displayed as what its bytes really are. */
static const struct { const char* ext; MediaFormat fmt; } g_ext_table[] = {
    {"bmp",  FMT_BMP}, {"jpg",  FMT_JPG}, {"jpeg", FMT_JPG}, {"png", FMT_PNG},
    {"apng", FMT_PNG}, {"gif",  FMT_GIF}, {"svg",  FMT_SVG}, {"psd", FMT_PSD},
    {"tga",  FMT_TGA}, {"ppm",  FMT_PPM}, {"pgm",  FMT_PGM}, {"txt", FMT_TXT},
    {"mp4",  FMT_MP4}, {"mov",  FMT_MP4}, {"mkv",  FMT_MKV}, {"avi", FMT_AVI},
    {"flv",  FMT_FLV}
};

MediaFormat mediatype_format_from_extension(const char* path)
{
    if (!path) return FMT_UNKNOWN;
    const char* dot = strrchr(path, '.');
    if (!dot || dot[1] == '\0') return FMT_UNKNOWN;

    for (size_t i = 0; i < sizeof(g_ext_table) / sizeof(g_ext_table[0]); ++i) {
        if (_stricmp(dot + 1, g_ext_table[i].ext) == 0) return g_ext_table[i].fmt;
    }
    return FMT_UNKNOWN;
}

MediaKind mediatype_kind_of_format(MediaFormat fmt)
{
    if (fmt <= FMT_UNKNOWN || fmt >= FMT_COUNT) return KIND_UNKNOWN;
    return g_format_kinds[fmt];
}

int mediatype_format_is_supported(MediaFormat fmt)
{
    return fmt != FMT_UNKNOWN && fmt < FMT_COUNT;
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

int mediatype_detect(const char* path, const unsigned char* head, size_t head_len,
                     MediaProbe* out)
{
    if (!out) return 0;
    if (head_len > MEDIATYPE_HEAD_BYTES) head_len = MEDIATYPE_HEAD_BYTES;
    memset(out, 0, sizeof(*out));

    out->path      = heap_strdup(path ? path : "");
    out->header    = mediatype_probe_header(head, head_len);
    out->extension = heap_strdup("");

    const char* dot = path ? strrchr(path, '.') : NULL;
    if (dot && dot[1]) {
        free(out->extension);
        out->extension = heap_strdup(dot + 1);
    }

    MediaFormat ext = mediatype_format_from_extension(path);

    if (out->header.conclusive) {
        /* A real signature is decisive: a header always beats the extension. */
        out->format      = out->header.format;
        out->kind        = out->header.kind;
        out->from_header = 1;
    } else if (ext != FMT_UNKNOWN) {
        out->format      = ext;
        out->kind        = mediatype_kind_of_format(ext);
        out->from_header = 0;
    } else if (out->header.format != FMT_UNKNOWN) {
        /* No signature, no known extension: the weak "looks like text" rule. */
        out->format      = out->header.format;
        out->kind        = out->header.kind;
        out->from_header = 1;
    } else {
        out->format      = FMT_UNKNOWN;
        out->kind        = KIND_UNKNOWN;
        out->from_header = 0;
    }

    Buf b; buf_init(&b);

    if (out->kind == KIND_UNKNOWN) {
        buf_append_str(&b, "unrecognised file type: ");
        buf_append_str(&b, out->header.rule);

        if (out->header.conclusive && ext != FMT_UNKNOWN) {
            /* The extension names a type the app can handle, but the header
               identified a family no decoder supports: say so, rather than
               claiming the extension itself is unsupported. */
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
            buf_append_str(&b, ", but the header wins");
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

    /* An empty head is worth saying once: the unknown-kind branch already
       carries "the file is empty" as its rule. */
    if (head_len == 0 && out->kind != KIND_UNKNOWN)
        buf_append_str(&b, "; the file is empty");

    out->detail  = buf_take(&b);
    out->allowed = mediatype_allowed(out, 0);
    return out->kind != KIND_UNKNOWN;
}

/* A probe is short-lived: it describes one item for one filtering decision and
   is freed straight away. `allowed` is therefore a snapshot of the config at
   probe time - code that decides later asks mediatype_allowed() again. */
int mediatype_probe_file(const char* path, MediaProbe* out)
{
    if (!path || !out) return 0;

    size_t len = 0;
    char* head = heap_read_file_head(path, MEDIATYPE_HEAD_BYTES, &len);
    if (!head) {
        /* The reason belongs to this item, not to the process-wide "last
           error": copy it into the probe so the error view can show it. */
        memset(out, 0, sizeof(*out));
        out->path      = heap_strdup(path);
        out->extension = heap_strdup("");
        out->format    = FMT_UNKNOWN;
        out->kind      = KIND_UNKNOWN;
        out->header.rule = "the file could not be read";
        out->detail    = heap_format("could not read '%s': %s",
                                     path, util_last_error());
        out->allowed   = 0;
        return 0;
    }

    mediatype_detect(path, (const unsigned char*)head, len, out);
    free(head);
    return 1;
}

void mediatype_probe_free(MediaProbe* p)
{
    if (!p) return;
    free(p->path);
    free(p->detail);
    free(p->extension);
    memset(p, 0, sizeof(*p));
}

int mediatype_allowed(const MediaProbe* p, int is_initial_file)
{
    if (!p) return 0;
    if (is_initial_file) return 1;   /* the launched file is never filtered */
    if (p->kind == KIND_UNKNOWN) return 0;

    int on;
    config_lock();
    const Config* c = config();
    switch (p->kind) {
        case KIND_IMAGE: on = c->enable_images; break;
        case KIND_TEXT:  on = c->enable_text;   break;
        case KIND_VIDEO: on = c->enable_videos; break;
        default:         on = 0;                break;
    }
    config_unlock();
    return on;
}

const char* mediatype_error_text(const MediaProbe* p)
{
    return p ? error_get(p->detail) : "";
}
