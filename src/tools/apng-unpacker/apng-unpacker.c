/* apng-unpacker.c - split an APNG into one PNG file per frame.
 *
 *   apng-unpacker.exe IN.png OUT_DIR
 *
 * Each frame is composited exactly as an APNG player would show it: frames
 * after the first are only partial rectangles placed at an offset, so the
 * tool keeps a full-size canvas, applies blend_op when drawing each frame and
 * applies dispose_op afterwards.  Every frame is written as a standalone,
 * full-size RGBA PNG:  OUT_DIR\frame_000.png, frame_001.png, ...
 *
 * A plain (non-animated) PNG produces a single frame_000.png.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <setjmp.h>
#include <direct.h>
#include <stdbool.h>
#include <windows.h>
#include <excpt.h>

#include "../../external/libpng/include/png.h"

typedef struct
{
    png_uint_32 w, h;          /* canvas size == base image size          */
    unsigned char *px;         /* w*h*4 bytes, RGBA                       */
    unsigned char *snapshot;   /* canvas as it was before the last frame  */
} Canvas;

static bool make_dir(const char *path)
{
    size_t len = strlen(path);
    char *buf = (char *)malloc(len + 1);
    size_t i;

    if (!buf) return false;
    memcpy(buf, path, len + 1);

    /* Create every path segment so nested OUT_DIR values work too. */
    for (i = 1; i < len; i++)
    {
        if (buf[i] != '/' && buf[i] != '\\') continue;

        char c = buf[i];
        buf[i] = '\0';
        bool ok = (_mkdir(buf) == 0 || errno == EEXIST);
        buf[i] = c;
        if (!ok) { free(buf); return false; }
    }

    if (_mkdir(buf) != 0 && errno != EEXIST) { free(buf); return false; }
    free(buf);
    return true;
}

/* src drawn over dst, per the APNG "blend_op = OVER" rule. */
static void blend_over(unsigned char *dst, const unsigned char *src)
{
    unsigned int a = src[3];
    unsigned int b = dst[3];
    unsigned int out_a;

    if (a == 0) return;
    if (a == 255) { memcpy(dst, src, 4); return; }

    out_a = a + (b * (255u - a)) / 255u;
    if (out_a == 0)
    {
        dst[0] = dst[1] = dst[2] = dst[3] = 0;
        return;
    }

    for (int c = 0; c < 3; c++)
    {
        unsigned int v = (src[c] * a + (dst[c] * b * (255u - a)) / 255u) / out_a;
        dst[c] = (unsigned char)((v * 2 + 1) / 2);   /* round to nearest */
    }
    dst[3] = (unsigned char)((out_a * 2 + 1) / 2);
}

static void draw_frame(Canvas *cv, const png_byte *src,
                       png_uint_32 fw, png_uint_32 fh,
                       png_uint_32 fx, png_uint_32 fy, png_byte blend)
{
    png_uint_32 x, y;

    if (fx > cv->w) fx = cv->w;
    if (fy > cv->h) fy = cv->h;
    if (fx + fw > cv->w) fw = cv->w - fx;
    if (fy + fh > cv->h) fh = cv->h - fy;

    for (y = 0; y < fh; y++)
    {
        const png_byte *s = src + (size_t)y * fw * 4;
        unsigned char *d = cv->px + ((size_t)(fy + y) * cv->w + fx) * 4;

        if (blend == PNG_BLEND_OP_SOURCE)
            memcpy(d, s, (size_t)fw * 4);
        else
            for (x = 0; x < fw; x++) blend_over(d + x * 4, s + x * 4);
    }
}

static void clear_region(Canvas *cv, png_uint_32 fx, png_uint_32 fy,
                         png_uint_32 fw, png_uint_32 fh)
{
    png_uint_32 y;

    if (fx > cv->w) fx = cv->w;
    if (fy > cv->h) fy = cv->h;
    if (fx + fw > cv->w) fw = cv->w - fx;
    if (fy + fh > cv->h) fh = cv->h - fy;

    for (y = 0; y < fh; y++)
        memset(cv->px + ((size_t)(fy + y) * cv->w + fx) * 4, 0, (size_t)fw * 4);
}

static bool write_png(const char *path, png_uint_32 w, png_uint_32 h,
                     const unsigned char *px)
{
    FILE *fp;
    png_structp png;
    png_infop info;
    png_bytep *rows;
    png_uint_32 y;
    bool ok = false;

    fp = fopen(path, "wb");
    if (!fp)
    {
        fprintf(stderr, "error: cannot write %s\n", path);
        return false;
    }

    png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (!png) { fclose(fp); return false; }

    info = png_create_info_struct(png);
    if (!info)
    {
        png_destroy_write_struct(&png, NULL);
        fclose(fp);
        return false;
    }

    rows = (png_bytep *)malloc((size_t)h * sizeof(png_bytep));
    if (!rows)
    {
        png_destroy_write_struct(&png, &info);
        fclose(fp);
        return false;
    }
    for (y = 0; y < h; y++) rows[y] = (png_bytep)(px + (size_t)y * w * 4);

    /* libpng errors longjmp back to the setjmp inside the __try; an access
     * violation is caught by the exception handler so its origin can be shown. */
    __try
    {
        if (setjmp(png_jmpbuf(png)))
        {
            fprintf(stderr, "error: libpng failed writing %s\n", path);
        }
        else
        {
            png_init_io(png, fp);
            png_set_IHDR(png, info, w, h, 8, PNG_COLOR_TYPE_RGBA,
                         PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT,
                         PNG_FILTER_TYPE_DEFAULT);
            png_write_info(png, info);
            png_write_image(png, rows);
            png_write_end(png, NULL);
            ok = true;
        }
    }
    __except(EXCEPTION_EXECUTE_HANDLER)
    {
        fprintf(stderr, "error: access violation (0x%x) writing %s\n",
                (unsigned)GetLastError(), path);
    }

    free(rows);
    png_destroy_write_struct(&png, &info);
    fclose(fp);
    return ok;
}

/* Self-test: reopen every produced file, check it decodes, and count the
 * distinct frame images. */
static int verify_frames(const char *out_dir, int count,
                         png_uint_32 w, png_uint_32 h)
{
    unsigned long long prev_hash = 0;
    int distinct = 0, i;

    for (i = 0; i < count; i++)
    {
        char *path = (char *)malloc(strlen(out_dir) + 16);
        FILE *fp;
        png_structp png;
        png_infop info;
        png_byte *px;
        png_bytep *rows;
        png_uint_32 y, rw, rh;
        unsigned long long hash;
        bool good = false;

        if (!path) return false;
        sprintf(path, "%s\\frame_%03d.png", out_dir, i);
        fp = fopen(path, "rb");
        if (!fp)
        {
            fprintf(stderr, "error: cannot reopen %s\n", path);
            free(path);
            return false;
        }

        png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
        if (!png) { fclose(fp); free(path); return false; }

        info = png_create_info_struct(png);
        if (!info)
        {
            png_destroy_read_struct(&png, NULL, NULL);
            fclose(fp);
            free(path);
            return false;
        }

        px = (png_byte *)malloc((size_t)w * h * 4);
        rows = (png_bytep *)malloc((size_t)h * sizeof(png_bytep));
        if (!px || !rows)
        {
            png_destroy_read_struct(&png, &info, NULL);
            fclose(fp);
            free(px);
            free(rows);
            free(path);
            return false;
        }

        __try
        {
            if (setjmp(png_jmpbuf(png)))
            {
                fprintf(stderr, "error: libpng failed reading %s\n", path);
            }
            else
            {
                png_init_io(png, fp);
                png_read_info(png, info);
                rw = png_get_image_width(png, info);
                rh = png_get_image_height(png, info);
                png_set_expand(png);
                png_set_strip_16(png);
                png_set_palette_to_rgb(png);
                png_set_tRNS_to_alpha(png);
                if (png_get_color_type(png, info) != PNG_COLOR_TYPE_RGBA)
                    png_set_add_alpha(png, 0xFF, PNG_FILLER_AFTER);

                if (rw == w && rh == h)
                {
                    for (y = 0; y < rh; y++) rows[y] = px + (size_t)y * rw * 4;
                    png_read_image(png, rows);
                    good = true;
                }
                else
                {
                    fprintf(stderr, "error: frame %d is %ux%u, expected %ux%u\n",
                            i, (unsigned)rw, (unsigned)rh,
                            (unsigned)w, (unsigned)h);
                }
            }
        }
        __except(EXCEPTION_EXECUTE_HANDLER)
        {
            fprintf(stderr, "error: access violation (0x%x) reading %s\n",
                    (unsigned)GetLastError(), path);
            good = false;
        }

        if (good)
        {
            hash = 14695981254407034341ULL;   /* FNV-1a over the pixels */
            for (y = 0; y < (png_uint_32)(w * h * 4); y++)
                hash = (hash ^ px[y]) * 1099511628211ULL;
            if (i == 0 || hash != prev_hash) distinct++;
            prev_hash = hash;
        }

        free(px);
        free(rows);
        png_destroy_read_struct(&png, &info, NULL);
        fclose(fp);
        free(path);

        if (!good) return false;
    }

    printf("verify: %d frame(s) decoded as %ux%u RGBA, %d distinct image(s)\n",
           count, (unsigned)w, (unsigned)h, distinct);
    return true;
}

int main(int argc, char *argv[])
{
    const char *in_path, *out_dir;
    FILE *fp;
    png_structp png;
    png_infop info;
    png_uint_32 w, h;
    png_uint_32 num_frames = 0, num_plays = 0;
    Canvas cv;
    int i, written = 0;
    size_t canvas_bytes;

    if (argc < 3)
    {
        fprintf(stderr, "usage: apng-unpacker.exe IN.png OUT_DIR\n");
        return 2;
    }
    in_path = argv[1];
    out_dir = argv[2];

    /* Unbuffered so progress is visible even if something goes wrong. */
    setvbuf(stdout, NULL, _IONBF, 0);

    fp = fopen(in_path, "rb");
    if (!fp)
    {
        fprintf(stderr, "error: cannot open %s\n", in_path);
        return 1;
    }

    if (!make_dir(out_dir))
    {
        fprintf(stderr, "error: cannot create %s\n", out_dir);
        fclose(fp);
        return 1;
    }

    png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (!png)
    {
        fprintf(stderr, "error: png_create_read_struct failed\n");
        fclose(fp);
        return 1;
    }

    info = png_create_info_struct(png);
    if (!info)
    {
        png_destroy_read_struct(&png, NULL, NULL);
        fclose(fp);
        return 1;
    }

    __try
    {
        if (setjmp(png_jmpbuf(png)))
        {
            fprintf(stderr, "error: libpng failed reading %s\n", in_path);
            png_destroy_read_struct(&png, &info, NULL);
            fclose(fp);
            return 1;
        }

        png_init_io(png, fp);
        png_read_info(png, info);

        w = png_get_image_width(png, info);
        h = png_get_image_height(png, info);

        /* Every frame ends up as 8-bit RGBA so compositing is uniform. */
        png_set_expand(png);
        png_set_strip_16(png);
        png_set_palette_to_rgb(png);
        png_set_tRNS_to_alpha(png);
        if (png_get_color_type(png, info) != PNG_COLOR_TYPE_RGBA)
            png_set_add_alpha(png, 0xFF, PNG_FILLER_AFTER);

        /* png_get_acTL() returns a "found it" flag; the counts come out of
        * the out-parameters. */
        if (!png_get_acTL(png, info, &num_frames, &num_plays)) num_frames = 1;
    }
    __except(EXCEPTION_EXECUTE_HANDLER)
    {
        fprintf(stderr, "error: access violation (0x%x) reading header of %s\n",
                (unsigned)GetLastError(), in_path);
        png_destroy_read_struct(&png, &info, NULL);
        fclose(fp);
        return 1;
    }

    canvas_bytes = (size_t)w * h * 4;
    cv.w = w; cv.h = h;
    cv.px = (unsigned char *)malloc(canvas_bytes);
    cv.snapshot = (unsigned char *)malloc(canvas_bytes);
    if (!cv.px || !cv.snapshot)
    {
        fprintf(stderr, "error: out of memory (%u bytes needed)\n",
                (unsigned)canvas_bytes);
        free(cv.px); free(cv.snapshot);
        png_destroy_read_struct(&png, &info, NULL);
        fclose(fp);
        return 1;
    }
    memset(cv.px, 0, canvas_bytes);
    memset(cv.snapshot, 0, canvas_bytes);

    printf("%s: %ux%u, %u frame(s), %u play(s)\n",
           in_path, (unsigned)w, (unsigned)h,
           (unsigned)num_frames, (unsigned)num_plays);

    char *path = (char *)malloc(strlen(out_dir) + 16);
    if (!path)
    {
        fprintf(stderr, "error: out of memory for frame paths\n");
        free(cv.px); free(cv.snapshot);
        png_destroy_read_struct(&png, &info, NULL);
        fclose(fp);
        return 1;
    }

    for (i = 0; i < (int)num_frames; i++)
    {
        png_uint_32 fw, fh, fx, fy;
        png_uint_16 delay_num = 0, delay_den = 1;
        png_byte dispose = PNG_DISPOSE_OP_NONE, blend = PNG_BLEND_OP_SOURCE;
        png_byte *frame = NULL;   /* fw*4 bytes per row, one contiguous block */
        png_bytep *rows = NULL;
        png_uint_32 y;
        bool read_ok = false;

        __try
        {
            /* Re-arm libpng's error jump *inside* the handler so a longjmp
             * never escapes the __try block. */
            if (setjmp(png_jmpbuf(png)))
            {
                fprintf(stderr, "error: libpng failed on frame %d\n", i);
            }
            else
            {
                if (i == 0)
                {
                    /* Frame 0 is the base image; use its fcTL when present. */
                    fw = w; fh = h; fx = 0; fy = 0;
                    if (png_get_next_frame_fcTL(png, info, &fw, &fh, &fx, &fy,
                                               &delay_num, &delay_den,
                                               &dispose, &blend) == 0)
                    {
                        fw = w; fh = h; fx = 0; fy = 0;
                    }
                }
                else
                {
                    png_read_frame_head(png, info);
                    if (png_get_next_frame_fcTL(png, info, &fw, &fh, &fx, &fy,
                                               &delay_num, &delay_den,
                                               &dispose, &blend) == 0)
                    {
                        fprintf(stderr, "error: missing fcTL for frame %d\n", i);
                        fw = fh = 0;
                    }
                }

                if (fw && fh)
                {
                    frame = (png_byte *)malloc((size_t)fh * fw * 4);
                    rows = (png_bytep *)malloc((size_t)fh * sizeof(png_bytep));
                    if (!frame || !rows)
                    {
                        fprintf(stderr, "error: out of memory for frame %d\n", i);
                    }
                    else
                    {
                        for (y = 0; y < fh; y++)
                            rows[y] = frame + (size_t)y * fw * 4;
                        png_read_image(png, rows);
                        read_ok = true;
                    }
                }

                if (read_ok)
                {
                    memcpy(cv.snapshot, cv.px, canvas_bytes);
                    draw_frame(&cv, frame, fw, fh, fx, fy, blend);

                    sprintf(path, "%s\\frame_%03d.png", out_dir, i);
                    if (write_png(path, w, h, cv.px))
                    {
                        written++;
                        printf("  frame %03d: %ux%u @ %u,%u "
                               "delay=%u/%u dispose=%u blend=%u\n",
                               i, (unsigned)fw, (unsigned)fh,
                               (unsigned)fx, (unsigned)fy,
                               (unsigned)delay_num, (unsigned)delay_den,
                               (unsigned)dispose, (unsigned)blend);

                        /* dispose_op is applied after the frame is shown. */
                        if (dispose == PNG_DISPOSE_OP_PREVIOUS)
                            memcpy(cv.px, cv.snapshot, canvas_bytes);
                        else if (dispose == PNG_DISPOSE_OP_BACKGROUND)
                            clear_region(&cv, fx, fy, fw, fh);
                    }
                }
            }
        }
        __except(EXCEPTION_EXECUTE_HANDLER)
        {
            fprintf(stderr, "error: access violation (0x%x) on frame %d\n",
                    (unsigned)GetLastError(), i);
            read_ok = false;
        }

        free(frame);
        free(rows);

        if (!read_ok) break;
    }

    png_destroy_read_struct(&png, &info, NULL);
    fclose(fp);
    free(path);
    free(cv.px);
    free(cv.snapshot);

    if (written != (int)num_frames)
    {
        fprintf(stderr, "error: wrote %d of %u frames\n",
                written, (unsigned)num_frames);
        return 1;
    }

    if (!verify_frames(out_dir, written, w, h))
    {
        fprintf(stderr, "error: verification of output frames failed\n");
        return 1;
    }

    printf("PASS: %d frame(s) written to %s\n", written, out_dir);
    return 0;
}
