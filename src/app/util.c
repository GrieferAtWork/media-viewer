#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>

#include <windows.h>

#ifdef _DEBUG
#define _CRTDBG_MAP_ALLOC 1
#include <crtdbg.h>
#endif

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../external/stb/stb_image_write.h"

/* ---------------------------------------------------------------- buffers */

void buf_init(Buf* b)
{
    b->data = NULL;
    b->len  = 0;
    b->cap  = 0;
}

/* Returns 1 when the buffer can hold `needed` bytes (plus the NUL). */
int buf_reserve(Buf* b, size_t needed)
{
    if (needed + 1 <= b->cap) return 1;

    size_t cap = b->cap ? b->cap : 64;
    while (cap < needed + 1) cap *= 2;

    char* grown = (char*)realloc(b->data, cap);
    if (!grown) return 0;

    b->data = grown;
    b->cap  = cap;
    return 1;
}

void buf_append(Buf* b, const void* src, size_t n)
{
    if (!buf_reserve(b, b->len + n)) return;
    memcpy(b->data + b->len, src, n);
    b->len += n;
    b->data[b->len] = '\0';
}

void buf_append_str(Buf* b, const char* s)
{
    if (!s) return;
    buf_append(b, s, strlen(s));
}

/* Hands over the buffer contents as a NUL-terminated heap string, or NULL if
   the buffer cannot be grown to hold the terminator. */
char* buf_take(Buf* b)
{
    if (!b->data) return heap_strdup("");
    if (!buf_reserve(b, b->len)) { buf_free(b); return NULL; }

    char* out = b->data;
    out[b->len] = '\0';
    b->data = NULL;
    b->len  = 0;
    b->cap  = 0;
    return out;
}

void buf_free(Buf* b)
{
    free(b->data);
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
}

/* --------------------------------------------------------------- strings */

char* heap_strdup(const char* s)
{
    if (!s) return NULL;
    size_t n = strlen(s);
    char* out = (char*)malloc(n + 1);
    if (!out) return NULL;
    memcpy(out, s, n + 1);
    return out;
}

char* heap_dup_n(const char* s, size_t n)
{
    if (!s) return NULL;
    char* out = (char*)malloc(n + 1);
    if (!out) return NULL;
    memcpy(out, s, n);
    out[n] = '\0';
    return out;
}

char* heap_dup_w(const wchar_t* s)
{
    if (!s) return NULL;
    int len = WideCharToMultiByte(CP_UTF8, 0, s, -1, NULL, 0, NULL, NULL);
    if (len <= 0) return NULL;
    char* out = (char*)malloc((size_t)len);
    if (!out) return NULL;
    WideCharToMultiByte(CP_UTF8, 0, s, -1, out, len, NULL, NULL);
    return out;
}

wchar_t* wide_from_utf8(const char* s)
{
    if (!s) return NULL;
    int len = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (len <= 0) return NULL;
    wchar_t* out = (wchar_t*)malloc((size_t)len * sizeof(wchar_t));
    if (!out) return NULL;
    MultiByteToWideChar(CP_UTF8, 0, s, -1, out, len);
    return out;
}

/* Exact-length formatted allocation: measure into a small probe, then
   allocate the precise size. Never truncates. */
char* heap_format_v(const char* fmt, va_list ap)
{
    char probe[256];

    va_list ap2;
    va_copy(ap2, ap);
    int n = vsnprintf(probe, sizeof(probe), fmt, ap2);
    va_end(ap2);
    if (n < 0) return NULL;

    if (n < (int)sizeof(probe)) return heap_dup_n(probe, (size_t)n);

    char* out = (char*)malloc((size_t)n + 1);
    if (!out) return NULL;
    vsnprintf(out, (size_t)n + 1, fmt, ap);
    return out;
}

char* heap_format(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char* out = heap_format_v(fmt, ap);
    va_end(ap);
    return out;
}

char* heap_join_path(const char* a, const char* b_part)
{
    if (!a) return heap_strdup(b_part ? b_part : "");
    if (!b_part) return heap_strdup(a);

    size_t la = strlen(a);
    int need_sep = (la > 0 && a[la - 1] != '\\' && a[la - 1] != '/') ? 1 : 0;

    Buf out; buf_init(&out);
    buf_append(&out, a, la);
    if (need_sep) buf_append(&out, "\\", 1);
    buf_append_str(&out, b_part);
    return buf_take(&out);
}

char* heap_parent_dir(const char* path)
{
    if (!path) return NULL;
    size_t len = strlen(path);
    while (len > 0 && (path[len - 1] == '\\' || path[len - 1] == '/')) --len;

    size_t cut = len;
    while (cut > 0 && path[cut - 1] != '\\' && path[cut - 1] != '/') --cut;
    if (cut == 0) return NULL;

    return heap_dup_n(path, cut - 1);
}

/* No fixed path buffer: the name is read into a growable one. */
char* heap_module_dir(void)
{
    size_t cap = 256;
    for (;;) {
        wchar_t* path = (wchar_t*)malloc((cap + 1) * sizeof(wchar_t));
        if (!path) return NULL;

        DWORD n = GetModuleFileNameW(NULL, path, (DWORD)cap);
        if (n == 0 || n >= cap) {
            free(path);
            if (n == 0) return NULL;
            cap *= 2;
            continue;
        }

        path[n] = '\0';
        char* utf8   = heap_dup_w(path);
        char* parent = heap_parent_dir(utf8);
        free(utf8);
        free(path);
        return parent;
    }
}

/* Reads at most max_bytes from the start of a file. An empty file is a
   successful read that yields "" (not an error). Media decoding must not use
   this: whole-file reads are only for small fixtures and header sniffing. */
static char* read_file_bounded(const char* path, size_t max_bytes, size_t* out_len)
{
    if (out_len) *out_len = 0;
    if (!path) return NULL;

    wchar_t* wpath = wide_from_utf8(path);
    HANDLE h = CreateFileW(wpath, GENERIC_READ, FILE_SHARE_READ, NULL,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    free(wpath);
    if (h == INVALID_HANDLE_VALUE) {
        util_set_error("could not open '%s' (error %lu)", path, GetLastError());
        return NULL;
    }

    Buf b; buf_init(&b);
    unsigned char chunk[16384];
    DWORD read = 0;
    while (b.len < max_bytes) {
        size_t want = max_bytes - b.len;
        if (want > sizeof(chunk)) want = sizeof(chunk);
        if (!ReadFile(h, chunk, (DWORD)want, &read, NULL) || read == 0) break;
        buf_append(&b, chunk, read);
    }
    CloseHandle(h);

    if (!buf_reserve(&b, b.len)) { /* no memory */
        buf_free(&b);
        util_set_error("could not read '%s'", path);
        return NULL;
    }

    if (out_len) *out_len = b.len;
    return buf_take(&b);
}

char* heap_read_file(const char* path, size_t* out_len)
{
    return read_file_bounded(path, (size_t)-1, out_len);
}

char* heap_read_file_head(const char* path, size_t max_bytes, size_t* out_len)
{
    return read_file_bounded(path, max_bytes, out_len);
}

int heap_write_file(const char* path, const void* data, size_t len)
{
    if (!path) return 0;

    wchar_t* wpath = wide_from_utf8(path);
    HANDLE h = CreateFileW(wpath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, NULL);
    free(wpath);
    if (h == INVALID_HANDLE_VALUE) {
        util_set_error("could not write '%s' (error %lu)", path, GetLastError());
        return 0;
    }

    const unsigned char* p = (const unsigned char*)data;
    size_t remaining = len;
    while (remaining > 0) {
        DWORD chunk = remaining > 65536 ? 65536 : (DWORD)remaining;
        DWORD written = 0;
        if (!WriteFile(h, p, chunk, &written, NULL) || written != chunk) {
            CloseHandle(h);
            util_set_error("write to '%s' failed", path);
            return 0;
        }
        p += chunk;
        remaining -= chunk;
    }
    CloseHandle(h);
    return 1;
}

int write_png_rgba(const char* path, int w, int h, const unsigned char* rgba)
{
    if (!path || w <= 0 || h <= 0 || !rgba) return 0;
    return stbi_write_png(path, w, h, 4, rgba, w * 4) != 0;
}

int write_bmp_rgb(const char* path, int w, int h, const unsigned char* rgb)
{
    if (!path || w <= 0 || h <= 0 || !rgb) return 0;
    return stbi_write_bmp(path, w, h, 3, rgb) != 0;
}

int write_jpg_rgb(const char* path, int w, int h, const unsigned char* rgb, int quality)
{
    if (!path || w <= 0 || h <= 0 || !rgb) return 0;
    return stbi_write_jpg(path, w, h, 3, rgb, quality) != 0;
}

/* ---------------------------------------------------------------- errors */

/* An error is a heap string owned by whoever stores it. Callers that need a
   per-item error (one per media item, one per loader thread) pass their own
   slot; util_set_error is the shared "last error" convenience sink. */
void error_set(char** slot, const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char* msg = heap_format_v(fmt, ap);
    va_end(ap);
    if (!msg) return;
    free(*slot);
    *slot = msg;
}

void error_clear(char** slot)
{
    free(*slot);
    *slot = NULL;
}

const char* error_get(const char* slot)
{
    return slot ? slot : "";
}

static char* g_last_error = NULL;

void util_set_error(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char* msg = heap_format_v(fmt, ap);
    va_end(ap);
    free(g_last_error);
    g_last_error = msg;
}

const char* util_last_error(void) { return error_get(g_last_error); }

int dpi_scale(int logical_px, UINT dpi)
{
    return (int)((long long)logical_px * dpi / 96);
}

/* ------------------------------------------------------------ debug helpers */

/* Installed before the self-test runs: CRT errors go to stderr instead of a
   dialog box, and (in a debug build) every allocation/free validates the heap. */
void debug_runtime_setup(void)
{
    /* CRT errors are printed to stderr instead of raising a modal dialog,
       which would hang the headless test harness. */
    _set_error_mode(_OUT_TO_STDERR);

#ifdef _DEBUG
    /* Validate the heap on every malloc/free, so a bad free is caught at the
       moment it happens rather than during cleanup. */
    _CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_CHECK_ALWAYS_DF);
#endif
}

#ifdef _DEBUG
int debug_heap_check(void)
{
    return _CrtCheckMemory() ? 1 : 0;
}
#endif

/* Releases the process-lifetime allocations. Called by the self-test before it
   exits; a real GUI run keeps these alive. */
void util_shutdown(void)
{
    free(g_last_error);
    g_last_error = NULL;
}
