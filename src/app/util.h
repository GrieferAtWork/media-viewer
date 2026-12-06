#ifndef APP_UTIL_H
#define APP_UTIL_H

#include <windows.h>
#include <stddef.h>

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
void  buf_reserve(Buf* b, size_t needed);
void  buf_append(Buf* b, const void* src, size_t n);
void  buf_append_str(Buf* b, const char* s);
char* buf_take(Buf* b);   /* NUL-terminated heap string; caller owns it */
void  buf_free(Buf* b);

char* heap_strdup(const char* s);
char* heap_dup_n(const char* s, size_t n);
char* heap_dup_w(const wchar_t* s);        /* wide -> UTF-8, heap allocated */
wchar_t* wide_from_utf8(const char* s);    /* UTF-8 -> wide, heap allocated */
char* heap_format(const char* fmt, ...);

char* heap_join_path(const char* a, const char* b);
char* heap_parent_dir(const char* path);          /* parent of a file/dir path */
char* heap_module_dir(void);               /* directory of image-viewer.exe */

char* heap_read_file(const char* path, size_t* out_len);   /* NULL on failure */
int   heap_write_file(const char* path, const void* data, size_t len);

/* PNG dump helper (stb_image_write). rgba is w*h*4 bytes. */
int write_png_rgba(const char* path, int w, int h, const unsigned char* rgba);
int write_bmp_rgb(const char* path, int w, int h, const unsigned char* rgb);
int write_jpg_rgb(const char* path, int w, int h, const unsigned char* rgb, int quality);

/* Last error message produced by the backend (shown by the error view). */
void        util_set_error(const char* fmt, ...);
const char* util_last_error(void);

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
void debug_leak_report(void);
#else
#define debug_heap_check()     1
#define debug_leak_report()    ((void)0)
#endif

/* DPI-aware pixel sizing helper: logical (96dpi) value -> device pixels. */
int dpi_scale(int logical_px, UINT dpi);

#endif
