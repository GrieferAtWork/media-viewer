#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "test_phase0_harness.h"

#include "../util.h"
#include "../cli.h"
#include "../dynlib/shlwapi.h"

#include <stdlib.h>
#include <string.h>

/* --------------------------------------------------------------------------
 * Phase 0, the utility layer (`src/app/util.c`): the growable buffer, raw
 * heap blocks, string duplication/conversion, formatted allocation, path
 * helpers, file reads/writes, error slots and DPI scaling. Everything here is
 * headless: no window, no media, no threads other than the one spawned by
 * T0.20 to prove the last-error slot is per-thread.
 * -------------------------------------------------------------------------- */

/* -------------------------------------------------------------- T0.10 */

static void t0_10_growable_buffer(void)
{
    Buf b;
    buf_init(&b);
    expect(b.data == NULL && b.len == 0 && b.cap == 0,
           "buf_init left a buffer with data=%p len=%lu cap=%lu",
           (void*)b.data, (unsigned long)b.len, (unsigned long)b.cap);

    /* Taking from an untouched buffer yields an empty string, not NULL. */
    char* empty = buf_take(&b);
    expect(empty != NULL && empty[0] == '\0',
           "buf_take on an empty buffer returned %s", empty ? "(empty)" : "NULL");
    free(empty);

    /* Reserving grows the capacity without touching the length, and repeated
     * reservations never shrink it. */
    expect(buf_reserve(&b, 100), "buf_reserve(100) failed on a fresh buffer");
    expect(b.data != NULL && b.cap >= 101 && b.len == 0,
           "buf_reserve(100) gave cap=%lu (need 101) with len=%lu",
           (unsigned long)b.cap, (unsigned long)b.len);
    size_t cap_before = b.cap;
    expect(buf_reserve(&b, 1) && b.cap == cap_before,
           "buf_reserve(1) on a %lu-byte capacity reallocated to %lu",
           (unsigned long)cap_before, (unsigned long)b.cap);

    /* Appends track the length and keep the contents NUL-terminated. */
    buf_append(&b, "abc", 3);
    expect(b.len == 3 && strcmp(b.data, "abc") == 0,
           "buf_append(\"abc\") produced len=%lu data='%s'",
           (unsigned long)b.len, b.data ? b.data : "(null)");

    buf_append_str(&b, NULL);
    expect(b.len == 3, "buf_append_str(NULL) changed the length to %lu",
           (unsigned long)b.len);

    /* Embedded NULs are data: the length is exact, the terminator sits after it. */
    static const char binary[4] = { 'x', '\0', 'y', '\0' };
    buf_append(&b, binary, sizeof(binary));
    expect(b.len == 7 && memcmp(b.data, "abcx\0y\0", 7) == 0 && b.data[7] == '\0',
           "the buffer holds %lu bytes: %d,%d,%d,%d,%d,%d,%d",
           (unsigned long)b.len,
           b.data[0], b.data[1], b.data[2], b.data[3], b.data[4], b.data[5], b.data[6]);

    /* Growing past the current capacity keeps every byte, NULs included. */
    for (int i = 0; i < 400; ++i) buf_append_str(&b, "0123456789");
    expect(b.len == 4007 && b.cap >= b.len + 1,
           "after 400 appends the buffer is len=%lu cap=%lu",
           (unsigned long)b.len, (unsigned long)b.cap);
    expect(b.data[4006] == '9' && b.data[4007] == '\0',
           "the grown buffer is not terminated at position 4007");

    /* buf_take hands over the contents (embedded NULs and all) and empties
     * the buffer; its length is the buffer's, not strlen's. */
    size_t taken_len = b.len;
    char* taken = buf_take(&b);
    expect(taken != NULL && memcmp(taken, "abcx\0y\0", 7) == 0 &&
           taken[4006] == '9' && taken[taken_len] == '\0',
           "buf_take handed over %s of the %lu buffered bytes",
           taken ? "the wrong bytes" : "NULL", (unsigned long)taken_len);
    expect(b.data == NULL && b.len == 0 && b.cap == 0,
           "buf_take left the buffer non-empty (cap=%lu)", (unsigned long)b.cap);
    free(taken);

    buf_free(&b);
    buf_free(&b);   /* freeing an already empty buffer is safe */
    expect(b.data == NULL && b.cap == 0, "buf_free did not reset the buffer");
}

/* -------------------------------------------------------------- T0.11 */

static void t0_11_heap_blocks(void)
{
    void* p = malloc(64);
    expect(p != NULL, "malloc(64) returned NULL");
    if (p) {
        memset(p, 0x5A, 64);
        expect(((unsigned char*)p)[63] == 0x5A, "malloc(64) gives fewer than 64 usable bytes");
        free(p);
    }

    void* z = calloc(64, 1);
    expect(z != NULL, "calloc(64, 1) returned NULL");
    if (z) {
        int nonzero = 0;
        for (int i = 0; i < 64; ++i) if (((unsigned char*)z)[i] != 0) nonzero++;
        expect(nonzero == 0, "calloc(64, 1) left %d byte(s) non-zero", nonzero);
        free(z);
    }

    /* An impossible size fails cleanly rather than returning a pointer. */
    expect(malloc((size_t)-1) == NULL, "malloc(SIZE_MAX) did not fail cleanly");
    expect(calloc((size_t)-1, 1) == NULL, "calloc(SIZE_MAX, 1) did not fail cleanly");
}

/* -------------------------------------------------------------- T0.12 */

static void t0_12_string_duplication(void)
{
    char* s = heap_strdup("hello");
    expect(s != NULL && strcmp(s, "hello") == 0, "heap_strdup(\"hello\") gave '%s'",
           s ? s : "(null)");
    free(s);

    char* e = heap_strdup("");
    expect(e != NULL && e[0] == '\0', "heap_strdup(\"\") returned %s",
           e ? "(empty)" : "NULL");
    free(e);

    expect(heap_strdup(NULL) == NULL, "heap_strdup(NULL) returned a string");

    char* prefix = heap_dup_n("abcdefgh", 3);
    expect(prefix != NULL && strcmp(prefix, "abc") == 0,
           "heap_dup_n(\"abcdefgh\", 3) gave '%s'", prefix ? prefix : "(null)");
    free(prefix);

    char* whole = heap_dup_n("abc", 3);
    expect(whole != NULL && strcmp(whole, "abc") == 0,
           "heap_dup_n of the whole string gave '%s'", whole ? whole : "(null)");
    free(whole);

    char* with_nuls = heap_dup_n("a\0b\0", 5);
    expect(with_nuls != NULL && memcmp(with_nuls, "a\0b\0", 5) == 0 &&
           strlen(with_nuls) == 1,
           "heap_dup_n over embedded NULs copied %d bytes",
           with_nuls ? (int)strlen(with_nuls) : -1);
    free(with_nuls);

    expect(heap_dup_n(NULL, 3) == NULL, "heap_dup_n(NULL, 3) returned a string");

    /* wide -> UTF-8 */
    char* ascii = heap_dup_w(L"plain");
    expect(ascii != NULL && strcmp(ascii, "plain") == 0,
           "heap_dup_w(L\"plain\") gave '%s'", ascii ? ascii : "(null)");
    free(ascii);

    char* uni = heap_dup_w(L"\u00e9\u4e00");   /* ÃƒÂ© and Ã¤Â¸â‚¬: 2 + 3 UTF-8 bytes */
    expect(uni != NULL && strlen(uni) == 5,
           "heap_dup_w of two non-ASCII code points gave %lu bytes, expected 5",
           uni ? (unsigned long)strlen(uni) : 0);
    expect(uni != NULL &&
           (unsigned char)uni[0] == 0xC3 && (unsigned char)uni[1] == 0xA9 &&
           (unsigned char)uni[2] == 0xE4 && (unsigned char)uni[3] == 0xB8 &&
           (unsigned char)uni[4] == 0x80,
           "heap_dup_w produced bytes %d,%d,%d,%d,%d",
           uni ? (unsigned char)uni[0] : -1, uni ? (unsigned char)uni[1] : -1,
           uni ? (unsigned char)uni[2] : -1, uni ? (unsigned char)uni[3] : -1,
           uni ? (unsigned char)uni[4] : -1);
    free(uni);

    expect(heap_dup_w(NULL) == NULL, "heap_dup_w(NULL) returned a string");
}

/* -------------------------------------------------------------- T0.13 */

static void t0_13_utf8_to_wide(void)
{
    wchar_t* w = wide_from_utf8("hello");
    expect(w != NULL, "wide_from_utf8(\"hello\") returned NULL");
    if (w) {
        expect(w[0] == L'h' && w[4] == L'o' && w[5] == L'\0',
              "wide_from_utf8(\"hello\") decoded as %d wide chars", (int)wcslen(w));
        free(w);
    }

    wchar_t* we = wide_from_utf8("");
    expect(we != NULL && we[0] == L'\0', "wide_from_utf8(\"\") did not yield a lone terminator");
    free(we);

    expect(wide_from_utf8(NULL) == NULL, "wide_from_utf8(NULL) returned a buffer");

    /* UTF-8 in, wide out, UTF-8 out: the bytes come back identical. Written as
     * escapes so the source stays readable in any code page. */
    static const char utf8[] = "\xC3\xA9\xE4\xB8\x80";   /* ÃƒÂ© + Ã¤Â¸â‚¬ */
    wchar_t* uni = wide_from_utf8(utf8);
    expect(uni != NULL && wcslen(uni) == 2,
           "wide_from_utf8 of a 5-byte UTF-8 name decoded %d wide char(s)",
           uni ? (int)wcslen(uni) : 0);
    expect(uni != NULL && uni[0] == 0x00E9 && uni[1] == 0x4E00 && uni[2] == 0,
          "the two code points decoded as %d and %d",
          uni ? (int)uni[0] : -1, uni ? (int)uni[1] : -1);

    char* back = uni ? heap_dup_w(uni) : NULL;
    expect(back != NULL && strcmp(back, utf8) == 0,
           "the wide round trip gave %d bytes instead of 5",
           back ? (int)strlen(back) : 0);
    free(back);
    free(uni);
}

/* -------------------------------------------------------------- T0.14 */

static void t0_14_heap_format(void)
{
    char* number = heap_format("%d of %d", 3, 5);
    expect(number != NULL && strcmp(number, "3 of 5") == 0,
           "heap_format(\"%%d of %%d\") gave '%s'", number ? number : "(null)");
    free(number);

    char* big_number = heap_format("%lld", 9007199254740991LL);
    expect(big_number != NULL && strcmp(big_number, "9007199254740991") == 0,
           "heap_format(\"%%lld\") gave '%s'", big_number ? big_number : "(null)");
    free(big_number);

    char* plain = heap_format("no format characters");
    expect(plain != NULL && strcmp(plain, "no format characters") == 0,
           "heap_format of a literal gave '%s'", plain ? plain : "(null)");
    free(plain);

    char* nothing = heap_format("%s", "");
    expect(nothing != NULL && nothing[0] == '\0',
           "heap_format(\"%%s\", \"\") returned %s", nothing ? "(empty)" : "NULL");
    free(nothing);

    /* The buffer is sized from what vsnprintf would have written, so long
     * output is never truncated. */
    Buf big; buf_init(&big);
    for (int i = 0; i < 1000; ++i) buf_append_str(&big, "0123456789");
    char* big_text = buf_take(&big);
    char* copy = heap_format("%s", big_text);
    expect(copy != NULL && strlen(copy) == 10000,
           "heap_format truncated a 10000-byte string to %lu",
           copy ? (unsigned long)strlen(copy) : 0);
    expect(copy != NULL && memcmp(copy, big_text, 10000) == 0,
           "the formatted copy differs from the source");
    free(copy);
    free(big_text);
}

/* -------------------------------------------------------------- T0.15 */

static void t0_15_path_helpers(void)
{
    struct { const char* a; const char* b; const char* want; } joins[] = {
        { "C:\\dir",        "file.txt", "C:\\dir\\file.txt" },  /* separator added */
        { "C:\\dir\\",      "file.txt", "C:\\dir\\file.txt" },  /* already present */
        { "C:/dir/",        "file.txt", "C:/dir/file.txt" },    /* slash kept as-is */
        { "C:/dir",         "file.txt", "C:/dir\\file.txt" },   /* only the last char decides */
        { "C:\\a\\b",       "c\\d",     "C:\\a\\b\\c\\d" },     /* nested parts */
        { NULL,             "file.txt", "file.txt" },           /* no base */
        { "C:\\dir",        NULL,       "C:\\dir" },            /* no part */
        { "",               "file.txt", "file.txt" },           /* empty base */
        { NULL,             NULL,       "" },
    };
    for (size_t i = 0; i < countof(joins); ++i) {
        char* got = heap_join_path(joins[i].a, joins[i].b);
        expect(got != NULL && strcmp(got, joins[i].want) == 0,
               "heap_join_path('%s', '%s') gave '%s', expected '%s'",
               joins[i].a ? joins[i].a : "(null)", joins[i].b ? joins[i].b : "(null)",
               got ? got : "(null)", joins[i].want);
        free(got);
    }

    struct { const char* path; const char* want; } parents[] = {
        { "C:\\dir\\file.txt",     "C:\\dir" },
        { "C:\\dir\\file.txt\\",   "C:\\dir" },
        { "C:\\dir\\sub",          "C:\\dir" },
        { "C:/dir/file.txt",       "C:/dir" },
        { "C:\\dir",               "C:" },
        { "file.txt",              NULL },      /* no directory part */
        { "C:\\",                 NULL },       /* the root has no parent */
        { NULL,                   NULL },
    };
    for (size_t i = 0; i < countof(parents); ++i) {
        char* got = heap_parent_dir(parents[i].path);
        if (parents[i].want) {
            expect(got != NULL && strcmp(got, parents[i].want) == 0,
                   "heap_parent_dir('%s') gave '%s', expected '%s'",
                   parents[i].path, got ? got : "NULL", parents[i].want);
        } else {
            expect(got == NULL, "heap_parent_dir('%s') returned '%s', expected NULL",
                   parents[i].path ? parents[i].path : "(null)", got ? got : "(null)");
        }
        free(got);
    }

    /* The parent of a fixture path is the media directory itself. */
    char* probe  = fixture_path("t15_probe.png");
    char* media  = heap_parent_dir(probe);
    expect(media != NULL && strcmp(media, selftest_media_dir()) == 0,
           "the parent of a fixture path is '%s', expected '%s'",
           media ? media : "(null)", selftest_media_dir());
    free(probe);
    free(media);
}

/* -------------------------------------------------------------- T0.16 */

static void t0_16_module_dir(void)
{
    char* dir = heap_module_dir();
    expect(dir != NULL && dir[0] != '\0',
           "heap_module_dir() returned %s", dir ? "(empty)" : "NULL");

    if (dir) {
        expect(dir[strlen(dir) - 1] != '\\' && dir[strlen(dir) - 1] != '/',
               "the module directory ends with a separator: '%s'", dir);

        wchar_t* wide = wide_from_utf8(dir);
        expect(wide != NULL, "the module directory could not be widened: '%s'", dir);
        DWORD attrs = wide ? GetFileAttributesW(wide) : INVALID_FILE_ATTRIBUTES;
        free(wide);
        expect(attrs != INVALID_FILE_ATTRIBUTES,
               "the module directory '%s' does not exist", dir);
        expect(attrs != INVALID_FILE_ATTRIBUTES &&
               (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0,
               "'%s' is not a directory", dir);

        /* The self-test directory hangs off the project root, which is the
         * parent of the module directory (the exe lives in <root>\out). */
        char* root = heap_parent_dir(dir);
        expect(root != NULL && strstr(selftest_dir(), root) != 0,
               "the self-test directory '%s' is not under the project root '%s'",
               selftest_dir(), root ? root : "(null)");
        free(root);
    }
    free(dir);
}

/* -------------------------------------------------------------- T0.17 */

static void t0_17_write_read_roundtrip(void)
{
    char* path = test_private_path("t17_roundtrip.bin");

    static const char payload[] = "line one\r\nline two\r\n\x00\x01\x02\x03\xFF\xFE";
    const size_t payload_len = sizeof(payload) - 1;

    expect(heap_write_file(path, payload, payload_len),
           "heap_write_file('%s') failed: %s", path, util_last_error());

    size_t len = 0;
    char* got = heap_read_file(path, &len);
    expect(got != NULL, "heap_read_file('%s') failed: %s", path, util_last_error());
    expect(got != NULL && len == payload_len,
           "the file reads back as %lu bytes, %lu were written",
           (unsigned long)len, (unsigned long)payload_len);
    expect(got != NULL && memcmp(got, payload, payload_len) == 0,
           "the bytes read back differ from the bytes written");
    free(got);

    /* Rewriting with zero length truncates the file rather than failing. */
    expect(heap_write_file(path, NULL, 0),
           "heap_write_file('%s', NULL, 0) failed: %s", path, util_last_error());
    len = 1;
    char* empty = heap_read_file(path, &len);
    expect(empty != NULL && len == 0 && empty[0] == '\0',
           "a truncated file read as %lu bytes", (unsigned long)len);
    free(empty);

    /* A path whose directory does not exist fails cleanly and reports why. */
    util_set_error("");
    expect(!heap_write_file("C:\\definitely-not-here\\t17.bin", "x", 1),
           "writing into a missing directory reported success");
    expect(util_last_error()[0] != '\0', "the write failure left no error message");
    expect(strstr(util_last_error(), "t17.bin") != 0,
           "the write failure does not name the file: %s", util_last_error());
    expect(strstr(util_last_error(), "definitely-not-here") == 0,
           "the write failure names more than the file name: %s", util_last_error());

    free(path);
}

/* -------------------------------------------------------------- T0.18 */

static void t0_18_file_open_read(void)
{
    char* path = test_private_path("t18_open.txt");
    const char text[] = "The quick brown fox.\n";
    expect(heap_write_file(path, text, sizeof(text) - 1),
           "could not create the fixture '%s': %s", path, util_last_error());

    FILE* f = file_open_read(app_config(test_app()), path);
    expect(f != NULL, "file_open_read('%s') returned NULL: %s",
           path, util_last_error());
    if (f) {
        char buf[64];
        size_t n = fread(buf, 1, sizeof(buf), f);
        fclose(f);
        expect(n == sizeof(text) - 1 && memcmp(buf, text, n) == 0,
              "reading '%s' through FILE* gave %lu of %lu bytes",
              path, (unsigned long)n, (unsigned long)(sizeof(text) - 1));
    }
    free(path);

    /* A non-ASCII name written as UTF-8 opens through the wide path. */
    char* wide_name = heap_dup_w(L"t18_\u00e9\u4e00.bin");
    char* uni_path = test_private_path(wide_name);
    expect(uni_path != NULL, "could not build the unicode fixture path");

    static const unsigned char bytes[] = { 0x00, 0x01, 0xFF, 0xFE };
    expect(uni_path && heap_write_file(uni_path, bytes, sizeof(bytes)),
           "could not write the unicode-named fixture: %s", util_last_error());

    FILE* g = uni_path ? file_open_read(app_config(test_app()), uni_path) : NULL;
    expect(g != NULL, "file_open_read('%s') returned NULL: %s",
           uni_path ? uni_path : "(null)", util_last_error());
    if (g) {
        unsigned char read[8];
        size_t n = fread(read, 1, sizeof(read), g);
        fclose(g);
        expect(n == sizeof(bytes) && memcmp(read, bytes, n) == 0,
              "the unicode fixture read back %lu byte(s)", (unsigned long)n);
    }
    free(wide_name);
    free(uni_path);

    util_set_error("");
    expect(file_open_read(app_config(test_app()), "C:\\definitely-not-here\\nope.bin") == NULL,
           "opening a missing file did not fail");
    expect(util_last_error()[0] != '\0', "the missing-file failure left no message");
    expect(strstr(util_last_error(), "nope.bin") != 0,
           "the missing-file message does not name the file: %s", util_last_error());
    expect(strstr(util_last_error(), "definitely-not-here") == 0,
           "the missing-file message names more than the file name: %s", util_last_error());

    util_set_error("");
    expect(file_open_read(app_config(test_app()), NULL) == NULL, "file_open_read(NULL) returned a handle");
    expect(util_last_error()[0] != '\0', "the NULL-path failure left no message");
}

/* -------------------------------------------------------------- T0.19 */

static void t0_19_error_slots(void)
{
    char* slot = NULL;
    expect(error_get(slot) != NULL && error_get(slot)[0] == '\0',
           "an empty error slot reads as '%s'", error_get(slot));

    error_set(&slot, "decoder rejected %d bytes: %s", 7, "bad header");
    expect(slot != NULL && strcmp(error_get(slot), "decoder rejected 7 bytes: bad header") == 0,
           "error_set produced '%s'", error_get(slot));

    /* Setting again replaces the message; the old one is released by error_set. */
    error_set(&slot, "second message %d", 2);
    expect(strcmp(error_get(slot), "second message 2") == 0,
           "the second error_set did not replace the slot: '%s'", error_get(slot));

    /* Each slot keeps its own message. */
    char* other = NULL;
    error_set(&other, "%s", "a different owner");
    expect(strcmp(error_get(slot), "second message 2") == 0 &&
           strcmp(error_get(other), "a different owner") == 0,
           "the two slots collided");
    free(other);

    /* Long messages are not truncated. */
    Buf big; buf_init(&big);
    for (int i = 0; i < 2000; ++i) buf_append_str(&big, "x");
    char* long_text = buf_take(&big);
    error_set(&slot, "%s", long_text);
    expect(strlen(error_get(slot)) == 2000,
           "error_set kept %lu of the 2000-byte message",
           (unsigned long)strlen(error_get(slot)));
    free(long_text);

    error_clear(&slot);
    expect(slot == NULL && error_get(slot)[0] == '\0',
           "error_clear left the slot holding '%s'", error_get(slot));
    error_clear(&slot);   /* clearing an already empty slot is safe */
    expect(slot == NULL, "clearing an empty slot did not keep it NULL");
}

/* -------------------------------------------------------------- T0.20 */

static char* g_thread_message = NULL;

static DWORD WINAPI thread_set_error(void* arg)
{
    (void)arg;
    util_set_error("the loader thread failed: %d", 42);
    g_thread_message = heap_strdup(util_last_error());
    util_thread_shutdown();   /* the thread releases its own slot */
    return 0;
}

static void t0_20_thread_local_last_error(void)
{
    util_set_error("main thread message %d", 1);
    expect(strcmp(util_last_error(), "main thread message 1") == 0,
           "util_last_error() reads '%s'", util_last_error());

    HANDLE th = CreateThread(NULL, 0, thread_set_error, NULL, 0, NULL);
    char* why = win_error_text(GetLastError());
    expect(th != NULL, "could not create the helper thread: %s", why);
    free(why);
    if (th) {
        expect(WaitForSingleObject(th, 1000) == WAIT_OBJECT_0,
               "the helper thread did not finish");
        gle_warnif(!CloseHandle(th));

        expect(g_thread_message != NULL &&
               strcmp(g_thread_message, "the loader thread failed: 42") == 0,
               "the thread's own last error is '%s'",
               g_thread_message ? g_thread_message : "(null)");
        expect(strcmp(util_last_error(), "main thread message 1") == 0,
               "the thread's error overwrote the main thread's: '%s'",
               util_last_error());
        free(g_thread_message);
        g_thread_message = NULL;
    }

    util_set_error("");
    expect(util_last_error()[0] == '\0',
           "util_set_error(\"\") left '%s' in the slot", util_last_error());

    util_set_error("format %s %d %lld", "text", 7, 1234567890123LL);
    expect(strcmp(util_last_error(), "format text 7 1234567890123") == 0,
           "the last error reads '%s'", util_last_error());

    util_thread_shutdown();
    expect(util_last_error()[0] == '\0', "util_thread_shutdown did not release the slot");
}

/* -------------------------------------------------------------- T0.21 */

static void t0_21_dpi_scale(void)
{
    expect(dpi_scale(100, 96) == 100, "100 logical px at 96 dpi is %d", dpi_scale(100, 96));
    expect(dpi_scale(40, 192) == 80,  "40 logical px at 192 dpi is %d",  dpi_scale(40, 192));
    expect(dpi_scale(40, 144) == 60,  "40 logical px at 144 dpi is %d",  dpi_scale(40, 144));
    expect(dpi_scale(40, 150) == 62,  "40 logical px at 150 dpi is %d (6000/96 = 62.5)",
           dpi_scale(40, 150));
    expect(dpi_scale(1, 192) == 2,    "1 logical px at 192 dpi is %d", dpi_scale(1, 192));
    expect(dpi_scale(1, 144) == 1,    "1 logical px at 144 dpi is %d", dpi_scale(1, 144));
    expect(dpi_scale(1, 48)  == 0,    "1 logical px at 48 dpi is %d",  dpi_scale(1, 48));
    expect(dpi_scale(0, 300) == 0,    "0 logical px at 300 dpi is %d", dpi_scale(0, 300));
    expect(dpi_scale(100, 0) == 0,    "100 logical px at 0 dpi is %d", dpi_scale(100, 0));
    expect(dpi_scale(-100, 192) == -200, "a negative logical size scales to %d",
           dpi_scale(-100, 192));

    /* 100000000 * 300 overflows a 32-bit int: the multiply must be 64-bit. */
    expect(dpi_scale(100000000, 300) == 312500000,
           "a large logical size at 300 dpi scaled to %d", dpi_scale(100000000, 300));
}

/* -------------------------------------------------------------- T0.22 */

static void t0_22_command_line_split(void)
{
    /* The quoted name holds characters that no ANSI code page can carry. */
    static const wchar_t* cmdline =
        L"media-viewer.exe \"\u30AA\u30F3\u25CB.png\" --selftest";

    int argc = 0;
    char** args = command_line_split(cmdline, &argc);
    expect(args != NULL, "command_line_split returned NULL: %s", util_last_error());
    expect(argc == 3, "the command line split into %d arguments", argc);

    if (args && argc == 3) {
        char* want = heap_dup_w(L"\u30AA\u30F3\u25CB.png");
        expect(strcmp(args[1], want) == 0,
               "the unicode argument came back as '%s', not '%s'",
               args[1] ? args[1] : "(null)", want);

        wchar_t* back = wide_from_utf8(args[1]);
        expect(back != NULL && wcscmp(back, L"\u30AA\u30F3\u25CB.png") == 0,
               "the UTF-8 argument widens back to '%s'", back ? back : L"(null)");

        expect(strcmp(args[2], "--selftest") == 0,
               "the option after the quoted name is '%s'", args[2]);
        free(want);
        free(back);
    }
    command_line_split_free(args, argc);
}

/* -------------------------------------------------------------- T0.23 */

static void t0_23_path_basename(void)
{
    struct { const char* path; const char* want; } cases[] = {
        { "C:\\dir\\file.txt",  "file.txt" },
        { "C:/dir/file.txt",    "file.txt" },
        { "C:\\a\\b\\c\\d.png", "d.png" },
        { "C:\\deep\\sub\\",    "" },          /* a trailing separator */
        { "file.txt",           "file.txt" },  /* no separator at all */
        { "C:\\dir",            "dir" },
        { "C:\\a/b\\c.png",     "c.png" },     /* the last separator wins */
        { "",                   "" },
        { NULL,                 "" },
    };
    for (size_t i = 0; i < countof(cases); ++i) {
        const char* got = path_basename(cases[i].path);
        expect(got != NULL && strcmp(got, cases[i].want) == 0,
               "path_basename('%s') gave '%s', expected '%s'",
               cases[i].path ? cases[i].path : "(null)",
               got ? got : "(null)", cases[i].want);
        /* The tail lives inside the string passed in - nothing is copied. */
        if (cases[i].path) {
            ptrdiff_t off = got - cases[i].path;
            expect(off >= 0 && (size_t)off <= strlen(cases[i].path),
                   "path_basename('%s') points outside the string it was given",
                   cases[i].path);
        }
    }
}

/* -------------------------------------------------------------- T0.24 */

/* heap_absolute_path: a path as the OS resolves it, heap-allocated. */
static void t0_24_absolute_path(void)
{
    struct { const char* path; const char* want; } cases[] = {
        { "C:\\dir\\file.txt",  "C:\\dir\\file.txt" },
        { "C:/dir/file.txt",    "C:\\dir\\file.txt" },
        { "C:\\a\\..\\b.txt",   "C:\\b.txt" },
        { "C:\\a\\.\\b.txt",    "C:\\a\\b.txt" },
        { "",                   "" },
        { NULL,                 "" },
    };
    for (size_t i = 0; i < countof(cases); ++i) {
        char* got = heap_absolute_path(cases[i].path);
        expect(got != NULL && strcmp(got, cases[i].want) == 0,
               "heap_absolute_path('%s') gave '%s', expected '%s'",
               cases[i].path ? cases[i].path : "(null)",
               got ? got : "(null)", cases[i].want);
        free(got);
    }

    /* A relative path is resolved against the current directory. */
    char* cwd = heap_absolute_path(".");
    char* rel = heap_absolute_path("sample.png");
    expect(cwd && cwd[0], "heap_absolute_path(\".\") returned nothing");
    expect(rel && strncmp(rel, cwd, strlen(cwd)) == 0,
           "'sample.png' resolved to '%s', outside the current directory", rel);
    expect(strcmp(rel + strlen(cwd), "\\sample.png") == 0,
           "'sample.png' resolved to '%s'", rel);
    free(cwd);
    free(rel);
}

/* -------------------------------------------------------------- T0.25 */

/* heap_temp_path(): GetTempPath as a heap string, ending in '\'. */
static void t0_25_temp_path(void)
{
    char* temp = heap_temp_path();
    expect(temp && temp[0], "heap_temp_path() returned nothing");
    expect(temp && temp[strlen(temp) - 1] == '\\',
           "the temp path '%s' does not end in a separator", temp ? temp : "(null)");

    wchar_t* wide = temp ? wide_from_utf8(temp) : NULL;
    expect(wide && GetFileAttributesW(wide) != INVALID_FILE_ATTRIBUTES,
           "the temp path is not a directory");
    free(wide);

    /* Every call gives the same answer, in a fresh buffer. */
    char* again = heap_temp_path();
    expect(temp && again && strcmp(temp, again) == 0, "heap_temp_path() is not stable");
    free(temp);
    free(again);
}

/* -------------------------------------------------------------- T0.26 */

/* heap_module_name() and heap_module_sidecar(): the exe's own file name and a
 * file beside it named after that name. */
static void t0_26_module_name_and_sidecar(void)
{
    char* name    = heap_module_name();
    char* dir     = heap_module_dir();
    char* sidecar = heap_module_sidecar("ini");

    expect(name && name[0], "heap_module_name() returned nothing");
    expect(dir && dir[0], "heap_module_dir() returned nothing");
    expect(sidecar && sidecar[0], "heap_module_sidecar(\"ini\") returned nothing");

    if (name && dir && sidecar) {
        const char* dot = strrchr(name, '.');
        expect(dot && dot[1] != '\0', "the exe name '%s' has no extension", name);

        size_t stem_len = dot ? (size_t)(dot - name) : strlen(name);
        char*  want     = heap_format("%s\\%.*s.ini", dir, (int)stem_len, name);
        expect(strcmp(sidecar, want) == 0, "the sidecar is '%s', expected '%s'",
               sidecar, want);
        free(want);

        char*  parent     = heap_parent_dir(sidecar);
        expect(parent && strcmp(parent, dir) == 0,
               "the sidecar '%s' is not in the exe's directory", sidecar);
        free(parent);
    }

    expect(heap_module_sidecar(NULL) == NULL, "a NULL extension produced a path");
    expect(heap_module_sidecar("")   == NULL, "an empty extension produced a path");

    free(name);
    free(dir);
    free(sidecar);
}

/* -------------------------------------------------------------- T0.27 */

/* win_error_text: "0x<hex> (<decimal>): <message>". The message wording is
 * locale-dependent, so only the prefix and the absence of a message are
 * asserted here. */
static void t0_27_win_error_text(void)
{
    char* missing = win_error_text(ERROR_FILE_NOT_FOUND);
    expect(missing != NULL, "win_error_text(2) returned NULL");
    if (missing) {
        expect(strncmp(missing, "0x2 (2): ", 9) == 0,
               "win_error_text(ERROR_FILE_NOT_FOUND) gave '%s'", missing);
        expect(missing[9] != '\0', "win_error_text(2) carries no message: '%s'", missing);
        size_t n = strlen(missing);
        expect(missing[n - 1] != '\r' && missing[n - 1] != '\n',
               "win_error_text(2) keeps the message's trailing newline: '%s'", missing);
        free(missing);
    }

    char* success = win_error_text(0);
    expect(success != NULL && strncmp(success, "0x0 (0): ", 9) == 0,
           "win_error_text(0) gave '%s'", success ? success : "(null)");
    free(success);

    /* A code FormatMessageW has no text for still reads as a complete prefix. */
    char* unknown = win_error_text(0xFFFFFFFF);
    expect(unknown != NULL && strncmp(unknown, "0xffffffff (4294967295): ", 25) == 0,
           "win_error_text(0xFFFFFFFF) gave '%s'", unknown ? unknown : "(null)");
    if (unknown) {
        expect(unknown[25] != '\0', "the unknown code left the message empty: '%s'", unknown);
        free(unknown);
    }
}

/* -------------------------------------------------------------- T0.28 */

/* --phase and --only take several values: one per argument, or a ',' / blank
 * separated list inside a single argument. A list attached with `=` stays in
 * that argument. Either filter runs the harness instead of the GUI, and implies
 * --verbose. Parsing a list stops at the first argument starting with '-'. */
static void t0_28_multi_value_filters(void)
{
    CliOptions o;

    char* p1[] = { "media-viewer.exe", "--phase", "1", "2", "3" };
    expect(cli_init((int)countof(p1), p1, &o, true), "--phase 1 2 3 was rejected");
    expect(o.selftest, "--phase does not run the self-test");
    expect(o.verbose,  "--phase does not imply --verbose");
    expect(o.phase_count == 3, "--phase 1 2 3 gave %d phase(s)", o.phase_count);
    expect(o.phases && o.phases[0] == 1 && o.phases[1] == 2 && o.phases[2] == 3,
           "--phase 1 2 3 gave a different list");
    cli_fini(&o);

    char* p2[] = { "media-viewer.exe", "--phase", "1,2,3" };
    expect(cli_init((int)countof(p2), p2, &o, true), "--phase 1,2,3 was rejected");
    expect(o.phase_count == 3 && o.phases[0] == 1 && o.phases[2] == 3,
           "--phase 1,2,3 gave a different list");
    cli_fini(&o);

    char* p3[] = { "media-viewer.exe", "--phase=1,2,3" };
    expect(cli_init((int)countof(p3), p3, &o, true), "--phase=1,2,3 was rejected");
    expect(o.phase_count == 3 && o.phases[0] == 1 && o.phases[2] == 3,
           "--phase=1,2,3 gave a different list");
    cli_fini(&o);

    char* p4[] = { "media-viewer.exe", "--phase", "1 2 3" };   /* quoted: one argument */
    expect(cli_init((int)countof(p4), p4, &o, true), "--phase \"1 2 3\" was rejected");
    expect(o.phase_count == 3 && o.phases[1] == 2, "--phase \"1 2 3\" gave a different list");
    cli_fini(&o);

    char* p5[] = { "media-viewer.exe", "--phase=1 2 3" };      /* quoted: one argument */
    expect(cli_init((int)countof(p5), p5, &o, true), "--phase=\"1 2 3\" was rejected");
    expect(o.phase_count == 3 && o.phases[2] == 3, "--phase=\"1 2 3\" gave a different list");
    cli_fini(&o);

    /* The `=` form does not span arguments. */
    char* p6[] = { "media-viewer.exe", "--phase=1", "2", "3" };
    expect(!cli_init((int)countof(p6), p6, &o, true), "--phase=1 2 3 across arguments was accepted");
    cli_fini(&o);

    /* An option ends the list; a plain argument continues it. */
    char* p7[] = { "media-viewer.exe", "--phase", "1", "2", "--verbose", "C:\\pic.png" };
    expect(cli_init((int)countof(p7), p7, &o, true), "--phase 1 2 --verbose was rejected");
    expect(o.phase_count == 2, "--phase 1 2 --verbose took %d phase(s)", o.phase_count);
    expect(o.initial_file && strcmp(o.initial_file, "C:\\pic.png") == 0,
           "the file after the phase list was lost");
    cli_fini(&o);

    char* p8[] = { "media-viewer.exe", "--phase", "1,one" };
    expect(!cli_init((int)countof(p8), p8, &o, true), "a non-numeric phase was accepted");
    cli_fini(&o);

    char* p9[] = { "media-viewer.exe", "--phase", "-1" };
    expect(!cli_init((int)countof(p9), p9, &o, true), "--phase -1 was accepted");
    cli_fini(&o);

    char* p10[] = { "media-viewer.exe", "--phase" };
    expect(!cli_init((int)countof(p10), p10, &o, true), "--phase without a number was accepted");
    cli_fini(&o);

    char* p11[] = { "media-viewer.exe", "--phase=" };
    expect(!cli_init((int)countof(p11), p11, &o, true), "--phase= was accepted");
    cli_fini(&o);

    /* A repeated filter adds to the values already collected. */
    char* p12[] = { "media-viewer.exe", "--phase", "1", "2", "--phase", "3" };
    expect(cli_init((int)countof(p12), p12, &o, true), "a repeated --phase was rejected");
    expect(o.phase_count == 3 && o.phases[0] == 1 && o.phases[2] == 3,
           "the second --phase did not add to the first");
    cli_fini(&o);

    char* o1[] = { "media-viewer.exe", "--only", "T0.1", "T0.2" };
    expect(cli_init((int)countof(o1), o1, &o, true), "--only with two ids was rejected");
    expect(o.selftest, "--only does not run the self-test");
    expect(o.verbose,  "--only does not imply --verbose");
    expect(o.only_count == 2, "--only took %d id(s)", o.only_count);
    expect(o.only_ids && strcmp(o.only_ids[0], "T0.1") == 0 &&
                          strcmp(o.only_ids[1], "T0.2") == 0,
           "--only gave a different list");
    cli_fini(&o);

    char* o2[] = { "media-viewer.exe", "--only=T0.1,T0.2" };
    expect(cli_init((int)countof(o2), o2, &o, true), "--only=T0.1,T0.2 was rejected");
    expect(o.only_count == 2, "--only=T0.1,T0.2 gave %d id(s)", o.only_count);
    cli_fini(&o);

    char* o3[] = { "media-viewer.exe", "--only", "T0.1 T0.2" };   /* quoted: one argument */
    expect(cli_init((int)countof(o3), o3, &o, true), "--only \"T0.1 T0.2\" was rejected");
    expect(o.only_count == 2, "--only \"T0.1 T0.2\" gave %d id(s)", o.only_count);
    cli_fini(&o);

    char* o4[] = { "media-viewer.exe", "--only=T0.1 T0.2" };      /* quoted: one argument */
    expect(cli_init((int)countof(o4), o4, &o, true), "--only=\"T0.1 T0.2\" was rejected");
    expect(o.only_count == 2, "--only=\"...\" gave %d id(s)", o.only_count);
    cli_fini(&o);

    char* o5[] = { "media-viewer.exe", "--only=T0.1", "T0.2" };
    expect(!cli_init((int)countof(o5), o5, &o, true), "--only=... spanning arguments was accepted");
    cli_fini(&o);

    char* o6[] = { "media-viewer.exe", "--only" };
    expect(!cli_init((int)countof(o6), o6, &o, true), "--only without an id was accepted");
    cli_fini(&o);

    char* o7[] = { "media-viewer.exe", "--only=" };
    expect(!cli_init((int)countof(o7), o7, &o, true), "--only= was accepted");
    cli_fini(&o);

    /* Both filters at once: --phase stops at --only, both lists are kept. */
    char* o8[] = { "media-viewer.exe", "--phase", "0", "1", "--only", "T0.1" };
    expect(cli_init((int)countof(o8), o8, &o, true), "--phase 0 1 --only T0.1 was rejected");
    expect(o.phase_count == 2, "--phase 0 1 --only took %d phase(s)", o.phase_count);
    expect(o.only_count == 1 && strcmp(o.only_ids[0], "T0.1") == 0,
           "--only after --phase gave %d id(s)", o.only_count);
    cli_fini(&o);

    /* No filter: every test runs. */
    char* o9[] = { "media-viewer.exe", "--selftest" };
    expect(cli_init((int)countof(o9), o9, &o, true), "a plain self-test run was rejected");
    expect(o.phase_count == 0 && o.phases == NULL, "--selftest invented a phase filter");
    expect(o.only_count == 0 && o.only_ids == NULL, "--selftest invented an id filter");
    cli_fini(&o);
}

/* -------------------------------------------------------------- T0.29 */

/* Repeating --only or --phase adds to the values already collected, in the
 * order the arguments appear, no matter how the values were written or which
 * filter came first. */
static void t0_29_repeated_filters_accumulate(void)
{
    CliOptions o;

    char* r1[] = { "media-viewer.exe", "--only", "T0.1", "--only", "T0.2", "T0.3" };
    expect(cli_init((int)countof(r1), r1, &o, true), "a repeated --only was rejected");
    expect(o.only_count == 3 && strcmp(o.only_ids[0], "T0.1") == 0 &&
                           strcmp(o.only_ids[2], "T0.3") == 0,
           "the repeated --only did not keep every id");
    cli_fini(&o);

    char* r2[] = { "media-viewer.exe", "--only=T0.1", "--only=T0.2,T0.3" };
    expect(cli_init((int)countof(r2), r2, &o, true), "a repeated --only= was rejected");
    expect(o.only_count == 3 && strcmp(o.only_ids[0], "T0.1") == 0 &&
                           strcmp(o.only_ids[2], "T0.3") == 0,
           "--only=T0.1 --only=T0.2,T0.3 gave a different list");
    cli_fini(&o);

    char* r3[] = { "media-viewer.exe", "--phase", "1", "2", "--phase=3" };
    expect(cli_init((int)countof(r3), r3, &o, true), "--phase 1 2 --phase=3 was rejected");
    expect(o.phase_count == 3 && o.phases[0] == 1 && o.phases[2] == 3,
           "--phase 1 2 --phase=3 gave a different list");
    cli_fini(&o);

    /* The two filters interleave: each keeps what it collected before. */
    char* r4[] = { "media-viewer.exe", "--phase", "0", "1", "--only", "T1.1",
                   "--phase", "2", "--only", "T1.2,T1.3" };
    expect(cli_init((int)countof(r4), r4, &o, true), "interleaved filters were rejected");
    expect(o.phase_count == 3 && o.phases[2] == 2, "the later --phase lost the earlier phases");
    expect(o.only_count == 3 && strcmp(o.only_ids[0], "T1.1") == 0 &&
                           strcmp(o.only_ids[2], "T1.3") == 0,
           "the later --only lost the earlier ids");
    cli_fini(&o);

    /* A value the filter cannot parse rejects the whole command line. */
    char* r5[] = { "media-viewer.exe", "--phase", "1", "--phase", "two" };
    expect(!cli_init((int)countof(r5), r5, &o, true), "a repeated --phase with a word was accepted");
    cli_fini(&o);
}

/* -------------------------------------------------------------- T0.37 */

/* An --only value is a wildcard pattern: it is stored exactly as written, '*'
 * and '?' included, and only ',' and blanks separate the values. */
static void t0_37_wildcard_only_ids(void)
{
    CliOptions o;

    char* w1[] = { "media-viewer.exe", "--only", "T1.*" };
    expect(cli_init((int)countof(w1), w1, &o, true), "--only T1.* was rejected");
    expect(o.only_count == 1 && strcmp(o.only_ids[0], "T1.*") == 0,
           "--only T1.* kept '%s'", o.only_ids ? o.only_ids[0] : "");
    cli_fini(&o);

    char* w2[] = { "media-viewer.exe", "--only=T1.*,T2.?" };
    expect(cli_init((int)countof(w2), w2, &o, true), "--only=T1.*,T2.? was rejected");
    expect(o.only_count == 2 && strcmp(o.only_ids[0], "T1.*") == 0 &&
                           strcmp(o.only_ids[1], "T2.?") == 0,
           "--only=T1.*,T2.? gave a different list");
    cli_fini(&o);
}

/* -------------------------------------------------------------- T0.30 */

/* --times takes one positive number, in either form; anything else is refused. */
static void t0_30_times_flag(void)
{
    CliOptions o;

    char* x1[] = { "media-viewer.exe", "--selftest", "--times", "3" };
    expect(cli_init((int)countof(x1), x1, &o, true), "--times 3 was rejected");
    expect(o.times == 3, "--times 3 gave %d", o.times);
    cli_fini(&o);

    char* x2[] = { "media-viewer.exe", "--selftest", "--times=1" };
    expect(cli_init((int)countof(x2), x2, &o, true), "--times=1 was rejected");
    expect(o.times == 1, "--times=1 gave %d", o.times);
    cli_fini(&o);

    /* Without the flag the suite runs once. */
    char* x3[] = { "media-viewer.exe", "--selftest" };
    expect(cli_init((int)countof(x3), x3, &o, true), "a plain self-test run was rejected");
    expect(o.times == 1, "the default run count is %d", o.times);
    cli_fini(&o);

    /* A repeated flag keeps the last value. */
    char* x4[] = { "media-viewer.exe", "--selftest", "--times", "2", "--times=5" };
    expect(cli_init((int)countof(x4), x4, &o, true), "a repeated --times was rejected");
    expect(o.times == 5, "the last --times did not win (%d)", o.times);
    cli_fini(&o);

    char* x5[] = { "media-viewer.exe", "--selftest", "--times" };
    expect(!cli_init((int)countof(x5), x5, &o, true), "--times without a number was accepted");
    cli_fini(&o);

    char* x6[] = { "media-viewer.exe", "--selftest", "--times=" };
    expect(!cli_init((int)countof(x6), x6, &o, true), "--times= was accepted");
    cli_fini(&o);

    char* x7[] = { "media-viewer.exe", "--selftest", "--times", "0" };
    expect(!cli_init((int)countof(x7), x7, &o, true), "--times 0 was accepted");
    cli_fini(&o);

    char* x8[] = { "media-viewer.exe", "--selftest", "--times", "-2" };
    expect(!cli_init((int)countof(x8), x8, &o, true), "--times -2 was accepted");
    cli_fini(&o);

    char* x9[] = { "media-viewer.exe", "--selftest", "--times", "two" };
    expect(!cli_init((int)countof(x9), x9, &o, true), "--times two was accepted");
    cli_fini(&o);
}

/* -------------------------------------------------------------- T0.31 */

/* --threads takes one positive number, in either form; anything else is refused. */
static void t0_31_threads_flag(void)
{
    CliOptions o;

    char* x1[] = { "media-viewer.exe", "--selftest", "--threads", "4" };
    expect(cli_init((int)countof(x1), x1, &o, true), "--threads 4 was rejected");
    expect(o.threads == 4, "--threads 4 gave %d", o.threads);
    cli_fini(&o);

    char* x2[] = { "media-viewer.exe", "--selftest", "--threads=1" };
    expect(cli_init((int)countof(x2), x2, &o, true), "--threads=1 was rejected");
    expect(o.threads == 1, "--threads=1 gave %d", o.threads);
    cli_fini(&o);

    /* Without the flag: half the logical processors, 2 with --real-windows. */
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    int half = (int)si.dwNumberOfProcessors / 2;
    if (half < 1) half = 1;

    char* x3[] = { "media-viewer.exe", "--selftest" };
    expect(cli_init((int)countof(x3), x3, &o, true), "a plain self-test run was rejected");
    expect(o.threads == half, "the default thread count is %d, expected %d (%u logical processors)",
           o.threads, half, si.dwNumberOfProcessors);
    cli_fini(&o);

    char* x3b[] = { "media-viewer.exe", "--selftest", "--real-windows" };
    expect(cli_init((int)countof(x3b), x3b, &o, true), "a --real-windows run was rejected");
    expect(o.threads == 2, "--real-windows without --threads gave %d", o.threads);
    cli_fini(&o);

    /* An explicit count wins over the default, whatever the order. */
    char* x3c[] = { "media-viewer.exe", "--selftest", "--real-windows", "--threads", "5" };
    expect(cli_init((int)countof(x3c), x3c, &o, true), "--real-windows --threads 5 was rejected");
    expect(o.threads == 5, "--threads 5 with --real-windows gave %d", o.threads);
    cli_fini(&o);

    char* x3d[] = { "media-viewer.exe", "--selftest", "--threads", "5", "--real-windows" };
    expect(cli_init((int)countof(x3d), x3d, &o, true), "--threads 5 --real-windows was rejected");
    expect(o.threads == 5, "--threads 5 before --real-windows gave %d", o.threads);
    cli_fini(&o);

    /* A repeated flag keeps the last value. */
    char* x4[] = { "media-viewer.exe", "--selftest", "--threads", "2", "--threads=8" };
    expect(cli_init((int)countof(x4), x4, &o, true), "a repeated --threads was rejected");
    expect(o.threads == 8, "the last --threads did not win (%d)", o.threads);
    cli_fini(&o);

    char* x5[] = { "media-viewer.exe", "--selftest", "--threads" };
    expect(!cli_init((int)countof(x5), x5, &o, true), "--threads without a number was accepted");
    cli_fini(&o);

    char* x6[] = { "media-viewer.exe", "--selftest", "--threads=" };
    expect(!cli_init((int)countof(x6), x6, &o, true), "--threads= was accepted");
    cli_fini(&o);

    char* x7[] = { "media-viewer.exe", "--selftest", "--threads", "0" };
    expect(!cli_init((int)countof(x7), x7, &o, true), "--threads 0 was accepted");
    cli_fini(&o);

    char* x8[] = { "media-viewer.exe", "--selftest", "--threads", "-3" };
    expect(!cli_init((int)countof(x8), x8, &o, true), "--threads -3 was accepted");
    cli_fini(&o);

    char* x9[] = { "media-viewer.exe", "--selftest", "--threads", "four" };
    expect(!cli_init((int)countof(x9), x9, &o, true), "--threads four was accepted");
    cli_fini(&o);
}

/* -------------------------------------------------------------- T0.32 */

static void t0_32_ascii_version_cmp(void)
{
    struct Case { const wchar_t* a; const wchar_t* b; int want; };
    static const struct Case cases[] = {
        { L"file2.jpg",     L"file10.jpg",   -1 },  /* digits read as numbers */
        { L"file10.jpg",    L"file2.jpg",     1 },
        { L"item00010",     L"item10",       -1 },  /* same value: more leading zeros first */
        { L"item1",         L"item01",        1 },
        { L"IMG.JPG",       L"img.jpg",       0 },  /* ASCII case-insensitive */
        { L"a10",           L"a1a",           1 },  /* the number outranks the letter */
        { L"a",             L"a1",           -1 },  /* the shorter name comes first */
        { L"a1",            L"a",            1 },
        { L"",              L"",              0 },
        { L"z",             L"A",             1 },
        { L"1",             L"2",            -1 },
        { L"10",            L"9",            1 },
    };

    for (size_t i = 0; i < countof(cases); ++i) {
        int got = ascii_version_cmp(cases[i].a, cases[i].b);
        int sign = got < 0 ? -1 : got > 0 ? 1 : 0;
        expect(sign == cases[i].want,
               "ascii_version_cmp(\"%ls\", \"%ls\") = %d, expected %d",
               cases[i].a, cases[i].b, sign, cases[i].want);
        /* The comparison is antisymmetric. */
        int rev = ascii_version_cmp(cases[i].b, cases[i].a);
        expect((rev < 0 ? -1 : rev > 0 ? 1 : 0) == -sign,
               "ascii_version_cmp(\"%ls\", \"%ls\") = %d, expected %d",
               cases[i].b, cases[i].a, rev, -sign);
    }

    /* The bound StrCmpLogicalW agrees with the fallback on these names. */
    LibShlwapi* shell = shlwapi_require();
    expect(shell != NULL, "shlwapi_require() failed: %s", util_last_error());
    if (shell) {
        for (size_t i = 0; i < countof(cases); ++i) {
            int bound = shell->StrCmpLogicalW(cases[i].a, cases[i].b);
            int sign  = bound < 0 ? -1 : bound > 0 ? 1 : 0;
            expect(sign == cases[i].want,
                   "StrCmpLogicalW(\"%ls\", \"%ls\") = %d, expected %d",
                   cases[i].a, cases[i].b, sign, cases[i].want);
        }
    }
}

const Test phase0_util_tests[] = {
    UNIT_TEST("T0.10", "growable buffer",              t0_10_growable_buffer),
    UNIT_TEST("T0.11", "raw heap blocks, 0-size cases", t0_11_heap_blocks),
    UNIT_TEST("T0.12", "dup_n, dup_w, strdup",          t0_12_string_duplication),
    UNIT_TEST("T0.13", "UTF-8 to wide round trip",      t0_13_utf8_to_wide),
    UNIT_TEST("T0.14", "heap_format never truncates",   t0_14_heap_format),
    UNIT_TEST("T0.15", "path join and parent dir",      t0_15_path_helpers),
    UNIT_TEST("T0.16", "module directory exists",       t0_16_module_dir),
    UNIT_TEST("T0.17", "write + read round trip",       t0_17_write_read_roundtrip),
    UNIT_TEST("T0.18", "file_open_read",                t0_18_file_open_read),
    UNIT_TEST("T0.19", "per-owner error slots",         t0_19_error_slots),
    UNIT_TEST("T0.20", "last error is per thread",      t0_20_thread_local_last_error),
    UNIT_TEST("T0.21", "dpi_scale",                     t0_21_dpi_scale),
    UNIT_TEST("T0.22", "wide command line split",       t0_22_command_line_split),
    UNIT_TEST("T0.23", "path_basename is a tail, not a copy", t0_23_path_basename),
    UNIT_TEST("T0.24", "heap_absolute_path resolves a path",  t0_24_absolute_path),
    UNIT_TEST("T0.25", "heap_temp_path is the temp directory", t0_25_temp_path),
    UNIT_TEST("T0.26", "the exe name and its .ini sidecar",    t0_26_module_name_and_sidecar),
    UNIT_TEST("T0.27", "win_error_text spells out a Win32 code", t0_27_win_error_text),
    UNIT_TEST("T0.28", "--phase and --only take several values",  t0_28_multi_value_filters),
    UNIT_TEST("T0.29", "repeated --phase and --only accumulate",  t0_29_repeated_filters_accumulate),
    UNIT_TEST("T0.30", "--times takes one positive number",       t0_30_times_flag),
    UNIT_TEST("T0.31", "--threads takes one positive number",     t0_31_threads_flag),
    UNIT_TEST("T0.32", "ascii_version_cmp reads digits as numbers", t0_32_ascii_version_cmp),
    UNIT_TEST("T0.37", "wildcards in --only are kept verbatim",     t0_37_wildcard_only_ids),
    TEST_TABLE_END,
};
