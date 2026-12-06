#include "definc.h"
//

#include "scale.h"

#include <string.h>
#include "config.h"
#include "util.h"

/* --------------------------------------------------------------------------
   All sampling arithmetic is integer. A destination pixel d of an axis of
   length D built from a source axis of length S covers the source span
   [d*S/D, (d+1)*S/D). The weights are either the linear-interpolation weights
   of the two source pixels either side of d*S/D (axis growing, linear kernel)
   or the overlap of that span with each source pixel (everything else). Either
   way the weights are whole numbers with an exact total, so the average never
   needs a floating point. Per axis the weights add up to the larger of the
    destination and the source length, so a cell's weighted sum stays inside 64
    bits while that product stays below SAMPLING_AREA_LIMIT; beyond it,
    scale_method_for picks nearest, whose weights are all 1.
   -------------------------------------------------------------------------- */

/* Largest axis-product for which a cell's exact weights can be summed in 64
   bits: 255 * (1<<54) is just under LLONG_MAX. */
#define SAMPLING_AREA_LIMIT (1LL << 54)

typedef struct Axis {
    int       first;    /* first source index that contributes           */
    int       last;     /* one past the last                             */
    int       linear;   /* 1: the axis grew and interpolates             */
    int       len;      /* destination length this axis is built for     */
    long long frac;     /* weight of first+1                            */
    long long lo, hi;   /* the span, in units of 1/len                  */
} Axis;

static void axis_of(int d, int S, int D, int kernel, Axis* a)
{
    a->len = D;

    if (kernel == KERNEL_LINEAR && D > S) {
        long long n = (long long)d * S;
        int s0 = (int)(n / D);
        if (s0 >= S) s0 = S - 1;

        a->first  = s0;
        a->last   = s0 + 2;
        a->linear = 1;
        a->frac   = n % D;
        a->lo     = (long long)s0 * D;
        a->hi     = (long long)(s0 + 2) * D;
        return;
    }

    int first = (int)((long long)d * S / D);
    int last  = (int)(((long long)(d + 1) * S + D - 1) / D);
    if (first < 0) first = 0;
    if (last > S)  last = S;
    if (last <= first) last = first + 1;

    a->first  = first;
    a->last   = last;
    a->linear = 0;
    a->frac   = 0;
    a->lo     = (long long)d * S;
    a->hi     = (long long)(d + 1) * S;
}

static long long axis_weight(const Axis* a, int s)
{
    if (a->linear) return (s == a->first) ? (a->len - a->frac) : a->frac;

    long long ps  = (long long)s * a->len;
    long long ps1 = (long long)(s + 1) * a->len;
    long long hi  = a->hi < ps1 ? a->hi : ps1;
    long long lo  = a->lo > ps  ? a->lo : ps;
    return hi > lo ? hi - lo : 0;
}

static int clamp_index(int s, int S)
{
    if (s < 0) return 0;
    if (s >= S) return S - 1;
    return s;
}

/* One destination pixel of a row whose source axis is already known. Walking
   the composite row by row is what makes a slow downsample interruptible. */
static void sample_column(const unsigned char* src, int sw, int sh, int dw,
                          int dx, int kernel, const Axis* ay,
                          int* r, int* g, int* b, int* a)
{
    dx = clamp_index(dx, dw);

    if (kernel == KERNEL_NEAREST) {
        int sx = clamp_index((int)((long long)dx * sw / dw), sw);
        const unsigned char* p = src + ((size_t)ay->first * (size_t)sw + (size_t)sx) * 4;
        *r = p[0]; *g = p[1]; *b = p[2]; *a = p[3];
        return;
    }

    Axis ax;
    axis_of(dx, sw, dw, kernel, &ax);

    long long num[4] = { 0, 0, 0, 0 };
    long long tot = 0;

    for (int sy = ay->first; sy < ay->last; ++sy) {
        long long wy = axis_weight(ay, sy);
        if (wy <= 0) continue;
        const unsigned char* row = src + (size_t)clamp_index(sy, sh) * (size_t)sw * 4;

        for (int sx = ax.first; sx < ax.last; ++sx) {
            long long wx = axis_weight(&ax, sx);
            if (wx <= 0) continue;

            long long w = wx * wy;
            const unsigned char* p = row + (size_t)clamp_index(sx, sw) * 4;
            num[0] += w * p[0];
            num[1] += w * p[1];
            num[2] += w * p[2];
            num[3] += w * p[3];
            tot += w;
        }
    }

    if (tot <= 0) {                      /* unreachable; nearest is the fallback */
        int sx = clamp_index((int)((long long)dx * sw / dw), sw);
        const unsigned char* p = src + ((size_t)ay->first * (size_t)sw + (size_t)sx) * 4;
        *r = p[0]; *g = p[1]; *b = p[2]; *a = p[3];
        return;
    }

    *r = (int)((num[0] + tot / 2) / tot);
    *g = (int)((num[1] + tot / 2) / tot);
    *b = (int)((num[2] + tot / 2) / tot);
    *a = (int)((num[3] + tot / 2) / tot);
}

static void sample_px(const unsigned char* src, int sw, int sh, int dw, int dh,
                      int dx, int dy, int kernel,
                      int* r, int* g, int* b, int* a)
{
    Axis ay;
    axis_of(clamp_index(dy, dh), sh, dh, kernel, &ay);
    sample_column(src, sw, sh, dw, dx, kernel, &ay, r, g, b, a);
}

static int run_kernel(const unsigned char* src, int sw, int sh,
                      unsigned char* dst, int dw, int dh, int kernel)
{
    if (!src || !dst || sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) return 0;

    for (int y = 0; y < dh; ++y) {
        for (int x = 0; x < dw; ++x) {
            int r, g, b, a;
            sample_px(src, sw, sh, dw, dh, x, y, kernel, &r, &g, &b, &a);
            size_t i = ((size_t)y * (size_t)dw + (size_t)x) * 4;
            dst[i]     = (unsigned char)r;
            dst[i + 1] = (unsigned char)g;
            dst[i + 2] = (unsigned char)b;
            dst[i + 3] = (unsigned char)a;
        }
    }
    return 1;
}

int scale_nearest(const unsigned char* src, int sw, int sh,
                  unsigned char* dst, int dw, int dh)
{
    return run_kernel(src, sw, sh, dst, dw, dh, KERNEL_NEAREST);
}

int scale_linear(const unsigned char* src, int sw, int sh,
                 unsigned char* dst, int dw, int dh)
{
    return run_kernel(src, sw, sh, dst, dw, dh, KERNEL_LINEAR);
}

int scale_area(const unsigned char* src, int sw, int sh,
               unsigned char* dst, int dw, int dh)
{
    return run_kernel(src, sw, sh, dst, dw, dh, KERNEL_AREA);
}

static int kernel_of(int method)
{
    return (method == SCALE_LINEAR) ? KERNEL_LINEAR : KERNEL_NEAREST;
}

/* Which kernel the config picks for going from (sw,sh) to (dw,dh). An axis
   that does not change is copied pixel for pixel, so a mixed pair uses the
   kernel of the axis that does move. The answer is a ScaleKernel. */
int scale_method_for(const Config* c, int is_video, int sw, int sh, int dw, int dh)
{
    if (dw == sw && dh == sh) return KERNEL_NEAREST;

    /* A cell whose axis product leaves SAMPLING_AREA_LIMIT cannot be summed
       exactly in 64 bits; nearest, whose weights are all 1, always can. */
    long long lx = dw > sw ? dw : sw;
    long long ly = dh > sh ? dh : sh;
    if (lx * ly > SAMPLING_AREA_LIMIT) return KERNEL_NEAREST;

    int up, down;
    if (is_video) { up = c->upscale_video;   down = c->downscale_video; }
    else          { up = c->upscale_image;   down = c->downscale_image; }

    if (dw > sw && dh > sh) return kernel_of(up);
    if (dw < sw && dh < sh) return kernel_of(down);
    return kernel_of((dw > sw || dh > sh) ? up : down);
}

/* --------------------------------------------------------------------------
   Media background.
   -------------------------------------------------------------------------- */

/* The second checkerboard tile: the configured media background shifted by 64
   levels, away from whichever edge it is closest to, so the pattern is always
   visible - even when the media background equals the display background. */
static void partner_colour(const unsigned char rgb[3], unsigned char out[3])
{
    for (int i = 0; i < 3; ++i) {
        int v = rgb[i];
        out[i] = (unsigned char)(v + 64 <= 255 ? v + 64 : v - 64);
    }
}

void media_bg_colour(const MediaBg* bg, int screen_x, int screen_y,
                     unsigned char* out)
{
    if (!bg || !out) return;

    if (bg->mode == MEDIA_BG_SOLID || bg->tile <= 0) {
        out[0] = bg->rgb[0]; out[1] = bg->rgb[1]; out[2] = bg->rgb[2];
        return;
    }

    unsigned char alt[3];
    partner_colour(bg->rgb, alt);

    int tx = screen_x / bg->tile;
    int ty = screen_y / bg->tile;
    const unsigned char* c = ((tx + ty) & 1) ? alt : bg->rgb;
    out[0] = c[0]; out[1] = c[1]; out[2] = c[2];
}

void scale_composite_row(const Image* src, int dw, int dh, int kernel,
                         unsigned char* dst, int dst_w,
                         int origin_x, int origin_y,
                         int y, int x0, int x1, const MediaBg* bg)
{
    if (!image_is_valid(src) || !dst || dw <= 0 || dh <= 0) return;
    if (x1 <= x0) return;

    unsigned char* out = dst + ((size_t)y * (size_t)dst_w + (size_t)x0) * 4;

    Axis ay;
    axis_of(clamp_index(y - origin_y, dh), src->h, dh, kernel, &ay);

    for (int sx = x0; sx < x1; ++sx, out += 4) {
        int r, g, b, a;
        sample_column(src->rgba, src->w, src->h, dw, sx - origin_x, kernel,
                      &ay, &r, &g, &b, &a);

        if (a >= 255) {
            out[0] = (unsigned char)b;      /* BGRA */
            out[1] = (unsigned char)g;
            out[2] = (unsigned char)r;
            out[3] = 255;
            continue;
        }

        unsigned char back[3];              /* RGB */
        media_bg_colour(bg, sx, y, back);
        int inv = 255 - a;
        out[0] = (unsigned char)((b * a + back[2] * inv + 127) / 255);
        out[1] = (unsigned char)((g * a + back[1] * inv + 127) / 255);
        out[2] = (unsigned char)((r * a + back[0] * inv + 127) / 255);
        out[3] = 255;
    }
}

void scale_composite(const Image* src, int dw, int dh, int kernel,
                     unsigned char* stage, int stage_w,
                     int origin_x, int origin_y,
                     int x0, int y0, int x1, int y1,
                     const MediaBg* bg)
{
    if (!image_is_valid(src) || !stage || dw <= 0 || dh <= 0) return;
    if (x1 <= x0 || y1 <= y0) return;

    for (int y = y0; y < y1; ++y)
        scale_composite_row(src, dw, dh, kernel, stage, stage_w,
                            origin_x, origin_y, y, x0, x1, bg);
}

/* --------------------------------------------------------------------------
   Cached destination cells.

   The grid covers the destination cells that are on screen, so its size follows
   the visible rect instead of the displayed image. A cell is sampled once: the
   `exact` flag keeps every value already computed, and cells that scrolled off
   screen are simply not part of the grid.
   -------------------------------------------------------------------------- */

static int grid_covers(const CellGrid* g, int dy, int x0, int x1)
{
    return g && g->cells && g->exact &&
           dy >= g->y0 && dy < g->y0 + g->grid_h &&
           x0 >= g->x0 && x1 <= g->x0 + g->grid_w && x1 > x0;
}

static unsigned char* grid_cell(CellGrid* g, int dy, int x)
{
    return g->cells + ((size_t)(dy - g->y0) * (size_t)g->grid_w +
                       (size_t)(x - g->x0)) * 4;
}

static unsigned char* grid_flag(CellGrid* g, int dy, int x)
{
    return g->exact + (size_t)(dy - g->y0) * (size_t)g->grid_w + (size_t)(x - g->x0);
}

void scale_grid_nearest(const Image* src, int dw, int dh, CellGrid* g,
                        int dy, int x0, int x1)
{
    if (!image_is_valid(src) || dw <= 0 || dh <= 0) return;
    if (!grid_covers(g, dy, x0, x1)) return;

    int sy = clamp_index((int)((long long)dy * src->h / dh), src->h);
    const unsigned char* srow = src->rgba + (size_t)sy * (size_t)src->w * 4;

    unsigned char* out = grid_cell(g, dy, x0);
    unsigned char* done = grid_flag(g, dy, x0);

    for (int x = x0; x < x1; ++x, out += 4, ++done) {
        if (*done) continue;
        int sx = clamp_index((int)((long long)x * src->w / dw), src->w);
        const unsigned char* p = srow + (size_t)sx * 4;
        out[0] = p[2]; out[1] = p[1]; out[2] = p[0]; out[3] = p[3];   /* BGRA */
    }
}

int scale_grid_exact(const Image* src, int dw, int dh, CellGrid* g,
                     int dy, int x0, int x1)
{
    if (!image_is_valid(src) || dw <= 0 || dh <= 0) return 0;
    if (!grid_covers(g, dy, x0, x1)) return 0;

    Axis ay;
    axis_of(dy, src->h, dh, KERNEL_LINEAR, &ay);

    unsigned char* out = grid_cell(g, dy, x0);
    unsigned char* done = grid_flag(g, dy, x0);
    int sampled = 0;

    for (int x = x0; x < x1; ++x, out += 4, ++done) {
        if (*done) continue;

        int r, gr, b, a;
        sample_column(src->rgba, src->w, src->h, dw, x, KERNEL_LINEAR,
                      &ay, &r, &gr, &b, &a);

        out[0] = (unsigned char)b;      /* BGRA */
        out[1] = (unsigned char)gr;
        out[2] = (unsigned char)r;
        out[3] = (unsigned char)a;
        *done = 1;
        ++sampled;
    }
    return sampled;
}

/* Blends a run of cached cells onto the buffer at (screen_x, screen_y). */
void scale_blend_cells(const unsigned char* cells, int count,
                       unsigned char* dst, int dst_w,
                       int screen_x, int screen_y, const MediaBg* bg)
{
    if (!cells || !dst || count <= 0 || dst_w <= 0) return;

    unsigned char* out = dst + ((size_t)screen_y * (size_t)dst_w + (size_t)screen_x) * 4;

    for (int i = 0; i < count; ++i, cells += 4, out += 4) {
        int b = cells[0], g = cells[1], r = cells[2], a = cells[3];

        if (a >= 255) {
            out[0] = (unsigned char)b;
            out[1] = (unsigned char)g;
            out[2] = (unsigned char)r;
            out[3] = 255;
            continue;
        }

        unsigned char back[3];          /* RGB */
        media_bg_colour(bg, screen_x + i, screen_y, back);
        int inv = 255 - a;
        out[0] = (unsigned char)((b * a + back[2] * inv + 127) / 255);
        out[1] = (unsigned char)((g * a + back[1] * inv + 127) / 255);
        out[2] = (unsigned char)((r * a + back[0] * inv + 127) / 255);
        out[3] = 255;
    }
}
