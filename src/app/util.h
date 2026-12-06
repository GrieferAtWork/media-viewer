#ifndef APP_UTIL_H
#define APP_UTIL_H

#include <windows.h>
#include <stddef.h>
#include <stdarg.h>

/* --------------------------------------------------------------------------
   util.c - dynamic buffers and heap-allocated strings.
   No fixed-size path/string buffers anywhere in the project.
   -------------------------------------------------------------------------- */

typedef struct Buf {
    char*   data;
    size_t  len;
    size_t  cap;
} Buf;

void  buf_init(Buf* b);
int   buf_reserve(Buf* b, size_t needed);   /* 0 on allocation failure */
void  buf_append(Buf* b, const void* src, size_t n);
void  buf_append_str(Buf* b, const char* s);
char* buf_take(Buf* b);   /* NUL-terminated heap string; caller owns it */
void  buf_free(Buf* b);

char* heap_strdup(const char* s);
char* heap_dup_n(const char* s, size_t n);
char* heap_dup_w(const wchar_t* s);        /* wide -> UTF-8, heap allocated */
wchar_t* wide_from_utf8(const char* s);    /* UTF-8 -> wide, heap allocated */
char* heap_format(const char* fmt, ...);
char* heap_format_v(const char* fmt, va_list ap);   /* never truncates */

char* heap_join_path(const char* a, const char* b);
char* heap_parent_dir(const char* path);          /* parent of a file/dir path */
char* heap_module_dir(void);               /* directory of image-viewer.exe */

char* heap_read_file(const char* path, size_t* out_len);   /* NULL on failure;
                                                            an empty file reads
                                                            as "" (not an error) */
char* heap_read_file_head(const char* path, size_t max_bytes, size_t* out_len);
int   heap_write_file(const char* path, const void* data, size_t len);

/* PNG dump helper (stb_image_write). rgba is w*h*4 bytes. */
int write_png_rgba(const char* path, int w, int h, const unsigned char* rgba);
int write_bmp_rgb(const char* path, int w, int h, const unsigned char* rgb);
int write_jpg_rgb(const char* path, int w, int h, const unsigned char* rgb, int quality);

/* --------------------------------------------------------------------------
   Errors. Each error is a heap string in a slot the caller owns, so a media
   item or a loader thread can have its own message without racing with a
   shared global. util_set_error/util_last_error is the shared "last error"
   sink; util_shutdown releases it.
   -------------------------------------------------------------------------- */
void        error_set(char** slot, const char* fmt, ...);
void        error_clear(char** slot);
const char* error_get(const char* slot);

void        util_set_error(const char* fmt, ...);
const char* util_last_error(void);
void        util_shutdown(void);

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
#else
#define debug_heap_check()     1
#endif

/* DPI-aware pixel sizing helper: logical (96dpi) value -> device pixels. */
int dpi_scale(int logical_px, UINT dpi);

#endif
