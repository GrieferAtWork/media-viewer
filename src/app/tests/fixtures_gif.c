#include "../definc.h"
//

#include "fixtures_gif.h"
#include "fixtures.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../util.h"

/* gifcap is included as source: jo_gif.c brings the writer and its LZW encoder
   (which the hand-built frames below reuse), kdtree.c the palette search. */
#include "../../external/gifcap/jo_gif.h"
#include "../../external/gifcap/kdtree.c"
#include "../../external/gifcap/jo_gif.c"

/* --------------------------------------------------------------------------
   The fixture palette. Index 0 is the entry gifcap uses as the transparent
   delta marker. Indices 1..255 repeat 64 colours whose channels step by 85, so
   a nearest-colour search can never land on the wrong one, and no drawn colour
   is pure black - black is index 0.
   -------------------------------------------------------------------------- */
static const int g_levels[4] = { 0, 85, 170, 255 };

void fixture_gif_color(int index, int* r, int* g, int* b)
{
    int t = index <= 1 ? 0 : (index - 1) % 64;
    *r = g_levels[(t / 16) % 4];
    *g = g_levels[(t / 4) % 4];
    *b = g_levels[t % 4];
}

static void gif_palette(unsigned char* pal)
{
    memset(pal, 0, 768);
    for (int i = 1; i < 256; ++i) {
        int r, g, b;
        fixture_gif_color(i, &r, &g, &b);
        pal[i * 3 + 0] = (unsigned char)r;
        pal[i * 3 + 1] = (unsigned char)g;
        pal[i * 3 + 2] = (unsigned char)b;
    }
}

static void put16(FILE* fp, int v)
{
    fputc(v & 0xFF, fp);
    fputc((v >> 8) & 0xFF, fp);
}

/* ------------------------------------------------ frames written by gifcap */

bool fixture_write_gif_pixels(const char* name, int w, int h, int loop,
                              const int* frame_pixels, const int* delays_cs,
                              int frames)
{
    if (w <= 0 || h <= 0 || frames <= 0 || !frame_pixels) return false;

    char* path = fixture_path(name);
    jo_gif_t gif;
    if (jo_gif_start(&gif, path, (short)w, (short)h, (short)loop, 255)) {
        util_set_error("gifcap could not open %s", path_basename(path));
        free(path);
        return false;
    }
    /* numColors 255 leaves the caller's palette in place: no quantization. */
    gif_palette(gif.palette);

    unsigned char* rgba = (unsigned char*)malloc((size_t)w * (size_t)h * 4);
    if (!rgba) {
        jo_gif_end(&gif);
        free(gif.palkdn);
        util_set_error("out of memory for the GIF fixture %s", name);
        free(path);
        return false;
    }

    for (int f = 0; f < frames; ++f) {
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                int r, g, b;
                fixture_gif_color(frame_pixels[(size_t)f * w * h + (size_t)y * w + x],
                                  &r, &g, &b);
                unsigned char* p = rgba + ((size_t)y * w + x) * 4;
                p[0] = (unsigned char)r; p[1] = (unsigned char)g;
                p[2] = (unsigned char)b; p[3] = 255;
            }
        }
        jo_gif_frame(&gif, rgba, (short)(delays_cs ? delays_cs[f] : 10), 0);
    }

    jo_gif_end(&gif);
    free(gif.palkdn);
    free(rgba);
    free(path);
    return true;
}

/* ------------------------------------------------ frames built by hand */

static void write_frames(FILE* fp, int w, int h, int loop,
                         const GifFrameSpec* frames, int count, bool magic87)
{
    unsigned char pal[768];
    gif_palette(pal);

    fwrite(magic87 ? "GIF87a" : "GIF89a", 1, 6, fp);
    put16(fp, w); put16(fp, h);
    fputc(0xF7, fp);            /* a 256-entry global colour table */
    fputc(0, fp); fputc(0, fp); /* background index, aspect ratio */
    fwrite(pal, 1, sizeof(pal), fp);

    if (loop >= 0) {
        fwrite("\x21\xFF\x0BNETSCAPE2.0\x03\x01", 1, 16, fp);
        put16(fp, loop);
        fputc(0, fp);
    }

    for (int i = 0; i < count; ++i) {
        const GifFrameSpec* f = &frames[i];

        if (f->delay_cs || f->dispose || f->transparent >= 0) {
            fwrite("\x21\xF9\x04", 1, 3, fp);
            int flags = (f->dispose & 7) << 2;
            if (f->transparent >= 0) flags |= 1;
            fputc(flags, fp);
            put16(fp, f->delay_cs);
            fputc(f->transparent >= 0 ? f->transparent : 0, fp);
            fputc(0, fp);                         /* end of the extension */
        }

        fputc(',', fp);
        put16(fp, f->x); put16(fp, f->y);
        put16(fp, f->w); put16(fp, f->h);

        int flags = 0;
        if (f->local_base > 0) flags |= 0x80 | 1;   /* four entries */
        if (f->interlaced)     flags |= 0x40;
        fputc(flags, fp);

        if (f->local_base > 0) {
            for (int e = 0; e < 4; ++e) {
                int r, g, b;
                fixture_gif_color(f->local_base + e, &r, &g, &b);
                fputc(r, fp); fputc(g, fp); fputc(b, fp);
            }
        }

        int pixels = f->data_pixels > 0 ? f->data_pixels : f->w * f->h;
        fputc(8, fp);                               /* LZW minimum code size */
        unsigned char* indexed = (unsigned char*)malloc((size_t)pixels);
        if (!indexed) return;

        /* An interlaced stream carries its rows pass by pass: 0,4,2,6,1,3,... */
        static const int pass_start[4] = { 0, 4, 2, 1 };
        static const int pass_step[4]  = { 8, 8, 4, 2 };
        int pass = 0, row = 0;
        for (int i2 = 0; i2 < pixels; ++i2) {
            indexed[i2] = (unsigned char)(f->index + (f->per_row ? row % 4 : 0));
            if (f->w > 0 && i2 % f->w == f->w - 1) {
                if (f->interlaced) {
                    row += pass_step[pass];
                    while (row >= f->h && pass < 3) { ++pass; row = pass_start[pass]; }
                } else {
                    ++row;
                }
            }
        }
        jo_gif_lzw_encode(indexed, pixels, fp);
        free(indexed);
        fputc(0, fp);                               /* end of the sub-blocks */
    }

    fputc(0x3B, fp);
}

bool fixture_write_gif_frames(const char* name, int w, int h, int loop,
                              const GifFrameSpec* frames, int count, bool magic87)
{
    if (w <= 0 || h <= 0 || count <= 0) return false;

    char* path = fixture_path(name);
    FILE* fp = fopen(path, "wb");
    if (!fp) {
        util_set_error("could not write the GIF fixture %s", path_basename(path));
        free(path);
        return false;
    }

    write_frames(fp, w, h, loop, frames, count, magic87);
    fclose(fp);
    free(path);
    return true;
}

/* The same frames, with the file's last 30 bytes gone: the frame data runs off
   the end of the file. */
bool fixture_write_gif_truncated(const char* name, int w, int h,
                                 const GifFrameSpec* frames, int count)
{
    if (!fixture_write_gif_frames(name, w, h, 1, frames, count, false)) return false;

    char* path = fixture_path(name);
    size_t len = 0;
    char* data = heap_read_file(path, &len);
    free(path);
    if (!data) return false;

    bool ok = len > 30 ? fixture_write_raw(name, data, len - 30) : false;
    free(data);
    if (!ok) util_set_error("the truncated GIF fixture %s could not be written", name);
    return ok;
}

bool fixture_write_gif_no_palette(const char* name, int w, int h)
{
    if (w <= 0 || h <= 0) return false;

    char* path = fixture_path(name);
    FILE* fp = fopen(path, "wb");
    if (!fp) {
        util_set_error("could not write the GIF fixture %s", path_basename(path));
        free(path);
        return false;
    }

    fwrite("GIF89a", 1, 6, fp);
    put16(fp, w); put16(fp, h);
    fputc(0, fp);                 /* no global colour table */
    fputc(0, fp); fputc(0, fp);

    fputc(',', fp);
    put16(fp, 0); put16(fp, 0);
    put16(fp, w); put16(fp, h);
    fputc(0, fp);                 /* no local colour table either */
    fputc(8, fp);                 /* LZW minimum code size */
    fputc(2, fp); fputc(0, fp); fputc(0, fp);
    fputc(0, fp);                 /* end of the sub-blocks */
    fputc(0x3B, fp);

    fclose(fp);
    free(path);
    return true;
}

/* --------------------------------------------------------------- the set */

void fixtures_prepare_gif(void)
{
    static const GifFrameSpec loop3[] = {
        { 0, 0, 6, 6, 17, 5, 0, -1, 0, 0, 0, 0 },
        { 0, 0, 6, 6, 33, 5, 0, -1, 0, 0, 0, 0 },
        { 0, 0, 6, 6, 51, 5, 0, -1, 0, 0, 0, 0 }
    };
    static const GifFrameSpec interlaced[] = {
        { 0, 0, 8, 8, 41, 10, 0, -1, 0, 1, 1, 0 }
    };
    static const GifFrameSpec dispose2[] = {
        { 0,  0, 16, 12, 17, 10, 0, -1, 0, 0, 0, 0 },
        { 3,  4,  5,  7, 33, 10, 2, -1, 0, 0, 0, 0 },
        { 0,  0,  1,  1, 51, 10, 0, -1, 0, 0, 0, 0 }
    };
    static const GifFrameSpec dispose3[] = {
        { 0, 0, 8, 8, 17, 10, 0, -1, 0, 0, 0, 0 },
        { 2, 2, 4, 4, 33, 10, 3, -1, 0, 0, 0, 0 },
        { 0, 0, 1, 1, 51, 10, 0, -1, 0, 0, 0, 0 }
    };
    static const GifFrameSpec transparent[] = {
        { 0, 0, 6, 6, 0, 10, 1, 0, 0, 0, 1, 0 }
    };
    static const GifFrameSpec local_palette[] = {
        { 0, 0, 8, 8, 17, 10, 0, -1,   0, 0, 0, 0 },
        { 0, 0, 8, 8,  1, 10, 0, -1, 100, 0, 0, 0 }
    };
    static const GifFrameSpec gif87a[] = {
        { 0, 0, 8, 8, 17, 0, 0, -1, 0, 0, 0, 0 }
    };
    static const GifFrameSpec short_frame[] = {
        { 0, 0, 8, 8, 17, 10, 0, -1, 0, 0, 0, 16 }
    };
    static const GifFrameSpec zero_frame[] = {
        { 0, 0, 0, 5, 17, 10, 0, -1, 0, 0, 0, 1 }
    };

    /* Four flat frames, forever, at 100/200/300/400 ms. */
    {
        int w = 8, h = 8, frames = 4;
        static const int idx[4]   = { 17, 33, 51, 67 };
        static const int delay[4] = { 10, 20, 30, 40 };
        int* px = (int*)malloc((size_t)w * h * frames * sizeof(int));
        if (!px) return;
        for (int f = 0; f < frames; ++f)
            for (int i = 0; i < w * h; ++i) px[(size_t)f * w * h + i] = idx[f];
        fixture_write_gif_pixels("anim4.gif", w, h, 0, px, delay, frames);
        free(px);
    }

    /* Seventy-five frames held one second each: long enough for a frame
       reference to reach minutes. */
    {
        int w = 8, h = 8, frames = 75;
        int* px     = (int*)malloc((size_t)w * h * frames * sizeof(int));
        int* delay  = (int*)malloc((size_t)frames * sizeof(int));
        if (px && delay) {
            for (int f = 0; f < frames; ++f) {
                delay[f] = 100;                      /* centiseconds: 1 s */
                for (int i = 0; i < w * h; ++i) px[(size_t)f * w * h + i] = 17 + f;
            }
            fixture_write_gif_pixels("slow75.gif", w, h, 0, px, delay, frames);
        }
        free(px);
        free(delay);
    }

    /* No Netscape extension: the file plays once. */
    {
        int w = 8, h = 8, frames = 2;
        static const int idx[2]   = { 17, 33 };
        static const int delay[2] = { 25, 25 };
        int* px = (int*)malloc((size_t)w * h * frames * sizeof(int));
        if (!px) return;
        for (int f = 0; f < frames; ++f)
            for (int i = 0; i < w * h; ++i) px[(size_t)f * w * h + i] = idx[f];
        fixture_write_gif_pixels("anim_once.gif", w, h, -1, px, delay, frames);
        free(px);
    }

    /* Frame 1 redraws only its left half; the unchanged right half arrives as
       gifcap's transparent delta entry and must not erase frame 0. */
    {
        int w = 16, h = 16, frames = 2;
        int* px = (int*)malloc((size_t)w * h * frames * sizeof(int));
        if (!px) return;
        for (int f = 0; f < frames; ++f)
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                    px[(size_t)f * w * h + (size_t)y * w + x] =
                        (f == 1 && x < w / 2) ? 33 : 17;
        fixture_write_gif_pixels("delta.gif", w, h, 0, px, NULL, frames);
        free(px);
    }

    fixture_write_gif_frames("anim_loop3.gif",   6, 6, 3, loop3,      3, false);
    fixture_write_gif_frames("interlaced.gif",   8, 8, 1, interlaced, 1, false);
    fixture_write_gif_frames("dispose2.gif",    16, 12, 1, dispose2,   3, false);
    fixture_write_gif_frames("dispose3.gif",     8, 8, 1, dispose3,    3, false);
    fixture_write_gif_frames("transparent.gif",   6, 6, 1, transparent, 1, false);
    fixture_write_gif_frames("local_palette.gif", 8, 8, 1, local_palette, 2, false);
    fixture_write_gif_frames("gif87a.gif",       8, 8, -1, gif87a,     1, true);
    fixture_write_gif_frames("short_frame.gif",  8, 8, 1, short_frame,  1, false);
    fixture_write_gif_frames("zero_frame.gif",   8, 8, 1, zero_frame,   1, false);
    fixture_write_gif_no_palette("no_palette.gif", 8, 8);

    /* A frame big enough for its compressed data to span several sub-blocks:
       cancellation has something to stop in the middle of. */
    {
        int w = 100, h = 100, frames = 3;
        int* px = (int*)malloc((size_t)w * h * frames * sizeof(int));
        if (!px) return;
        for (int f = 0; f < frames; ++f)
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                    px[(size_t)f * w * h + (size_t)y * w + x] =
                        1 + (x * 7 + y * 13 + f * 5) % 8;
        fixture_write_gif_pixels("noisy.gif", w, h, 0, px, NULL, frames);
        free(px);
    }

    fixture_write_gif_truncated("cut_frame.gif", 8, 8, gif87a, 1);
}
