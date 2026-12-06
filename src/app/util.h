#ifndef APP_UTIL_H
#define APP_UTIL_H

#include "definc.h"
//

#include <windows.h>
#include <stddef.h>
#include <stdarg.h>
#include <stdio.h>

/* --------------------------------------------------------------------------
   util.c - dynamic buffers and heap-allocated strings.
   No fixed-size path/string buffers anywhere in the project.
   Every allocation carries the file/line it came from, so a leak reported by
   the debug CRT points at the call site rather than at this helper.
   -------------------------------------------------------------------------- */

typedef struct Buf {
    char*   data;
    size_t  len;
    size_t  cap;
} Buf;

void  buf_init(Buf* b);
int   buf_reserve_dbg(Buf* b, size_t needed LEAK_DBG__PARAMS); /* 0 on allocation failure */
#define buf_reserve(b, needed) buf_reserve_dbg(b, needed LEAK_DBG__HERE)
void  buf_append_dbg(Buf* b, const void* src, size_t n LEAK_DBG__PARAMS);
#define buf_append(b, src, n) buf_append_dbg(b, src, n LEAK_DBG__HERE)
void  buf_append_str_dbg(Buf* b, const char* s LEAK_DBG__PARAMS);
#define buf_append_str(b, s) buf_append_str_dbg(b, s LEAK_DBG__HERE)
char* buf_take_dbg(Buf* b LEAK_DBG__PARAMS); /* NUL-terminated heap string; caller owns it */
#define buf_take(b) buf_take_dbg(b LEAK_DBG__HERE)
void  buf_free(Buf* b);

/* Raw heap blocks for pixel buffers: leak-tracked like every other
   allocation in the project, NULL on failure. */
void* heap_alloc_dbg(size_t n LEAK_DBG__PARAMS);
#define heap_alloc(n) heap_alloc_dbg(n LEAK_DBG__HERE)
void* heap_alloc_zero_dbg(size_t n LEAK_DBG__PARAMS);
#define heap_alloc_zero(n) heap_alloc_zero_dbg(n LEAK_DBG__HERE)

char* heap_strdup_dbg(const char* s LEAK_DBG__PARAMS);
#define heap_strdup(s) heap_strdup_dbg(s LEAK_DBG__HERE)
char* heap_dup_n_dbg(const char* s, size_t n LEAK_DBG__PARAMS);
#define heap_dup_n(s, n) heap_dup_n_dbg(s, n LEAK_DBG__HERE)
char* heap_dup_w_dbg(const wchar_t* s LEAK_DBG__PARAMS); /* wide -> UTF-8, heap allocated */
#define heap_dup_w(s) heap_dup_w_dbg(s LEAK_DBG__HERE)
wchar_t* wide_from_utf8_dbg(const char* s LEAK_DBG__PARAMS); /* UTF-8 -> wide, heap allocated */
#define wide_from_utf8(s) wide_from_utf8_dbg(s LEAK_DBG__HERE)
char* heap_format_dbg(LEAK_DBG_PARAMS_ const char* fmt, ...); /* file/line first: va_start still
                                                                 anchors on fmt */
#define heap_format(fmt, ...) heap_format_dbg(LEAK_DBG_HERE_ fmt, __VA_ARGS__)
char* heap_format_v_dbg(LEAK_DBG_PARAMS_ const char* fmt, va_list ap); /* never truncates */
#define heap_format_v(fmt, ap) heap_format_v_dbg(LEAK_DBG_HERE_ fmt, ap)

char* heap_join_path_dbg(const char* a, const char* b_part LEAK_DBG__PARAMS);
#define heap_join_path(a, b) heap_join_path_dbg(a, b LEAK_DBG__HERE)
char* heap_parent_dir_dbg(const char* path LEAK_DBG__PARAMS); /* parent of a file/dir path */
#define heap_parent_dir(p) heap_parent_dir_dbg(p LEAK_DBG__HERE)
char* heap_module_dir_dbg(LEAK_DBG_PARAMS); /* directory of image-viewer.exe */
#define heap_module_dir() heap_module_dir_dbg(LEAK_DBG_HERE)

char* heap_read_file_dbg(const char* path, size_t* out_len LEAK_DBG__PARAMS); /* NULL on failure;
                                                                                 an empty file reads
                                                                                 as "" (not an error) */
#define heap_read_file(p, out_len) heap_read_file_dbg(p, out_len LEAK_DBG__HERE)
char* heap_read_file_head_dbg(const char* path, size_t max_bytes, size_t* out_len LEAK_DBG__PARAMS);
#define heap_read_file_head(p, max, out_len) heap_read_file_head_dbg(p, max, out_len LEAK_DBG__HERE)
int   heap_write_file(const char* path, const void* data, size_t len);

/* A read handle for a UTF-8 path (widened before the C runtime sees it). NULL on
   failure, with the reason in the thread's last-error slot. */
FILE* file_open_read(const char* path);

/* PNG dump helper (stb_image_write). rgba is w*h*4 bytes. */
int write_png_rgba(const char* path, int w, int h, const unsigned char* rgba);
int write_bmp_rgb(const char* path, int w, int h, const unsigned char* rgb);
int write_jpg_rgb(const char* path, int w, int h, const unsigned char* rgb, int quality);

/* --------------------------------------------------------------------------
   Errors. Each error is a heap string in a slot the caller owns, so a media
   item or a loader thread can have its own message without racing with a
   shared global. util_set_error/util_last_error is the "last error" sink of
   the calling thread: the slot is thread-local, so a loader thread's failure
   never clobbers the message the UI thread is about to show. Every thread
   that sets an error releases its own slot with util_thread_shutdown() before
   it exits.
   -------------------------------------------------------------------------- */
void        error_set_dbg(LEAK_DBG_PARAMS_ char** slot, const char* fmt, ...);
#define error_set(slot, ...) error_set_dbg(LEAK_DBG_HERE_ slot, __VA_ARGS__)
void        error_clear(char** slot);
const char* error_get(const char* slot);

void        util_set_error(const char* fmt, ...);
const char* util_last_error(void);          /* the calling thread's last error */
void        util_thread_shutdown(void);     /* release the calling thread's slot */

/* Modal dialog on the calling thread: the message is formatted printf-style,
    widened and released inside the call. GUI failures use it; the self-test
    harness never does, because a dialog would block a headless run. */
void        show_messagebox(const char* fmt, ...);

/* The image viewer is a GUI-subsystem process with no console of its own. The
    self-test harness attaches the console of the command prompt that started it,
    so its output lands there; launched from Explorer there is no parent console
    and nothing is printed. Returns 1 when a console is available. */
int         util_attach_console(void);

/* --------------------------------------------------------------------------
   Performance tracing.
   perf_trace(...) does nothing unless --perf-log was given on the command line,
   which is what sets perf_trace_enabled. Each enabled call appends one line to
   image-viewer-perf.log, next to the executable (where the .ini lives):

       <microseconds since the process started>	<microseconds since the
       preceding trace>	<file>:<line>: <message>

   perf_trace_start() anchors "since the app started" and is called at the top
   of main(); perf_trace_close() releases the log handle. The file is opened
   by the first trace, so a run with --perf-log that never traces leaves no file
   behind. Any thread may trace: the handle and the preceding timestamp are
   guarded by a lock, and each line is flushed as it is written.
   -------------------------------------------------------------------------- */
extern int perf_trace_enabled;

void perf_trace_start(void);   /* anchor the clock at process start */
void perf_trace_close(void);   /* flush and release the log file */

void perf_trace_impl(const char* file, int line, const char* fmt, ...);
#define perf_trace(...) (perf_trace_enabled ? perf_trace_impl(__FILE__, __LINE__, __VA_ARGS__) : (void)0)

/* A measured span: one line per section instead of one per boundary, which keeps
   a loop body cheap to trace. The clock is read twice - at the open and at the
   close - and the duration is written into the message:

     perf_span(s); work(); perf_span_end(s, "work on %dx%d", w, h);
     ... file:line: work on 800x600: 1423 us

   perf_span_begin_impl() reads no clock when tracing is off, so the span costs
   nothing in a run without --perf-log. */
typedef struct PerfSpan { LARGE_INTEGER begin; } PerfSpan;

PerfSpan perf_span_begin_impl(void);
void     perf_span_end_impl(PerfSpan span, const char* file, int line,
                            const char* fmt, ...);

#define perf_span(name) PerfSpan name = perf_span_begin_impl()
#define perf_span_end(name, ...) \
    (perf_trace_enabled ? perf_span_end_impl(name, __FILE__, __LINE__, __VA_ARGS__) : (void)0)

/* --------------------------------------------------------------------------
   Debug instrumentation.
   debug_runtime_setup() is always installed: CRT errors print to stderr
   instead of raising a modal dialog, which would hang a headless harness.
   In a debug build it also enables always-validate heap checking, so a bad
   free is caught at the moment it happens.
   -------------------------------------------------------------------------- */
void debug_runtime_setup(void);

#ifdef _DEBUG
/* Returns 1 if the CRT heap is consistent, 0 if it is damaged. */
int  debug_heap_check(void);

/* Returns 1 if there were no leaks, 0 if everything was OK. */
int  debug_dump_leaks(void);
#else
#define debug_heap_check()     1
#define debug_dump_leaks()     1
#endif

/* DPI-aware pixel sizing helper: logical (96dpi) value -> device pixels. */
int dpi_scale(int logical_px, UINT dpi);

#endif
