#include "definc.h"
//

#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <errno.h>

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
int buf_reserve_dbg(Buf* b, size_t needed LEAK_DBG__PARAMS)
{
    if (needed + 1 <= b->cap) return 1;

    size_t cap = b->cap ? b->cap : 64;
    while (cap < needed + 1) cap *= 2;

    char* grown = (char*)dbg_realloc(b->data, cap, LEAK_DBG_GETFILE(), LEAK_DBG_GETLINE());
    if (!grown) return 0;

    b->data = grown;
    b->cap  = cap;
    return 1;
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
   the buffer cannot be grown to hold the terminator. */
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

/* ------------------------------------------------------------- raw blocks */

/* Pixel buffers are sized from the media itself, so their allocation is
   tracked like every other one in the project. */
void* heap_alloc_dbg(size_t n LEAK_DBG__PARAMS)
{
    if (n == 0) n = 1;
    return dbg_malloc(n, LEAK_DBG_GETFILE(), LEAK_DBG_GETLINE());
}

void* heap_alloc_zero_dbg(size_t n LEAK_DBG__PARAMS)
{
    if (n == 0) n = 1;
    return dbg_calloc(n, 1, LEAK_DBG_GETFILE(), LEAK_DBG_GETLINE());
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
    WideCharToMultiByte(CP_UTF8, 0, s, -1, out, len, NULL, NULL);
    return out;
}

wchar_t* wide_from_utf8_dbg(const char* s LEAK_DBG__PARAMS)
{
    if (!s) return NULL;
    int len = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (len <= 0) return NULL;
    wchar_t* out = (wchar_t*)dbg_malloc((size_t)len * sizeof(wchar_t), LEAK_DBG_GETFILE(), LEAK_DBG_GETLINE());
    if (!out) return NULL;
    MultiByteToWideChar(CP_UTF8, 0, s, -1, out, len);
    return out;
}

/* Exact-length formatted allocation: measure into a small probe, then
   allocate the precise size. Never truncates. */
char* heap_format_v_dbg(LEAK_DBG_PARAMS_ const char* fmt, va_list ap)
{
    char probe[256];

    va_list ap2;
    va_copy(ap2, ap);
    int n = vsnprintf(probe, sizeof(probe), fmt, ap2);
    va_end(ap2);
    if (n < 0) return NULL;

    if (n < (int)sizeof(probe)) return heap_dup_n_dbg(probe, (size_t)n LEAK_DBG__ARGS);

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

/* No fixed path buffer: the name is read into a growable one. */
char* heap_module_dir_dbg(LEAK_DBG_PARAMS)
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
        char* utf8   = heap_dup_w_dbg(path LEAK_DBG__ARGS);
        char* parent = heap_parent_dir_dbg(utf8 LEAK_DBG__ARGS);
        free(utf8);
        free(path);
        return parent;
    }
}

/* Reads at most max_bytes from the start of a file. An empty file is a
   successful read that yields "" (not an error). Media decoding must not use
   this: whole-file reads are only for small fixtures and header sniffing. */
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
        buf_append_dbg(&b, chunk, read LEAK_DBG__ARGS);
    }
    CloseHandle(h);

    if (!buf_reserve_dbg(&b, b.len LEAK_DBG__ARGS)) { /* no memory */
        buf_free(&b);
        util_set_error("could not read '%s'", path);
        return NULL;
    }

    if (out_len) *out_len = b.len;
    return buf_take_dbg(&b LEAK_DBG__ARGS);
}

char* heap_read_file_dbg(const char* path, size_t* out_len LEAK_DBG__PARAMS)
{
    return read_file_bounded_dbg(path, (size_t)-1, out_len LEAK_DBG__ARGS);
}

/* A handle for reading, opened from a UTF-8 path: the name is widened before the
   C runtime sees it, so a non-ASCII path is not read as ANSI bytes. NULL on
   failure, with the reason in the thread's last-error slot. */
FILE* file_open_read(const char* path)
{
    if (!path) {
        util_set_error("no file path given");
        return NULL;
    }

    wchar_t* wide = wide_from_utf8(path);
    FILE* file = wide ? _wfopen(wide, L"rb") : NULL;
    free(wide);

    if (!file) util_set_error("could not open \"%s\": %s", path, strerror(errno));
    return file;
}
char* heap_read_file_head_dbg(const char* path, size_t max_bytes,
                              size_t* out_len LEAK_DBG__PARAMS)
{
    return read_file_bounded_dbg(path, max_bytes, out_len LEAK_DBG__ARGS);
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

/* One last-error slot per thread: a loader thread's failure must not overwrite
   the message the UI thread is about to show. `__declspec(thread)` gives each
   thread its own copy of the pointer; the string it points at is owned by that
   thread and freed by util_thread_shutdown(). */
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

/* ------------------------------------------------------- performance tracing */

/* Off until main() sees --perf-log. The log is opened by the first trace and
   closed by perf_trace_close(), so a run without --perf-log never touches the
   file. The lock makes traces from the UI thread and the loader thread land in
   one consistent sequence. */
int perf_trace_enabled = 0;

static SRWLOCK       g_perf_lock  = SRWLOCK_INIT;
static LARGE_INTEGER g_perf_start;
static LARGE_INTEGER g_perf_freq;
static long long     g_perf_last_us;   /* -1: no trace has been written yet */
static int           g_perf_started;
static HANDLE        g_perf_log;       /* opened with FILE_SHARE_READ */

/* Microseconds since perf_trace_start(). The scaling is split into whole
   seconds and the remainder so a counter delta can never overflow 64 bits:
   (delta % freq) is smaller than the frequency, so it stays well inside range
   even after the x1000000. */
static long long perf_elapsed_us(void)
{
    long long freq = g_perf_freq.QuadPart;
    if (freq <= 0) return 0;

    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    long long delta = now.QuadPart - g_perf_start.QuadPart;
    if (delta < 0) delta = 0;

    return (delta / freq) * 1000000LL + ((delta % freq) * 1000000LL) / freq;
}

void perf_trace_start(void)
{
    LARGE_INTEGER freq;
    LARGE_INTEGER start;

    /* No performance counter: fall back to a 1-tick frequency so the arithmetic
       stays sane instead of dividing by zero. */
    if (!QueryPerformanceFrequency(&freq) || freq.QuadPart <= 0) freq.QuadPart = 1;
    QueryPerformanceCounter(&start);

    g_perf_freq    = freq;
    g_perf_start   = start;
    g_perf_last_us = -1;
    g_perf_started = 1;
}

/* Called with the lock held: the log sits next to the exe, like the .ini, and
   every run starts it fresh. NULL when it cannot be opened - a trace that
   cannot be written is simply dropped. It is opened with FILE_SHARE_READ so a
   second process can read the log while the viewer is running. */
static HANDLE perf_log_open(void)
{
    if (g_perf_log) return g_perf_log;

    char* dir  = heap_module_dir();
    if (!dir) return NULL;
    char* path = heap_join_path(dir, "image-viewer-perf.log");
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
    WriteFile(g_perf_log, header, (DWORD)sizeof(header) - 1, &written, NULL);
    return g_perf_log;
}

void perf_trace_impl(const char* file, int line, const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char* msg = heap_format_v(fmt, ap);
    va_end(ap);

    AcquireSRWLockExclusive(&g_perf_lock);

    /* main() anchors the clock before anything runs; the fallback keeps a trace
       issued earlier from reporting a nonsensical elapsed time. */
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
            WriteFile(log, text, (DWORD)strlen(text), &written, NULL);
            free(text);
        }
    }

    ReleaseSRWLockExclusive(&g_perf_lock);
    free(msg);
}

/* Microseconds between two counter readings. The split into whole seconds plus
   the remainder keeps the multiplication by 1,000,000 inside 64 bits. */
static long long counter_delta_us(LARGE_INTEGER from, LARGE_INTEGER to)
{
    long long freq = g_perf_freq.QuadPart;
    if (freq <= 0) return 0;

    long long delta = to.QuadPart - from.QuadPart;
    if (delta < 0) delta = 0;
    return (delta / freq) * 1000000LL + ((delta % freq) * 1000000LL) / freq;
}

PerfSpan perf_span_begin_impl(void)
{
    PerfSpan span;
    span.begin.QuadPart = 0;
    if (!perf_trace_enabled) return span;

    if (!g_perf_started) perf_trace_start();
    QueryPerformanceCounter(&span.begin);
    return span;
}

void perf_span_end_impl(PerfSpan span, const char* file, int line,
                        const char* fmt, ...)
{
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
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
        CloseHandle(g_perf_log);
        g_perf_log = NULL;
    }
    ReleaseSRWLockExclusive(&g_perf_lock);
}

/* ------------------------------------------------------------- message dialogs */

/* A modal dialog for a failure the GUI has to show. The message is formatted
   printf-style, widened and freed inside this call, so a caller never juggles
   buffers. The title is always the application name. Nothing in the self-test
   path calls it: a modal dialog would block the headless harness. */
void show_messagebox(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char* msg = heap_format_v(fmt, ap);
    va_end(ap);

    wchar_t* wide = wide_from_utf8(msg ? msg : "");
    MessageBoxW(NULL, wide ? wide : L"", L"Image viewer", MB_OK | MB_ICONERROR);
    free(wide);
    free(msg);
}

/* ------------------------------------------------------- the harness's console */

/* The image viewer is a GUI-subsystem process: it owns no console, so starting it
   never opens a command window. Its standard handles are inherited from whoever
   started it - a command prompt's console, a pipe, or nothing at all when it was
   launched from Explorer. If nothing was inherited, the console of the process that
   spawned this one is attached. Returns 1 when output has somewhere to go. */
int util_attach_console(void)
{
    if (GetStdHandle(STD_OUTPUT_HANDLE) != NULL) return 1;   /* already usable */

    if (!AttachConsole(ATTACH_PARENT_PROCESS)) return 0;

    /* The CRT captured the standard handles at start-up, before the console
       existed, so stdout and stderr are rebound to the console device. */
    freopen("CON", "w", stdout);
    freopen("CON", "w", stderr);
    return 1;
}

/* ------------------------------------------------------------ debug helpers */

/* Installed before the self-test runs: CRT errors go to stderr instead of a
   dialog box, and (in a debug build) every allocation/free validates the heap. */
void debug_runtime_setup(void)
{
    /* CRT errors are printed to stderr instead of raising a modal dialog,
       which would hang the headless test harness. */
    _set_error_mode(_OUT_TO_STDERR);
    _CrtSetReportMode(_CRT_WARN, _CRTDBG_MODE_FILE);
    _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_WARN, _CRTDBG_FILE_STDERR);
    _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);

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


int debug_dump_leaks(void)
{
    return _CrtDumpMemoryLeaks() ? 0 : 1;
}
#endif

/* Releases the last-error string owned by the *calling* thread. Every thread
   that sets an error - main, the image loader, the view-order loader - must
   call this before it exits; a thread that never sets one may skip it. */
void util_thread_shutdown(void)
{
    free(g_last_error);
    g_last_error = NULL;
}
