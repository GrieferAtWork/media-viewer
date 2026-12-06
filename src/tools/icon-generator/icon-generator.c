/* icon-generator.c - generates every .ico src/app/res.rc embeds: one glyph per
   command ("cmd-<command>.ico") plus the application icon ("app-icon.ico").

   The glyph geometry lives in glyphs.c; here the primitives are rasterised with
   4x4 supersampling and written. Command glyphs are white with coverage in the
   alpha, tinted by the viewer; the application icon is coloured, primitives
   painted in the order they are added. Each .ico holds one image per size:
   uncompressed 32-bit BGRA BMPs plus the 1-bit AND mask (1 = transparent).

   usage: icon-generator.exe [out-dir] [--size N] [--sizes L] [--preview]
     out-dir default "icons"; --size master size (96); --sizes comma-separated
     ladder (16,24,32,48,64 plus the master); --preview writes preview.png.
     Without --sizes, command glyphs use the default ladder and the app icon its
     own up to 256 px. The command list mirrors the labels in src/app/ui_menu.c.

     Every .ico is written together with a .png of the same stem: its largest
     embedded size, centred on a checkerboard.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <math.h>
#include <direct.h>
#include <windows.h>   /* BITMAPINFOHEADER / BI_RGB for the .ico writer */

#include "glyphs.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../../external/stb/stb_image_write.h"

#define SUB          4      /* samples per pixel for the anti-aliasing          */
#define DEFAULT_SIZE 96

/* ---------------------------------------------------------------------------
   Coverage tests
   --------------------------------------------------------------------------- */

static double seg_dist(Vec a, Vec b, double x, double y)
{
    double dx = b.x - a.x, dy = b.y - a.y;
    double len2 = dx*dx + dy*dy;
    double t = len2 > 1e-12 ? ((x - a.x)*dx + (y - a.y)*dy) / len2 : 0.0;
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    double px = a.x + t*dx - x, py = a.y + t*dy - y;
    return sqrt(px*px + py*py);
}

static bool poly_inside(const Vec* v, int n, double x, double y)
{
    bool inside = false;
    for (int i = 0, j = n - 1; i < n; j = i++) {
        double xi = v[i].x, yi = v[i].y, xj = v[j].x, yj = v[j].y;
        if (((yi > y) != (yj > y)) &&
            (x < (xj - xi) * (y - yi) / (yj - yi + 1e-12) + xi))
            inside = !inside;
    }
    return inside;
}

/* Signed distance to a rounded rectangle: negative inside. */
static double rrect_sdf(double x, double y, const Prim* p)
{
    double hw = p->rw / 2.0, hh = p->rh / 2.0;
    double cx = p->rx + hw, cy = p->ry + hh;
    double cr = p->cr;
    if (cr > hh) cr = hh;
    if (cr > hw) cr = hw;

    double qx = fabs(x - cx) - (hw - cr);
    double qy = fabs(y - cy) - (hh - cr);
    double ox = qx > 0 ? qx : 0.0;
    double oy = qy > 0 ? qy : 0.0;

    if (ox > 0 || oy > 0) return sqrt(ox*ox + oy*oy) - cr;
    /* Inside the straight part: the distance to the nearest edge. */
    double dx = hw - fabs(x - cx);
    double dy = hh - fabs(y - cy);
    return -(dx < dy ? dx : dy);
}

static bool prim_inside(const Prim* p, double x, double y)
{
    switch (p->kind) {
        case P_POLY: return poly_inside(p->p, p->n, x, y);

        case P_PATH:
            for (int i = 0; i + 1 < p->n; ++i)
                if (seg_dist(p->p[i], p->p[i+1], x, y) <= p->w / 2.0) return true;
            return false;

        case P_DISC: {
            double dx = x - p->p[0].x, dy = y - p->p[0].y;
            return dx*dx + dy*dy <= p->r * p->r;
        }

        case P_RING: {
            double dx = x - p->p[0].x, dy = y - p->p[0].y;
            return fabs(sqrt(dx*dx + dy*dy) - p->r) <= p->w / 2.0;
        }

        case P_ARC: {
            double dx = x - p->p[0].x, dy = y - p->p[0].y;
            if (fabs(sqrt(dx*dx + dy*dy) - p->r) > p->w / 2.0) return false;
            double a = atan2(dy, dx) * 180.0 / PI;
            if (a < 0) a += 360.0;
            double delta = a - p->a0;
            while (delta < 0) delta += 360.0;
            while (delta >= 360.0) delta -= 360.0;
            if (p->sweep >= 0) return delta <= p->sweep;
            return (360.0 - delta) <= -p->sweep;
        }

        case P_RRECT: {
            double d = rrect_sdf(x, y, p);
            return p->w > 0 ? fabs(d) <= p->w / 2.0 : d <= 0.0;
        }
    }
    return false;
}

/* ---------------------------------------------------------------------------
   Rasterising: per pixel the alpha is the fraction of samples covered, and the
   colour is the average of the inks covering them. Primitives are painted in
   the order they were added: the last one covering a sample decides its ink,
   and a hole painted on top makes the sample empty.
   --------------------------------------------------------------------------- */

static void render_glyph(const Glyph* g, int size, unsigned char* rgba)
{
    double scale = (double)size / GRID;

    for (int py = 0; py < size; ++py) {
        for (int px = 0; px < size; ++px) {
            int hit = 0;
            double sumr = 0, sumg = 0, sumb = 0;

            for (int sy = 0; sy < SUB; ++sy) {
                for (int sx = 0; sx < SUB; ++sx) {
                    double gx = (px + (sx + 0.5) / SUB) / scale;
                    double gy = (py + (sy + 0.5) / SUB) / scale;

                    for (int i = g->count - 1; i >= 0; --i) {
                        if (!prim_inside(&g->prim[i], gx, gy)) continue;
                        if (!g->prim[i].hole) {
                            sumr += g->prim[i].ir;
                            sumg += g->prim[i].ig;
                            sumb += g->prim[i].ib;
                            ++hit;
                        }
                        break;   /* the topmost primitive decides this sample */
                    }
                }
            }

            size_t o = ((size_t)py * (size_t)size + (size_t)px) * 4;
            if (!hit) { rgba[o] = rgba[o+1] = rgba[o+2] = rgba[o+3] = 0; continue; }

            rgba[o]   = (unsigned char)(sumr / hit + 0.5);
            rgba[o+1] = (unsigned char)(sumg / hit + 0.5);
            rgba[o+2] = (unsigned char)(sumb / hit + 0.5);
            rgba[o+3] = (unsigned char)((hit * 255.0 / (SUB * SUB)) + 0.5);
        }
    }
}

/* ---------------------------------------------------------------------------
   .ico writing: the standard ICONFORMAT - 6-byte header, one 16-byte directory
   entry per image, then one uncompressed 32-bit BMP per image. biHeight = 2 *
   size (the mask rows are counted), pixels run bottom-up in BGRA, followed by a
   1-bit AND mask (1 = transparent). The alpha carries the anti-aliasing; the
   mask is the fallback.
   --------------------------------------------------------------------------- */

static bool write_ico(const char* path, const Glyph* g, const int* sizes, int ns)
{
    unsigned char** img = (unsigned char**)malloc((size_t)ns * sizeof(unsigned char*));
    int* isize = (int*)malloc((size_t)ns * sizeof(int));
    if (!img || !isize) { free(img); free(isize); return false; }

    /* Each size is rasterised before the directory is written. */
    for (int k = 0; k < ns; ++k) {
        int n = sizes[k];
        img[k] = (unsigned char*)malloc((size_t)n * n * 4);
        if (!img[k]) {
            for (int j = 0; j < k; ++j) free(img[j]);
            free(img); free(isize);
            return false;
        }
        render_glyph(g, n, img[k]);
        int maskbytes = ((n + 31) / 32) * 4 * n;
        isize[k] = 40 + n * n * 4 + maskbytes;
    }

    FILE* f = fopen(path, "wb");
    if (!f) {
        for (int k = 0; k < ns; ++k) free(img[k]);
        free(img); free(isize);
        return false;
    }

    unsigned char dir[6] = { 0, 0, 1, 0, (unsigned char)ns, 0 };
    fwrite(dir, 1, 6, f);

    int offset = 6 + ns * 16;
    for (int k = 0; k < ns; ++k) {
        int n = sizes[k];
        unsigned char e[16];
        e[0] = (unsigned char)(n >= 256 ? 0 : n);
        e[1] = (unsigned char)(n >= 256 ? 0 : n);
        e[2] = 0; e[3] = 0;
        e[4] = 1; e[5] = 0;
        e[6] = 32; e[7] = 0;
        e[8]  = (unsigned char)(isize[k] & 0xFF);
        e[9]  = (unsigned char)((isize[k] >> 8) & 0xFF);
        e[10] = (unsigned char)((isize[k] >> 16) & 0xFF);
        e[11] = (unsigned char)((isize[k] >> 24) & 0xFF);
        e[12] = (unsigned char)(offset & 0xFF);
        e[13] = (unsigned char)((offset >> 8) & 0xFF);
        e[14] = (unsigned char)((offset >> 16) & 0xFF);
        e[15] = (unsigned char)((offset >> 24) & 0xFF);
        fwrite(e, 1, 16, f);
        offset += isize[k];
    }

    for (int k = 0; k < ns; ++k) {
        int n = sizes[k];

        BITMAPINFOHEADER bh;
        memset(&bh, 0, sizeof(bh));
        bh.biSize      = 40;
        bh.biWidth     = n;
        bh.biHeight    = n * 2;   /* pixel rows plus the mask rows */
        bh.biPlanes    = 1;
        bh.biBitCount  = 32;
        bh.biCompression = BI_RGB;
        fwrite(&bh, 1, 40, f);

        /* Pixels bottom-up, BGRA. */
        for (int y = n - 1; y >= 0; --y) {
            for (int x = 0; x < n; ++x) {
                unsigned char* p = &img[k][(y * n + x) * 4];
                unsigned char q[4] = { p[2], p[1], p[0], p[3] };
                fwrite(q, 1, 4, f);
            }
        }

        /* AND mask, one padded row per scanline: 1 = transparent. */
        int maskrow = ((n + 31) / 32) * 4;
        for (int y = 0; y < n; ++y) {
            for (int w = 0; w < maskrow; ++w) {
                unsigned char m = 0;
                for (int bit = 0; bit < 8; ++bit) {
                    int x = w * 8 + bit;
                    if (x >= n) break;
                    if (img[k][(y * n + x) * 4 + 3] < 128)
                        m |= (unsigned char)(1 << (7 - bit));
                }
                fwrite(&m, 1, 1, f);
            }
        }
    }

    fclose(f);
    for (int k = 0; k < ns; ++k) free(img[k]);
    free(img); free(isize);
    return true;
}

/* ---------------------------------------------------------------------------
    PNG previews: each .ico gets a sibling .png holding its largest embedded
    size on a checkerboard, so the glyph can be inspected as a plain image.
    --------------------------------------------------------------------------- */

#define PREVIEW_PAD 12   /* clear margin around every rendered cell */

static void fill_checker(unsigned char* buf, int W, int H)
{
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            size_t o = ((size_t)y * (size_t)W + (size_t)x) * 4;
            unsigned char v = (((x >> 3) ^ (y >> 3)) & 1) ? 18 : 34;
            buf[o] = buf[o+1] = buf[o+2] = v;
            buf[o+3] = 255;
        }
}

/* Alpha-composites a size x size RGBA image into an opaque RGBA buffer. */
static void blit_rgba(unsigned char* dst, int W, int ox, int oy,
                      const unsigned char* src, int size)
{
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            size_t d = ((size_t)(oy + y) * (size_t)W + (size_t)(ox + x)) * 4;
            size_t s = ((size_t)y * (size_t)size + (size_t)x) * 4;
            double a = src[s + 3] / 255.0;
            dst[d]   = (unsigned char)(dst[d]   * (1.0 - a) + src[s]   * a + 0.5);
            dst[d+1] = (unsigned char)(dst[d+1] * (1.0 - a) + src[s+1] * a + 0.5);
            dst[d+2] = (unsigned char)(dst[d+2] * (1.0 - a) + src[s+2] * a + 0.5);
        }
    }
}

/* The preview PNG shows the biggest embedded size only. */
static bool write_icon_png(const char* path, const Glyph* g, const int* sizes, int ns)
{
    int size = 0;
    for (int k = 0; k < ns; ++k)
        if (sizes[k] > size) size = sizes[k];

    int W = size + 2 * PREVIEW_PAD, H = W;

    unsigned char* sheet = (unsigned char*)malloc((size_t)W * H * 4);
    unsigned char* rgba  = (unsigned char*)malloc((size_t)size * size * 4);
    if (!sheet || !rgba) { free(sheet); free(rgba); return false; }

    fill_checker(sheet, W, H);
    render_glyph(g, size, rgba);
    blit_rgba(sheet, W, PREVIEW_PAD, PREVIEW_PAD, rgba, size);

    bool ok = stbi_write_png(path, W, H, 4, sheet, W * 4);
    free(sheet); free(rgba);
    return ok;
}

static void write_sheet(const char* outdir, int size)
{
    int cols = 5;
    int rows = (ICON_COUNT + cols - 1) / cols;
    int cell = size + 2 * PREVIEW_PAD;
    int W = cols * cell, H = rows * cell;

    unsigned char* sheet = (unsigned char*)malloc((size_t)W * H * 4);
    if (!sheet) return;

    fill_checker(sheet, W, H);

    for (int i = 0; i < ICON_COUNT; ++i) {
        Glyph g; memset(&g, 0, sizeof(g));
        ICONS[i].build(&g, ICONS[i].dir);

        unsigned char* rgba = (unsigned char*)malloc((size_t)size * size * 4);
        if (!rgba) break;
        render_glyph(&g, size, rgba);

        int cx = (i % cols) * cell + PREVIEW_PAD;
        int cy = (i / cols) * cell + PREVIEW_PAD;
        blit_rgba(sheet, W, cx, cy, rgba, size);
        free(rgba);
    }

    char* path = (char*)malloc(strlen(outdir) + 13);
    if (!path) { free(sheet); return; }
    sprintf(path, "%s\\preview.png", outdir);
    if (!stbi_write_png(path, W, H, 4, sheet, W * 4))
        fprintf(stderr, "icon-generator: could not write %s\n", path);
    free(path);
    free(sheet);
}

static bool push_size(int** sizes, int* ns, int* cap, int s)
{
    if (*ns == *cap) {
        int ncap = *cap ? *cap * 2 : 8;
        int* p = (int*)realloc(*sizes, (size_t)ncap * sizeof(int));
        if (!p) return false;
        *sizes = p;
        *cap = ncap;
    }
    (*sizes)[(*ns)++] = s;
    return true;
}

static int size_count(const int* list)
{
    int n = 0;
    while (list[n]) ++n;
    return n;
}

int main(int argc, char** argv)
{
    const char* outdir = "icons";
    int size = DEFAULT_SIZE;
    int* sizes = NULL;
    int ns = 0, cap = 0;
    bool preview = false;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--size") == 0 && i + 1 < argc)        size = atoi(argv[++i]);
        else if (strcmp(argv[i], "--preview") == 0)                preview = true;
        else if (strcmp(argv[i], "--sizes") == 0 && i + 1 < argc) {
            char* list = argv[++i];
            for (char* tok = strtok(list, ","); tok; tok = strtok(NULL, ",")) {
                int s = atoi(tok);
                if (s < 8) s = 8;
                if (s > 256) s = 256;
                if (!push_size(&sizes, &ns, &cap, s)) return 1;
            }
        }
        else if (strcmp(argv[i], "--help") == 0) {
            printf("usage: icon-generator.exe [out-dir] [--size N] [--sizes L] [--preview]\n");
            return 0;
        }
        else outdir = argv[i];
    }
    if (size < 8) size = 8;
    if (size > 256) size = 256;

    bool sizes_given = ns > 0;

    if (ns == 0) {
        /* The usual icon ladder, capped by the master size. */
        static const int ladder[] = { 16, 24, 32, 48, 64 };
        for (int i = 0; i < (int)(sizeof(ladder) / sizeof(ladder[0])); ++i)
            if (ladder[i] <= size) push_size(&sizes, &ns, &cap, ladder[i]);
        if (ns == 0 || size > sizes[ns - 1]) push_size(&sizes, &ns, &cap, size);
    }

    _mkdir(outdir);

    printf("icon-generator: %d icons into %s\n", ICON_COUNT, outdir);

    for (int i = 0; i < ICON_COUNT; ++i) {
        Glyph g; memset(&g, 0, sizeof(g));
        ICONS[i].build(&g, ICONS[i].dir);

        const int* isz = sizes;
        int in = ns;
        if (!sizes_given && ICONS[i].sizes) {
            isz = ICONS[i].sizes;
            in  = size_count(isz);
        }

        char* path = (char*)malloc(strlen(outdir) + strlen(ICONS[i].name) + 6);
        if (!path) { free(sizes); return 1; }
        sprintf(path, "%s\\%s.ico", outdir, ICONS[i].name);
        printf("  %-18s %s", ICONS[i].label, path);
        for (int k = 0; k < in; ++k) printf(" %d", isz[k]);

        if (!write_ico(path, &g, isz, in)) {
            fprintf(stderr, "icon-generator: could not write %s\n", path);
            free(path);
            free(sizes);
            return 1;
        }

        sprintf(path, "%s\\%s.png", outdir, ICONS[i].name);
        if (!write_icon_png(path, &g, isz, in)) {
            fprintf(stderr, "icon-generator: could not write %s\n", path);
            free(path);
            free(sizes);
            return 1;
        }
        printf("  png: %s\n", path);
        free(path);
    }

    free(sizes);
    if (preview) write_sheet(outdir, size);

    return 0;
}
