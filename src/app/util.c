#include "definc.h"
#include "application_windows.h"

#include "util.h"
#include "config.h"
#include "stubs.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>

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

/* Returns true when the buffer can hold `needed` bytes (plus the NUL). */
bool buf_reserve_dbg(Buf* b, size_t needed LEAK_DBG__PARAMS)
{
    if (needed + 1 <= b->cap) return true;

    size_t cap = b->cap ? b->cap : 64;
    while (cap < needed + 1) cap *= 2;

    char* grown = (char*)dbg_realloc(b->data, cap, LEAK_DBG_GETFILE(), LEAK_DBG_GETLINE());
    if (!grown) return false;

    b->data = grown;
    b->cap  = cap;
    return true;
}

void buf_append_dbg(Buf* b, const void* src, size_t n LEAK_DBG__PARAMS)
{
    if (!buf_reserve_dbg(b, b->len + n LEAK_DBG__ARGS)) return;
    memcpy(b->data + b->len, src, n);
    b->len += n;
    b->data[b->len] = '\0';
}

void buf_append_str_dbg(Buf* b, const char* s LEAK_DBG__PARAMS)
{
    if (!s) return;
    buf_append_dbg(b, s, strlen(s) LEAK_DBG__ARGS);
}

/* Hands over the buffer contents as a NUL-terminated heap string, or NULL if
 * the buffer cannot be grown to hold the terminator. */
/* Appends the formatted text; `ap` is consumed. */
void buf_append_vformat_dbg(Buf* b, LEAK_DBG_PARAMS_ const char* fmt, va_list ap)
{
    va_list probe;
    va_copy(probe, ap);
    int n = vsnprintf(NULL, 0, fmt, probe);
    va_end(probe);
    if (n < 0) return;

    if (!buf_reserve_dbg(b, b->len + (size_t)n LEAK_DBG__ARGS)) return;
    vsnprintf(b->data + b->len, (size_t)n + 1, fmt, ap);
    b->len += (size_t)n;
}

char* buf_take_dbg(Buf* b LEAK_DBG__PARAMS)
{
    if (!b->data) return heap_strdup_dbg("" LEAK_DBG__ARGS);
    if (!buf_reserve_dbg(b, b->len LEAK_DBG__ARGS)) { buf_free(b); return NULL; }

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

char* heap_strdup_dbg(const char* s LEAK_DBG__PARAMS)
{
    if (!s) return NULL;
    size_t n = strlen(s);
    char* out = (char*)dbg_malloc(n + 1, LEAK_DBG_GETFILE(), LEAK_DBG_GETLINE());
    if (!out) return NULL;
    memcpy(out, s, n + 1);
    return out;
}

char* heap_dup_n_dbg(const char* s, size_t n LEAK_DBG__PARAMS)
{
    if (!s) return NULL;
    char* out = (char*)dbg_malloc(n + 1, LEAK_DBG_GETFILE(), LEAK_DBG_GETLINE());
    if (!out) return NULL;
    memcpy(out, s, n);
    out[n] = '\0';
    return out;
}

char* heap_dup_w_dbg(const wchar_t* s LEAK_DBG__PARAMS)
{
    if (!s) return NULL;
    int len = WideCharToMultiByte(CP_UTF8, 0, s, -1, NULL, 0, NULL, NULL);
    if (len <= 0) return NULL;
    char* out = (char*)dbg_malloc((size_t)len, LEAK_DBG_GETFILE(), LEAK_DBG_GETLINE());
    if (!out) return NULL;
    gle_warnif(!WideCharToMultiByte(CP_UTF8, 0, s, -1, out, len, NULL, NULL));
    return out;
}

wchar_t* wide_from_utf8_dbg(const char* s LEAK_DBG__PARAMS)
{
    if (!s) return NULL;
    int len = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (len <= 0) return NULL;
    wchar_t* out = (wchar_t*)dbg_malloc((size_t)len * sizeof(wchar_t), LEAK_DBG_GETFILE(), LEAK_DBG_GETLINE());
    if (!out) return NULL;
    gle_warnif(!MultiByteToWideChar(CP_UTF8, 0, s, -1, out, len));
    return out;
}

/* Split a wide command line into heap-allocated UTF-8 arguments. */
char** command_line_split(const wchar_t* cmdline, int* out_argc)
{
    int argc = 0;
    wchar_t** wide = CommandLineToArgvW(cmdline ? cmdline : L"", &argc);
    if (!wide) return NULL;

    char** args = (char**)calloc((size_t)argc, sizeof(char*));
    if (!args) { LocalFree(wide); return NULL; }

    for (int i = 0; i < argc; ++i) args[i] = heap_dup_w(wide[i]);
    LocalFree(wide);

    *out_argc = argc;
    return args;
}

void command_line_split_free(char** args, int argc)
{
    if (!args) return;
    for (int i = 0; i < argc; ++i) free(args[i]);
    free(args);
}

/* Formatted allocation of the exact length: vsnprintf reports the size it
 * would have written, so the buffer is allocated once and never truncated. */
char* heap_format_v_dbg(LEAK_DBG_PARAMS_ const char* fmt, va_list ap)
{
    va_list ap2;
    va_copy(ap2, ap);
    int n = vsnprintf(NULL, 0, fmt, ap2);
    va_end(ap2);
    if (n < 0) return NULL;

    char* out = (char*)dbg_malloc((size_t)n + 1, LEAK_DBG_GETFILE(), LEAK_DBG_GETLINE());
    if (!out) return NULL;
    vsnprintf(out, (size_t)n + 1, fmt, ap);
    return out;
}

char* heap_format_dbg(LEAK_DBG_PARAMS_ const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char* out = heap_format_v_dbg(LEAK_DBG_ARGS_ fmt, ap);
    va_end(ap);
    return out;
}

char* heap_join_path_dbg(const char* a, const char* b_part LEAK_DBG__PARAMS)
{
    if (!a) return heap_strdup_dbg(b_part ? b_part : "" LEAK_DBG__ARGS);
    if (!b_part) return heap_strdup_dbg(a LEAK_DBG__ARGS);

    size_t la = strlen(a);
    int need_sep = (la > 0 && a[la - 1] != '\\' && a[la - 1] != '/') ? 1 : 0;

    Buf out; buf_init(&out);
    buf_append_dbg(&out, a, la LEAK_DBG__ARGS);
    if (need_sep) buf_append_dbg(&out, "\\", 1 LEAK_DBG__ARGS);
    buf_append_str_dbg(&out, b_part LEAK_DBG__ARGS);
    return buf_take_dbg(&out LEAK_DBG__ARGS);
}

char* heap_parent_dir_dbg(const char* path LEAK_DBG__PARAMS)
{
    if (!path) return NULL;
    size_t len = strlen(path);
    while (len > 0 && (path[len - 1] == '\\' || path[len - 1] == '/')) --len;

    size_t cut = len;
    while (cut > 0 && path[cut - 1] != '\\' && path[cut - 1] != '/') --cut;
    if (cut == 0) return NULL;

    return heap_dup_n_dbg(path, cut - 1 LEAK_DBG__ARGS);
}

const char* path_basename(const char* path)
{
    if (!path) return "";
    const char* cut = strrchr(path, '\\');
    const char* fwd = strrchr(path, '/');
    if (fwd && (cut == NULL || fwd > cut)) cut = fwd;
    return cut ? cut + 1 : path;
}

/* One wildcard of a ';' separated list: '*' stands for any run of characters,
 * '?' for exactly one. Comparison is case-insensitive; the recursion is bounded
 * by the length of the pattern. */
static bool wildcard_match(const char* pat, const char* pat_end, const char* text)
{
    while (pat < pat_end) {
        char p = *pat++;
        if (p == '*') {
            /* The rest of the pattern has to match somewhere in what is left. */
            while (*text) {
                if (wildcard_match(pat, pat_end, text)) return true;
                ++text;
            }
            return pat >= pat_end;
        }
        if (!*text) return false;
        if (p == '?') { ++text; continue; }
        if (tolower((unsigned char)p) != tolower((unsigned char)*text)) return false;
        ++text;
    }
    return *text == '\0';
}

/* Trim leading and trailing spaces, tabs and carriage returns in place. */
void str_trim(char* s)
{
    if (!s) return;
    size_t n = strlen(s);
    size_t i = 0;
    while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r')) ++i;

    size_t j = n;
    while (j > i && (s[j - 1] == ' ' || s[j - 1] == '\t' || s[j - 1] == '\r')) --j;

    size_t len = j - i;
    memmove(s, s + i, len);
    s[len] = '\0';
}

bool name_matches_patterns(const char* patterns, const char* name)
{
    if (!name) return false;

    while (patterns) {
        const char* end = strchr(patterns, ';');
        const char* seg_end = end ? end : patterns + strlen(patterns);

        while (patterns < seg_end && (*patterns == ' ' || *patterns == '\t')) ++patterns;
        while (seg_end > patterns && (seg_end[-1] == ' ' || seg_end[-1] == '\t')) --seg_end;

        if (wildcard_match(patterns, seg_end, name)) return true;
        patterns = end ? end + 1 : NULL;
    }
    return false;
}

/* The running executable's own path, heap-allocated UTF-8. NULL when the OS
 * reports none. */
static char* module_path_dbg(LEAK_DBG_PARAMS)
{
    size_t cap = 256;
    for (;;) {
        wchar_t* path = (wchar_t*)dbg_malloc((cap + 1) * sizeof(wchar_t), LEAK_DBG_GETFILE(), LEAK_DBG_GETLINE());
        if (!path) return NULL;

        DWORD n = GetModuleFileNameW(NULL, path, (DWORD)cap);
        if (n == 0 || n >= cap) {
            free(path);
            if (n == 0) return NULL;
            cap *= 2;
            continue;
        }

        path[n] = '\0';
        char* utf8 = heap_dup_w_dbg(path LEAK_DBG__ARGS);
        free(path);
        return utf8;
    }
}

char* heap_module_dir_dbg(LEAK_DBG_PARAMS)
{
    char* path  = module_path_dbg(LEAK_DBG_ARGS);
    char* parent = heap_parent_dir_dbg(path LEAK_DBG__ARGS);
    free(path);
    return parent;
}

char* heap_module_name_dbg(LEAK_DBG_PARAMS)
{
    char* path = module_path_dbg(LEAK_DBG_ARGS);
    char* name = heap_strdup_dbg(path_basename(path) LEAK_DBG__ARGS);
    free(path);
    return name;
}

char* heap_module_sidecar_dbg(const char* ext LEAK_DBG__PARAMS)
{
    if (!ext || !*ext) return NULL;

    char* path = module_path_dbg(LEAK_DBG_ARGS);
    if (!path) return NULL;

    const char* name = path_basename(path);
    const char* dot  = strrchr(name, '.');
    size_t      stem = dot ? (size_t)(dot - name) : strlen(name);

    char* dir     = heap_parent_dir_dbg(path LEAK_DBG__ARGS);
    char* file    = heap_format_dbg(LEAK_DBG_ARGS_ "%.*s.%s", (int)stem, name, ext);
    char* sidecar = heap_join_path_dbg(dir, file LEAK_DBG__ARGS);

    free(dir);
    free(file);
    free(path);
    return sidecar;
}

/* The user's temp directory, as GetTempPathW reports it: heap-allocated UTF-8,
 * ending in '\'. NULL when the OS gives no temp path. */
char* heap_temp_path_dbg(LEAK_DBG_PARAMS)
{
    size_t cap = 260;
    for (;;) {
        wchar_t* path = (wchar_t*)dbg_malloc((cap + 1) * sizeof(wchar_t),
                                            LEAK_DBG_GETFILE(), LEAK_DBG_GETLINE());
        if (!path) return NULL;

        DWORD n = GetTempPathW((DWORD)(cap + 1), path);
        if (n == 0) {
            free(path);
            char* why = win_error_text(GetLastError());
            util_set_error("GetTempPath failed (error %s)", why);
            free(why);
            return NULL;
        }
        if (n > cap) {                 /* the path needs a bigger buffer */
            free(path);
            cap = n;
            continue;
        }

        path[n] = '\0';
        char* out = heap_dup_w_dbg(path LEAK_DBG__ARGS);
        free(path);
        return out;
    }
}

/* The path as the OS sees it: relative paths resolved against the current
 * directory, separators normalised. Heap-allocated UTF-8. */
char* heap_absolute_path_dbg(const char* path LEAK_DBG__PARAMS)
{
    if (!path || !path[0]) return heap_strdup_dbg("" LEAK_DBG__ARGS);

    wchar_t* wide = wide_from_utf8_dbg(path LEAK_DBG__ARGS);
    if (!wide) return NULL;

    size_t cap = wcslen(wide) + 1;
    for (;;) {
        wchar_t* out = (wchar_t*)dbg_malloc((cap + 1) * sizeof(wchar_t),
                                           LEAK_DBG_GETFILE(), LEAK_DBG_GETLINE());
        if (!out) { free(wide); return NULL; }

        DWORD n = GetFullPathNameW(wide, (DWORD)cap, out, NULL);
        if (n > 0 && n < cap) {
            char* result = heap_dup_w_dbg(out LEAK_DBG__ARGS);
            free(out);
            free(wide);
            return result;
        }

        free(out);
        if (n == 0) {
            free(wide);
            char* why = win_error_text(GetLastError());
            util_set_error("could not resolve '%s' (error %s)",
                           path_basename(path), why);
            free(why);
            return NULL;
        }
        cap = n + 1;
    }
}

/* Reads at most max_bytes from the start of a file. An empty file is a
 * successful read that yields "". */
static char* read_file_bounded_dbg(const char* path, size_t max_bytes,
                                   size_t* out_len LEAK_DBG__PARAMS)
{
    if (out_len) *out_len = 0;
    if (!path) return NULL;

    wchar_t* wpath = wide_from_utf8_dbg(path LEAK_DBG__ARGS);
    HANDLE h = CreateFileW(wpath, GENERIC_READ, FILE_SHARE_READ, NULL,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    free(wpath);
    if (h == INVALID_HANDLE_VALUE) {
        char* why = win_error_text(GetLastError());
        util_set_error("could not read '%s' (error %s)", path_basename(path), why);
        free(why);
        return NULL;
    }

    Buf b; buf_init(&b);
    unsigned char chunk[16384];
    DWORD read = 0;
    while (b.len < max_bytes) {
        size_t want = max_bytes - b.len;
        if (want > sizeof(chunk)) want = sizeof(chunk);
        if (!ReadFile(h, chunk, (DWORD)want, &read, NULL) || read == 0) break;
        buf_append_dbg(&b, chunk, read LEAK_DBG__ARGS);
    }
    gle_warnif(!CloseHandle(h));

    if (!buf_reserve_dbg(&b, b.len LEAK_DBG__ARGS)) { /* no memory */
        buf_free(&b);
        util_set_error("could not read '%s'", path_basename(path));
        return NULL;
    }

    if (out_len) *out_len = b.len;
    return buf_take_dbg(&b LEAK_DBG__ARGS);
}

char* heap_read_file_dbg(const char* path, size_t* out_len LEAK_DBG__PARAMS)
{
    return read_file_bounded_dbg(path, (size_t)-1, out_len LEAK_DBG__ARGS);
}

/* Opens a file for reading from a UTF-8 path. NULL on failure; the message is in
 * the calling thread's last-error slot. The open shares read, write and delete:
 * a media file may be replaced or moved while a decoder holds it. With
 * `preserve-access-time` on, the handle is given the all-set sentinel right after
 * the open, so reads through it leave the file's last-access time alone; that
 * needs the write-attributes access right, so the open asks for it. */
FILE* file_open_read(Config* cfg, const char* path)
{
    if (!path) {
        util_set_error("no file path given");
        return NULL;
    }

    wchar_t* wide = wide_from_utf8(path);
    HANDLE h = wide ? CreateFileW(wide, GENERIC_READ | FILE_WRITE_ATTRIBUTES,
                                  FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                  NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL)
                    : INVALID_HANDLE_VALUE;
    free(wide);

    if (h == INVALID_HANDLE_VALUE) {
        char* why = win_error_text(GetLastError());
        util_set_error("could not read \"%s\": %s", path_basename(path), why);
        free(why);
        return NULL;
    }

    if (cfg && config_preserve_access_time(cfg)) {
        FILETIME keep = {0xFFFFFFFF, 0xFFFFFFFF};
        gle_warnif(!SetFileTime(h, NULL, &keep, NULL));
    }

    int fd = _open_osfhandle((intptr_t)h, _O_RDONLY);
    if (fd < 0) {
        gle_warnif(!CloseHandle(h));
        util_set_error("could not read \"%s\": the handle could not be reached",
                       path_basename(path));
        return NULL;
    }

    FILE* file = _fdopen(fd, "rb");
    if (!file) {
        gle_warnif(_close(fd) != 0);   /* the handle is released by the fd */
        util_set_error("could not read \"%s\": %s", path_basename(path), strerror(errno));
        return NULL;
    }
    return file;
}
char* heap_read_file_head_dbg(const char* path, size_t max_bytes,
                              size_t* out_len LEAK_DBG__PARAMS)
{
    return read_file_bounded_dbg(path, max_bytes, out_len LEAK_DBG__ARGS);
}

bool heap_write_file(const char* path, const void* data, size_t len)
{
    if (!path) return false;

    wchar_t* wpath = wide_from_utf8(path);
    HANDLE h = CreateFileW(wpath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, NULL);
    free(wpath);
    if (h == INVALID_HANDLE_VALUE) {
        char* why = win_error_text(GetLastError());
        util_set_error("could not write '%s' (error %s)", path_basename(path), why);
        free(why);
        return false;
    }

    const unsigned char* p = (const unsigned char*)data;
    size_t remaining = len;
    while (remaining > 0) {
        DWORD chunk = remaining > 65536 ? 65536 : (DWORD)remaining;
        DWORD written = 0;
        if (!WriteFile(h, p, chunk, &written, NULL) || written != chunk) {
            gle_warnif(!CloseHandle(h));
            util_set_error("write to '%s' failed", path_basename(path));
            return false;
        }
        p += chunk;
        remaining -= chunk;
    }
    gle_warnif(!CloseHandle(h));
    return true;
}

/* Deletes a file given as a UTF-8 path. false when it does not exist or the OS
 * refuses; the reason is left in GetLastError. */
bool file_delete(const char* path)
{
    if (!path) { SetLastError(ERROR_INVALID_PARAMETER); return false; }

    wchar_t* wpath = wide_from_utf8(path);
    bool ok = wpath && DeleteFileW(wpath);
    free(wpath);
    return ok;
}


/* ---------------------------------------------------------------- errors */

/* An error is a heap string owned by the slot that stores it. */
void error_set_dbg(LEAK_DBG_PARAMS_ char** slot, const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char* msg = heap_format_v_dbg(LEAK_DBG_ARGS_ fmt, ap);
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

#ifndef WITHOUT_TESTS
const char* test_winerror_name(DWORD dwError);
#endif // !WITHOUT_TESTS

/* "0x<hex> (<decimal>): <FormatMessageW message>" for a Win32 error code.
 * FormatMessageW allocates the message itself (no size limit here); its trailing
 * CR/LF is dropped. Codes with no system message read as "(no message)". The
 * returned UTF-8 string is heap-allocated and owned by the caller. */
char* win_error_text_dbg(DWORD code LEAK_DBG__PARAMS)
{
    wchar_t* wide = NULL;
    DWORD n = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_ALLOCATE_BUFFER |
                             FORMAT_MESSAGE_IGNORE_INSERTS,
                             NULL, code, 0, (LPWSTR)&wide, 0, NULL);
#ifndef WITHOUT_TESTS
    const char* name = test_winerror_name(code);
#endif // !WITHOUT_TESTS

    if (n == 0 || !wide) {
#ifndef WITHOUT_TESTS
        if (name) return heap_format_dbg(LEAK_DBG_ARGS_ "0x%x (%u): %s: (no message)",
                                         (unsigned)code, (unsigned)code, name);
#endif // !WITHOUT_TESTS
        return heap_format_dbg(LEAK_DBG_ARGS_ "0x%x (%u): (no message)",
                               (unsigned)code, (unsigned)code);
    }

    while (n > 0 && (wide[n - 1] == L'\r' || wide[n - 1] == L'\n')) wide[--n] = L'\0';

    char* text  = heap_dup_w_dbg(wide LEAK_DBG__ARGS);
    LocalFree(wide);
    if (!text) return NULL;

    char* out;
#ifndef WITHOUT_TESTS
    if (name) {
        out = heap_format_dbg(LEAK_DBG_ARGS_ "0x%x (%u): %s: %s",
                              (unsigned)code, (unsigned)code, name, text);
    } else
#endif // !WITHOUT_TESTS
    {
        out = heap_format_dbg(LEAK_DBG_ARGS_ "0x%x (%u): %s",
                              (unsigned)code, (unsigned)code, text);
    }
    free(text);
    return out;
}

/* Per-thread last-error slot. The string is owned by the thread that set it and
 * released by util_thread_shutdown(). */
static __declspec(thread) char* g_last_error = NULL;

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

/* Releases the last-error string of the *calling* thread; every thread that sets
 * an error calls this before it exits. */
void util_thread_shutdown(void)
{
    free(g_last_error);
    g_last_error = NULL;
}



/* ------------------------------------------------------------- message dialogs */

/* Modal dialog for a GUI failure. The message is formatted printf-style, widened
 * and released inside the call. */
void show_messagebox(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char* msg = heap_format_v(fmt, ap);
    va_end(ap);

    wchar_t* wide = wide_from_utf8(msg ? msg : "");
    gle_warnif(!app_MessageBoxW(mainthread_try_getapp(), NULL, wide ? wide : L"", L"Media viewer", MB_OK | MB_ICONERROR));
    free(wide);
    free(msg);
}

/* ------------------------------------------------------- the harness's console */

/* The viewer is a GUI-subsystem process: it owns no console. Its standard handles
 * are inherited from whoever started it. If none were inherited, the parent
 * process's console is attached. Returns true when output has somewhere to go. */
bool util_attach_console(void)
{
    if (GetStdHandle(STD_OUTPUT_HANDLE) != NULL) return true;   /* already usable */

    if (!AttachConsole(ATTACH_PARENT_PROCESS)) return false;

    /* Rebind stdout/stderr to the console device. */
    freopen("CON", "w", stdout);
    freopen("CON", "w", stderr);
    return true;
}


#ifndef WITHOUT_TESTS
/* ------------------------------------------------------ fixture writers (tests) */
bool test_write_png_rgba(const char* path, int w, int h, const unsigned char* rgba)
{
    if (!path || w <= 0 || h <= 0 || !rgba) return false;
    return stbi_write_png(path, w, h, 4, rgba, w * 4) != 0;
}

bool test_write_bmp_rgb(const char* path, int w, int h, const unsigned char* rgb)
{
    if (!path || w <= 0 || h <= 0 || !rgb) return false;
    return stbi_write_bmp(path, w, h, 3, rgb) != 0;
}

bool test_write_jpg_rgb(const char* path, int w, int h, const unsigned char* rgb, int quality)
{
    if (!path || w <= 0 || h <= 0 || !rgb) return false;
    return stbi_write_jpg(path, w, h, 3, rgb, quality) != 0;
}

/* ------------------------------------------------------- performance tracing */

/* Enabled by --perf-log in main(). The log is opened by the first trace and
 * closed by perf_trace_close(). Traces are serialised by a lock. */
bool perf_trace_enabled = false;

static SRWLOCK       g_perf_lock  = SRWLOCK_INIT;
static LARGE_INTEGER g_perf_start;
static LARGE_INTEGER g_perf_freq;
static long long     g_perf_last_us;   /* -1: no trace has been written yet */
static bool          g_perf_started = false;
static HANDLE        g_perf_log;       /* opened with FILE_SHARE_READ */

/* Microseconds between two counter readings. */
static long long counter_delta_us(LARGE_INTEGER from, LARGE_INTEGER to)
{
    long long freq = g_perf_freq.QuadPart;
    if (freq <= 0) return 0;

    long long delta = to.QuadPart - from.QuadPart;
    if (delta < 0) delta = 0;
    return (delta / freq) * 1000000LL + ((delta % freq) * 1000000LL) / freq;
}

/* Microseconds since perf_trace_start(). */
static long long perf_elapsed_us(void)
{
    LARGE_INTEGER now;
    gle_warnif(!QueryPerformanceCounter(&now));
    return counter_delta_us(g_perf_start, now);
}

void perf_trace_start(void)
{
    LARGE_INTEGER freq;
    LARGE_INTEGER start;

    /* Frequency falls back to 1 tick when no performance counter exists. */
    if (!QueryPerformanceFrequency(&freq) || freq.QuadPart <= 0) freq.QuadPart = 1;
    gle_warnif(!QueryPerformanceCounter(&start));

    g_perf_freq    = freq;
    g_perf_start   = start;
    g_perf_last_us = -1;
    g_perf_started = true;
}

/* The log sits next to the exe and is created fresh on each run. Returns NULL
 * when it cannot be opened; such a trace is dropped. Opened with FILE_SHARE_READ. */
static HANDLE perf_log_open(void)
{
    if (g_perf_log) return g_perf_log;

    char* dir  = heap_module_dir();
    if (!dir) return NULL;
    char* path = heap_join_path(dir, "media-viewer-perf.log");
    free(dir);
    if (!path) return NULL;

    wchar_t* wide = wide_from_utf8(path);   /* the path is UTF-8, not ANSI */
    free(path);
    if (!wide) return NULL;

    g_perf_log = CreateFileW(wide, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                             CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    free(wide);
    if (g_perf_log == INVALID_HANDLE_VALUE) { g_perf_log = NULL; return NULL; }

    static const char header[] = "# us-since-start\tus-since-previous\tfile:line: message\n";
    DWORD written = 0;
    gle_warnif(!WriteFile(g_perf_log, header, (DWORD)sizeof(header) - 1, &written, NULL));
    return g_perf_log;
}

const char* test_simplify_file(const char* file)
{
    static const char this_file[] = __FILE__;
    for (int i = 0; i < countof(this_file); ++i)
        if (file[i] != this_file[i]) {
            while (i && file[i - 1] != '\\' && file[i - 1] != '/')
                --i;
            return file + i;
        }
    return file;
}

void perf_trace_impl(const char* file, int line, const char* fmt, ...)   // [lock]
{
    file = test_simplify_file(file);
    va_list ap;
    va_start(ap, fmt);
    char* msg = heap_format_v(fmt, ap);
    va_end(ap);

    AcquireSRWLockExclusive(&g_perf_lock);

    if (!g_perf_started) perf_trace_start();

    long long now        = perf_elapsed_us();
    long long since_prev = g_perf_last_us < 0 ? 0 : now - g_perf_last_us;
    g_perf_last_us = now;

    HANDLE log = perf_log_open();
    if (log) {
        char* text = heap_format("%lld\t%lld\t%s:%d: %s\n",
                                 now, since_prev, file ? file : "?", line,
                                 msg ? msg : "");
        if (text) {
            DWORD written = 0;
            gle_warnif(!WriteFile(log, text, (DWORD)strlen(text), &written, NULL));
            free(text);
        }
    }

    ReleaseSRWLockExclusive(&g_perf_lock);
    free(msg);
}

PerfSpan perf_span_begin_impl(void)
{
    PerfSpan span;
    span.begin.QuadPart = 0;
    if (!perf_trace_enabled) return span;

    if (!g_perf_started) perf_trace_start();
    gle_warnif(!QueryPerformanceCounter(&span.begin));
    return span;
}

void perf_span_end_impl(PerfSpan span, const char* file, int line,
                        const char* fmt, ...)
{
    LARGE_INTEGER now;
    gle_warnif(!QueryPerformanceCounter(&now));
    long long duration_us = counter_delta_us(span.begin, now);

    va_list ap;
    va_start(ap, fmt);
    char* msg = heap_format_v(fmt, ap);
    va_end(ap);

    char* text = heap_format("%s: %lld us", msg ? msg : "", duration_us);
    if (text) {
        perf_trace_impl(file, line, "%s", text);
        free(text);
    }
    free(msg);
}

void perf_trace_close(void)
{
    AcquireSRWLockExclusive(&g_perf_lock);
    if (g_perf_log) {
        gle_warnif(!CloseHandle(g_perf_log));
        g_perf_log = NULL;
    }
    ReleaseSRWLockExclusive(&g_perf_lock);
}

/* ------------------------------------------------------------ debug helpers */

/* Installed before the self-test runs: CRT errors go to stderr, and in a debug
 * build every allocation/free validates the heap. */
void test_debug_runtime_setup(void)
{
    _set_error_mode(_OUT_TO_STDERR);
    _CrtSetReportMode(_CRT_WARN, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
    _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
    _CrtSetReportFile(_CRT_WARN, _CRTDBG_FILE_STDERR);
    _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
    // _CrtSetBreakAlloc(102137);

#ifdef _DEBUG
    _CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF);
    //_CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_CHECK_ALWAYS_DF);
#endif
}

#ifdef _DEBUG
bool test_debug_heap_check(void)
{
    return _CrtCheckMemory();
}


bool test_debug_dump_leaks(void)
{
    return !_CrtDumpMemoryLeaks();
}
#endif
#endif // !WITHOUT_TESTS
