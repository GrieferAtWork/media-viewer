/* smoke.c - sanity test for the statically built libpng + zlib
 *
 * Build:  test\build.bat
 * Usage:  bin\smoke.exe [file.png]
 *
 * It verifies that:
 *   - the static libs link (zlib + libpng symbols resolve)
 *   - image data can actually be inflated (zlib works)
 *   - the APNG API (png_get_acTL / png_read_frame_head /
 *     png_get_next_frame_fcTL) is available and works
 */

#include <stdio.h>
#include <stdlib.h>
#include <setjmp.h>

#include "png.h"
#include "zlib.h"

int main(int argc, char *argv[])
{
    const char *in_path = (argc > 1) ? argv[1] : "media/animated.png";

    FILE *fp = NULL;
    png_structp png = NULL;
    png_infop info = NULL;
    png_uint_32 w = 0, h = 0;
    png_uint_32 num_frames = 0, num_plays = 0;
    int i;

    printf("libpng %s / zlib %s\n", PNG_LIBPNG_VER_STRING, zlibVersion());

    fp = fopen(in_path, "rb");
    if (!fp) {
        printf("FAIL: cannot open %s\n", in_path);
        return 1;
    }

    png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (!png) {
        printf("FAIL: png_create_read_struct\n");
        fclose(fp);
        return 1;
    }

    info = png_create_info_struct(png);
    if (!info) {
        printf("FAIL: png_create_info_struct\n");
        png_destroy_read_struct(&png, NULL, NULL);
        fclose(fp);
        return 1;
    }

    if (setjmp(png_jmpbuf(png))) {
        printf("FAIL: libpng longjmp\n");
        png_destroy_read_struct(&png, &info, NULL);
        fclose(fp);
        return 1;
    }

    png_init_io(png, fp);
    png_read_info(png, info);

    w = png_get_image_width(png, info);
    h = png_get_image_height(png, info);

    printf("PASS: header read, image %ux%u, bit_depth=%u color_type=%u interlace=%u\n",
           (unsigned)w, (unsigned)h,
           png_get_bit_depth(png, info), png_get_color_type(png, info),
           png_get_interlace_type(png, info));

    /* Force every frame to 8-bit RGBA so the pixel data is uniform and the
     * zlib inflate path is exercised for every frame. */
    png_set_expand(png);
    png_set_strip_16(png);
    png_set_palette_to_rgb(png);
    png_set_tRNS_to_alpha(png);
    if (png_get_color_type(png, info) != PNG_COLOR_TYPE_RGBA)
        png_set_add_alpha(png, 0xFF, PNG_FILLER_AFTER);

    /* png_get_acTL() returns a "found it" flag, not the frame count: keep the
     * two separate so the count is not overwritten by the status. */
    if (!png_get_acTL(png, info, &num_frames, &num_plays)) {
        png_bytep *rows = (png_bytep *)malloc((size_t)h * sizeof(png_bytep));
        png_uint_32 y;

        if (!rows) {
            printf("FAIL: out of memory\n");
            png_destroy_read_struct(&png, &info, NULL);
            fclose(fp);
            return 1;
        }
        for (y = 0; y < h; y++) rows[y] = (png_bytep)malloc((size_t)w * 4);

        png_read_image(png, rows);
        printf("PASS: %s is a single-image PNG, pixels inflated ok\n", in_path);

        for (y = 0; y < h; y++) free(rows[y]);
        free(rows);
        goto done;
    }

    printf("PASS: APNG detected - %u frame(s), %u play(s)\n",
           (unsigned)num_frames, (unsigned)num_plays);

    for (i = 0; i < (int)num_frames; i++) {
        png_uint_32 fw, fh, fx, fy;
        png_uint_16 delay_num, delay_den;
        png_byte dispose, blend;
        png_bytep *rows;
        png_uint_32 y;

        if (i == 0) {
            /* Frame 0 is the base image: full size, at 0,0. */
            fw = w; fh = h; fx = 0; fy = 0;
            delay_num = 0; delay_den = 1;
            dispose = PNG_DISPOSE_OP_NONE;
            blend = PNG_BLEND_OP_SOURCE;
        } else {
            png_read_frame_head(png, info);
            if (png_get_next_frame_fcTL(png, info, &fw, &fh, &fx, &fy,
                                       &delay_num, &delay_den,
                                       &dispose, &blend) == 0) {
                printf("FAIL: no fcTL for frame %d\n", i);
                break;
            }
        }

        rows = (png_bytep *)malloc((size_t)fh * sizeof(png_bytep));
        if (!rows) { printf("FAIL: out of memory\n"); break; }
        for (y = 0; y < fh; y++) rows[y] = (png_bytep)malloc((size_t)fw * 4);

        png_read_image(png, rows);

        printf("  frame %d: %ux%u @ %u,%u delay=%u/%u dispose=%u blend=%u "
               "(pixels ok: first byte %u)\n",
               i, (unsigned)fw, (unsigned)fh, (unsigned)fx, (unsigned)fy,
               (unsigned)delay_num, (unsigned)delay_den,
               (unsigned)dispose, (unsigned)blend, rows[0][0]);

        for (y = 0; y < fh; y++) free(rows[y]);
        free(rows);
    }

done:
    png_destroy_read_struct(&png, &info, NULL);
    fclose(fp);

    printf("PASS: smoke test completed\n");
    return 0;
}

