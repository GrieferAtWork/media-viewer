#ifndef APP_UTIL_H
#define APP_UTIL_H

#include "definc.h"

#include "config.h"    /* Config*: file_open_read's last-access guard is a config
                          decision */

#include <windows.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdarg.h>
#include <stdio.h>

/* --------------------------------------------------------------------------
   util.c - dynamic buffers and heap-allocated strings.
   No fixed-size path/string buffers anywhere in the project.
   Every allocation records the file/line it came from.
   -------------------------------------------------------------------------- */

typedef struct Buf {
    char*   data;        /* [0..len] [owned] the bytes appended so far */
    size_t  len;         /* how many there are */
    size_t  cap;         /* how many `data` can hold */
} Buf;

void  buf_init(Buf* b);
bool  buf_reserve_dbg(Buf* b, size_t needed LEAK_DBG__PARAMS); /* false on allocation failure */
#define buf_reserve(b, needed) buf_reserve_dbg(b, needed LEAK_DBG__HERE)
void  buf_append_dbg(Buf* b, const void* src, size_t n LEAK_DBG__PARAMS);
#define buf_append(b, src, n) buf_append_dbg(b, src, n LEAK_DBG__HERE)
void  buf_append_str_dbg(Buf* b, const char* s LEAK_DBG__PARAMS);
#define buf_append_str(b, s) buf_append_str_dbg(b, s LEAK_DBG__HERE)
void  buf_append_vformat_dbg(Buf* b, LEAK_DBG_PARAMS_ const char* fmt, va_list ap);
#define buf_append_vformat(b, fmt, ap) buf_append_vformat_dbg(b, LEAK_DBG_HERE_ fmt, ap)
char* buf_take_dbg(Buf* b LEAK_DBG__PARAMS); /* NUL-terminated heap string; caller owns it */
#define buf_take(b) buf_take_dbg(b LEAK_DBG__HERE)
void  buf_free(Buf* b);

/* Raw heap blocks for pixel buffers. NULL on failure. */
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
/* Last component of a path: a pointer into the given string, never a copy.
   NULL reads as ""; a path ending in a separator has an empty basename. */
const char* path_basename(const char* path);

/* Trim leading and trailing spaces, tabs and carriage returns in place. */
void str_trim(char* s);

/* A name against a ';' separated list of wildcards: '*' stands for any run of
   characters, '?' for exactly one. Comparison is case-insensitive. */
bool name_matches_patterns(const char* patterns, const char* name);
char* heap_module_dir_dbg(LEAK_DBG_PARAMS); /* directory of the running exe */
#define heap_module_dir() heap_module_dir_dbg(LEAK_DBG_HERE)
char* heap_module_name_dbg(LEAK_DBG_PARAMS); /* the exe's own file name, extension included */
#define heap_module_name() heap_module_name_dbg(LEAK_DBG_HERE)
/* A file next to the exe named after it: "<exe name without extension>.<ext>".
   `ext` carries no dot. NULL when the exe path is unknown. */
char* heap_module_sidecar_dbg(const char* ext LEAK_DBG__PARAMS);
#define heap_module_sidecar(ext) heap_module_sidecar_dbg(ext LEAK_DBG__HERE)
char* heap_temp_path_dbg(LEAK_DBG_PARAMS);  /* GetTempPath(): the user's temp
                                               directory, heap-allocated UTF-8,
                                               always ending in '\' */
#define heap_temp_path() heap_temp_path_dbg(LEAK_DBG_HERE)
char* heap_absolute_path_dbg(const char* path LEAK_DBG__PARAMS); /* a path as the OS resolves it */
#define heap_absolute_path(p) heap_absolute_path_dbg(p LEAK_DBG__HERE)

char* heap_read_file_dbg(const char* path, size_t* out_len LEAK_DBG__PARAMS); /* NULL on failure;
                                                                                 an empty file reads
                                                                                 as "" (not an error) */
#define heap_read_file(p, out_len) heap_read_file_dbg(p, out_len LEAK_DBG__HERE)
char* heap_read_file_head_dbg(const char* path, size_t max_bytes, size_t* out_len LEAK_DBG__PARAMS);
#define heap_read_file_head(p, max, out_len) heap_read_file_head_dbg(p, max, out_len LEAK_DBG__HERE)
bool  heap_write_file(const char* path, const void* data, size_t len);

/* Split a wide command line (GetCommandLineW()) into heap-allocated UTF-8
   arguments. The CRT's argv is ANSI: non-ASCII characters in a file name are
   lost there. NULL on failure; the caller frees with command_line_split_free. */
char** command_line_split(const wchar_t* cmdline, int* out_argc);
void   command_line_split_free(char** args, int argc);

/* Opens a file for reading from a UTF-8 path. NULL on failure; the message is in
   the calling thread's last-error slot. `cfg` decides whether the handle keeps
   the file's last-access time from being refreshed. */
FILE* file_open_read(Config* cfg, const char* path);

/* --------------------------------------------------------------------------
   Errors. Each error is a heap string in a slot the caller owns.
   util_set_error/util_last_error use a thread-local slot; util_thread_shutdown()
   releases the calling thread's slot.
   -------------------------------------------------------------------------- */
void        error_set_dbg(LEAK_DBG_PARAMS_ char** slot, const char* fmt, ...);
#define error_set(slot, ...) error_set_dbg(LEAK_DBG_HERE_ slot, __VA_ARGS__)
void        error_clear(char** slot);
const char* error_get(const char* slot);

void        util_set_error(const char* fmt, ...);
const char* util_last_error(void);          /* the calling thread's last error */
void        util_thread_shutdown(void);     /* release the calling thread's slot */

/* A Win32 error code as readable text: "0x<hex> (<decimal>): <message>", where
   `message` is FormatMessageW's system message (codes without one read as
   "(no message)"). Heap-allocated UTF-8: the caller frees it. */
char*       win_error_text_dbg(DWORD code LEAK_DBG__PARAMS);
#define win_error_text(code) win_error_text_dbg(code LEAK_DBG__HERE)

/* Modal dialog on the calling thread. The message is formatted printf-style,
    widened and released inside the call. */
void        show_messagebox(const char* fmt, ...);

/* Attaches the console of the process that launched this GUI-subsystem process.
    Returns true when output has somewhere to go. */
bool        util_attach_console(void);

/* DPI-aware pixel sizing helper: logical (96dpi) value -> device pixels. */
int dpi_scale(int logical_px, UINT dpi);

#ifndef WITHOUT_TESTS

/* --------------------------------------------------------------------------
   Performance tracing.
   perf_trace(...) appends one line to media-viewer-perf.log (next to the exe)
   when perf_trace_enabled is set by --perf-log:

       <us since process start>	<us since the preceding trace>	<file>:<line>: <message>

   The log is opened by the first trace. The handle and the preceding timestamp
   are guarded by a lock.
   -------------------------------------------------------------------------- */
extern bool perf_trace_enabled;

void perf_trace_start(void);   /* anchor the clock at process start */
void perf_trace_close(void);   /* flush and release the log file */

void perf_trace_impl(const char* file, int line, const char* fmt, ...);
#define perf_trace(...) (perf_trace_enabled ? perf_trace_impl(__FILE__, __LINE__, __VA_ARGS__) : (void)0)

/* A measured span: one line at the close, with the duration in the message:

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

const char* test_simplify_file(const char* file);

/* --------------------------------------------------------------------------
   Debug instrumentation.
   test_debug_runtime_setup() routes CRT errors to stderr and, in a debug build,
   validates the heap on every allocation and free.
   -------------------------------------------------------------------------- */
void test_debug_runtime_setup(void);

#ifdef _DEBUG
/* Returns true when the CRT heap is consistent, false when it is damaged. */
bool  test_debug_heap_check(void);

/* Returns true when there are no leaks, false when leaks were reported. */
bool  test_debug_dump_leaks(void);
#else
#define test_debug_heap_check()     true
#define test_debug_dump_leaks()     true
#endif

/* PNG dump helper (stb_image_write). rgba is w*h*4 bytes. */
bool test_write_png_rgba(const char* path, int w, int h, const unsigned char* rgba);
bool test_write_bmp_rgb(const char* path, int w, int h, const unsigned char* rgb);
bool test_write_jpg_rgb(const char* path, int w, int h, const unsigned char* rgb, int quality);

#else // !WITHOUT_TESTS

#define perf_trace(...)          (void)0
#define perf_span(name)          (void)0
#define perf_span_end(name, ...) (void)0

#endif // WITHOUT_TESTS

#endif
