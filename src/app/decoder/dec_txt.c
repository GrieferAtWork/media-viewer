#include "../definc.h"

#include "dec_txt.h"

#include <string.h>

#include "../util.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   A text media becomes UTF-8 with LF line endings. The encoding comes from a
   BOM; without one, the pattern of NUL bytes says UTF-16 or UTF-32, bytes that
   form valid UTF-8 stay UTF-8, and everything else is CP1252. A code point the
   source encoding cannot express becomes U+FFFD.
   -------------------------------------------------------------------------- */

typedef enum TextEncoding {
    ENC_UTF8,
    ENC_UTF16_LE,
    ENC_UTF16_BE,
    ENC_UTF32_LE,
    ENC_UTF32_BE,
    ENC_CP1252
} TextEncoding;

/* What a sequence that its encoding cannot express decodes to. */
static const unsigned int bad_code_point = 0xFFFFFFFFu;

/* cp1252: 0x00-0x7F and 0xA0-0xFF are Latin-1; only 0x80-0x9F differ. The five
   code points the code page leaves undefined keep their own value. */
static const unsigned short g_cp1252_high[32] = {
    0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
    0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
    0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
    0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178
};

static unsigned int utf8_code_point(const unsigned char* d, size_t len, size_t i, size_t* used)
{
    unsigned char c = d[i];
    if (c < 0x80) { *used = 1; return c; }

    if (c >= 0xC2 && c <= 0xDF && i + 1 < len && (d[i + 1] & 0xC0) == 0x80) {
        *used = 2;
        return ((unsigned)(c & 0x1F) << 6) | (d[i + 1] & 0x3F);
    }
    if (c >= 0xE0 && c <= 0xEF && i + 2 < len &&
        (d[i + 1] & 0xC0) == 0x80 && (d[i + 2] & 0xC0) == 0x80 &&
        !(c == 0xE0 && d[i + 1] < 0xA0) && !(c == 0xED && d[i + 1] >= 0x80)) {
        *used = 3;
        return ((unsigned)(c & 0x0F) << 12) | ((unsigned)(d[i + 1] & 0x3F) << 6) |
               (d[i + 2] & 0x3F);
    }
    if (c >= 0xF0 && c <= 0xF4 && i + 3 < len &&
        (d[i + 1] & 0xC0) == 0x80 && (d[i + 2] & 0xC0) == 0x80 && (d[i + 3] & 0xC0) == 0x80) {
        *used = 4;
        return ((unsigned)(c & 0x07) << 18) | ((unsigned)(d[i + 1] & 0x3F) << 12) |
               ((unsigned)(d[i + 2] & 0x3F) << 6) | (d[i + 3] & 0x3F);
    }

    *used = 1;
    return bad_code_point;
}

static unsigned int utf16_code_point(const unsigned char* d, size_t len, size_t i,
                                     bool big_endian, size_t* used)
{
    if (i + 1 >= len) { *used = len - i; return bad_code_point; }

    unsigned int u = big_endian ? ((unsigned)d[i] << 8) | d[i + 1]
                                : ((unsigned)d[i + 1] << 8) | d[i];
    *used = 2;

    if (u >= 0xD800u && u <= 0xDBFFu && i + 3 < len) {
        unsigned int v = big_endian ? ((unsigned)d[i + 2] << 8) | d[i + 3]
                                    : ((unsigned)d[i + 3] << 8) | d[i + 2];
        if (v >= 0xDC00u && v <= 0xDFFFu) {
            *used = 4;
            return 0x10000u + ((u - 0xD800u) << 10) + (v - 0xDC00u);
        }
    }
    return (u >= 0xD800u && u <= 0xDFFFu) ? bad_code_point : u;
}

static unsigned int utf32_code_point(const unsigned char* d, size_t len, size_t i,
                                     bool big_endian, size_t* used)
{
    if (i + 3 >= len) { *used = len - i; return bad_code_point; }

    unsigned int cp = big_endian ? ((unsigned)d[i]     << 24) | ((unsigned)d[i + 1] << 16) |
                                  ((unsigned)d[i + 2] << 8)  | d[i + 3]
                                 : ((unsigned)d[i + 3] << 24) | ((unsigned)d[i + 2] << 16) |
                                   ((unsigned)d[i + 1] << 8)  | d[i];
    *used = 4;

    return (cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) ? bad_code_point : cp;
}

static unsigned int next_code_point(const unsigned char* d, size_t len, size_t i,
                                    TextEncoding enc, size_t* used)
{
    unsigned int cp;
    switch (enc) {
        case ENC_UTF8:     cp = utf8_code_point(d, len, i, used); break;
        case ENC_UTF16_LE: cp = utf16_code_point(d, len, i, false, used); break;
        case ENC_UTF16_BE: cp = utf16_code_point(d, len, i, true,  used); break;
        case ENC_UTF32_LE: cp = utf32_code_point(d, len, i, false, used); break;
        case ENC_UTF32_BE: cp = utf32_code_point(d, len, i, true,  used); break;
        default:           *used = 1;
                          cp = d[i] >= 0x80 && d[i] <= 0x9F ? g_cp1252_high[d[i] - 0x80]
                                                           : d[i];
                          break;
    }
    return cp == bad_code_point ? 0xFFFDu : cp;
}

static TextEncoding detect_encoding(const unsigned char* d, size_t len)
{
    if (len >= 4) {
        if (d[0] == 0x00 && d[1] == 0x00 && d[2] == 0xFE && d[3] == 0xFF) return ENC_UTF32_BE;
        if (d[0] == 0xFF && d[1] == 0xFE && d[2] == 0x00 && d[3] == 0x00) return ENC_UTF32_LE;
    }
    if (len >= 3 && d[0] == 0xEF && d[1] == 0xBB && d[2] == 0xBF) return ENC_UTF8;
    if (len >= 2) {
        if (d[0] == 0xFF && d[1] == 0xFE) return ENC_UTF16_LE;
        if (d[0] == 0xFE && d[1] == 0xFF) return ENC_UTF16_BE;
    }

    /* UTF-32 leaves three of every four bytes zero, UTF-16 every second one.
       The phase pattern has to hold for every byte of the phase, so a stray
       NUL in a UTF-8 or CP1252 file does not fool it. */
    size_t nul[4] = { 0, 0, 0, 0 }, pos[4] = { 0, 0, 0, 0 };
    size_t nul_count = 0;
    for (size_t i = 0; i < len; ++i) {
        ++pos[i & 3];
        if (!d[i]) { ++nul[i & 3]; ++nul_count; }
    }

    if (nul_count) {
        if (len >= 4 && nul[1] == pos[1] && nul[2] == pos[2] && nul[3] == pos[3]) return ENC_UTF32_LE;
        if (len >= 4 && nul[0] == pos[0] && nul[1] == pos[1] && nul[2] == pos[2]) return ENC_UTF32_BE;
        if (len >= 2 && nul[1] == pos[1] && nul[3] == pos[3]) return ENC_UTF16_LE;
        if (len >= 2 && nul[0] == pos[0] && nul[2] == pos[2]) return ENC_UTF16_BE;
    }

    for (size_t i = 0; i < len; ) {
        size_t used = 0;
        if (utf8_code_point(d, len, i, &used) == bad_code_point) return ENC_CP1252;
        i += used;
    }
    return ENC_UTF8;
}

static void append_utf8(Buf* b, unsigned int cp)
{
    char u[4];
    if (cp < 0x80u) {
        u[0] = (char)cp;
        buf_append(b, u, 1);
    } else if (cp < 0x800u) {
        u[0] = (char)(0xC0u | (cp >> 6));
        u[1] = (char)(0x80u | (cp & 0x3Fu));
        buf_append(b, u, 2);
    } else if (cp < 0x10000u) {
        u[0] = (char)(0xE0u | (cp >> 12));
        u[1] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        u[2] = (char)(0x80u | (cp & 0x3Fu));
        buf_append(b, u, 3);
    } else {
        u[0] = (char)(0xF0u | (cp >> 18));
        u[1] = (char)(0x80u | ((cp >> 12) & 0x3Fu));
        u[2] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        u[3] = (char)(0x80u | (cp & 0x3Fu));
        buf_append(b, u, 4);
    }
}

static void decode_to_utf8(const unsigned char* d, size_t len, Buf* out)
{
    TextEncoding enc = detect_encoding(d, len);
    size_t used = 0;
    size_t i = 0;

    if (len > 0 && next_code_point(d, len, 0, enc, &used) == 0xFEFFu) i = used;

    while (i < len) {
        unsigned int cp = next_code_point(d, len, i, enc, &used);
        i += used;

        if (cp == '\r') {
            buf_append(out, "\n", 1);
            size_t used2 = 0;
            if (i < len && next_code_point(d, len, i, enc, &used2) == '\n') i += used2;
        } else {
            append_utf8(out, cp);
        }
    }
}

LoadStatus dec_txt_read(ByteSource* src, TextDoc* out,
                        CancelCheckFn cancel, void* cancel_cookie)
{
    out->data = NULL;
    out->len  = 0;

    Buf raw; buf_init(&raw);
    unsigned char chunk[4096];
    size_t got;

    while ((got = source_read(src, chunk, sizeof chunk)) > 0) {
        if (cancel && cancel(cancel_cookie)) { buf_free(&raw); return LOAD_CANCELLED; }
        if (!buf_reserve(&raw, raw.len + got)) {
            buf_free(&raw);
            util_set_error("out of memory while reading the text");
            return LOAD_ERROR;
        }
        buf_append(&raw, chunk, got);
    }

    /* A code point takes at most three UTF-8 bytes more than nothing, so one
       reservation covers the whole document. */
    Buf utf8; buf_init(&utf8);
    if (!buf_reserve(&utf8, raw.len * 3)) {
        buf_free(&raw);
        util_set_error("out of memory while decoding the text");
        return LOAD_ERROR;
    }

    decode_to_utf8(raw.data, raw.len, &utf8);
    buf_free(&raw);

    out->len  = utf8.len;
    out->data = buf_take(&utf8);
    if (!out->data) {
        out->len = 0;
        util_set_error("out of memory while decoding the text");
        return LOAD_ERROR;
    }
    return LOAD_OK;
}
