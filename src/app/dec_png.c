#include "definc.h"
//

#include "dec_png.h"

#include <errno.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>

#include <png.h>

#include "util.h"
#include "mediatype.h"

/* --------------------------------------------------------------------------
   The PNG decoder: libpng, always delivering 8-bit RGBA.

   Palette images and grayscale images are expanded to RGB, tRNS becomes a real
   alpha channel, and 16-bit channels are scaled down with rounding
   (png_set_scale_16 computes (V*255+32895)>>16 rather than dropping the low
   byte). libpng's row size after those transforms is exactly 4 bytes per
   pixel, so the decoded rows land straight in the RGBA buffer: no scratch copy.

   libpng reports failures by longjmp, so every call that can fail is guarded
   by one setjmp and the library's message is captured before the buffers are
   released.
   -------------------------------------------------------------------------- */

typedef struct PngCtx {
    char* path;
} PngCtx;

static void png_fail(png_structp png, png_const_charp message)
{
    char** slot = (char**)png_get_error_ptr(png);
    if (slot) error_set(slot, "%s", message);
    longjmp(png_jmpbuf(png), 1);
}

static void png_warn(png_structp png, png_const_charp message)
{
    char** slot = (char**)png_get_error_ptr(png);
    if (slot && !*slot) error_set(slot, "%s", message);
}

int dec_png_open(const char* path, const MediaProbe* probe, LoaderCtx** ctx)
{
    (void)probe;
    if (!path || !ctx) return 0;

    PngCtx* c = (PngCtx*)heap_alloc(sizeof(PngCtx));
    if (!c) {
        util_set_error("out of memory for the libpng context of \"%s\"", path);
        return 0;
    }
    c->path = heap_strdup(path);
    if (!c->path) {
        free(c);
        util_set_error("out of memory for the libpng context of \"%s\"", path);
        return 0;
    }
    *ctx = (LoaderCtx*)c;
    return 1;
}

int dec_png_load_frame(LoaderCtx* ctx_, unsigned char** rgba, int* w, int* h)
{
    PngCtx*  c     = (PngCtx*)ctx_;
    FILE*    file  = NULL;
    png_structp png = NULL;
    png_infop  info = NULL;
    char*      message = NULL;
    unsigned char* px  = NULL;
    png_bytep* rows    = NULL;
    int        status  = 0;

    if (!c || !rgba || !w || !h) return 0;
    *rgba = NULL;
    *w = *h = 0;

    /* The stored path is UTF-8, so it becomes wide before the C runtime opens
       it: a non-ASCII name would otherwise be read as ANSI bytes. */
    wchar_t* wide = wide_from_utf8(c->path);
    file = wide ? _wfopen(wide, L"rb") : NULL;
    free(wide);

    if (!file) {
        util_set_error("could not open \"%s\": %s", c->path, strerror(errno));
        return 0;
    }

    png  = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (!png) {
        fclose(file);
        util_set_error("libpng could not create a read structure");
        return 0;
    }

    info = png_create_info_struct(png);
    if (!info) {
        png_destroy_read_struct(&png, NULL, NULL);
        fclose(file);
        util_set_error("libpng could not create an info structure");
        return 0;
    }

    /* libpng longjmps through the jump buffer it owns, so setjmp has to be
       taken on png_jmpbuf(png): a buffer the library never sees can only
       longjmp to garbage. */
    png_set_error_fn(png, &message, png_fail, png_warn);

    if (setjmp(png_jmpbuf(png))) {
        util_set_error("libpng could not decode \"%s\": %s", c->path,
                       message ? message : "unknown error");
        goto cleanup;
    }

    png_init_io(png, file);
    png_read_info(png, info);

    int width     = (int)png_get_image_width(png, info);
    int height    = (int)png_get_image_height(png, info);
    int bit_depth = png_get_bit_depth(png, info);
    int color     = png_get_color_type(png, info);

    if (width <= 0 || height <= 0) {
        util_set_error("libpng read \"%s\" as %dx%d", c->path, width, height);
        goto cleanup;
    }

    if (color == PNG_COLOR_TYPE_PALETTE)
        png_set_palette_to_rgb(png);

    if (color == PNG_COLOR_TYPE_GRAY && bit_depth < 8)
        png_set_expand_gray_1_2_4_to_8(png);

    int has_alpha = (color & PNG_COLOR_MASK_ALPHA) != 0;
    if (png_get_valid(png, info, PNG_INFO_tRNS)) {
        png_set_tRNS_to_alpha(png);
        has_alpha = 1;
    }

    if (bit_depth == 16) png_set_scale_16(png);   /* rounds, unlike strip_16 */
    png_set_gray_to_rgb(png);

    if (!has_alpha)
        png_set_add_alpha(png, 0xFF, PNG_FILLER_AFTER);

    png_set_interlace_handling(png);

    size_t row_bytes = (size_t)width * 4;
    px = (unsigned char*)heap_alloc(row_bytes * (size_t)height);
    if (!px) {
        util_set_error("out of memory for a %dx%d PNG", width, height);
        goto cleanup;
    }

    rows = (png_bytep*)heap_alloc((size_t)height * sizeof(png_bytep));
    if (!rows) {
        free(px);
        px = NULL;
        util_set_error("out of memory for the row table of a %dx%d PNG",
                       width, height);
        goto cleanup;
    }
    for (int y = 0; y < height; ++y) rows[y] = px + (size_t)y * row_bytes;

    png_read_image(png, rows);
    png_read_end(png, info);

    *rgba = px;
    *w    = width;
    *h    = height;
    status = 1;

cleanup:
    png_destroy_read_struct(&png, &info, NULL);
    fclose(file);
    free(message);
    if (rows) free(rows);
    if (!status && px) free(px);
    return status;
}

void dec_png_close(LoaderCtx* ctx_)
{
    PngCtx* c = (PngCtx*)ctx_;
    if (!c) return;
    free(c->path);
    free(c);
}
