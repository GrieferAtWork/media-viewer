#include "definc.h"

#include "scale.h"

#include <string.h>
#include <emmintrin.h>     /* SSE2: baseline on every x86-64 target */
#include "config.h"
#include "util.h"

/* --------------------------------------------------------------------------
 * All sampling arithmetic is integer. Destination pixel d of an axis of length D
 * built from a source axis of length S covers the source span [d*S/D, (d+1)*S/D);
 * weights are whole numbers totalling max(D, S), so averages are exact while that
 * product stays under SAMPLING_AREA_LIMIT - beyond it scale_method_for picks
 * nearest. Kernels and blending: doc/scale.md.
 * -------------------------------------------------------------------------- */

/* Largest axis-product for which a cell's exact weights can be summed in 64
 * bits: 255 * (1<<54) is just under LLONG_MAX. */
#define SAMPLING_AREA_LIMIT (1LL << 54)

typedef struct Axis {
    int       first;    /* first source index that contributes */
    int       last;     /* one past the last */
    bool      linear;   /* true: the axis grew and interpolates */
    int       len;      /* destination length this axis is built for */
    long long sum;      /* total weight of one destination cell */
    long long frac;     /* weight of first+1 */
    long long lo, hi;   /* the span, in units of 1/len */
} Axis;

static void axis_of(int d, int S, int D, ScaleKernel kernel, Axis* a)
{
    a->len = D;

    if (kernel == KERNEL_LINEAR && D > S) {
        long long n = (long long)d * S;
        int s0 = (int)(n / D);
        if (s0 >= S) s0 = S - 1;

        a->first  = s0;
        a->last   = s0 + 2;
        a->linear = true;
        a->sum    = D;
        a->frac   = n % D;
        a->lo     = (long long)s0 * D;
        a->hi     = (long long)(s0 + 2) * D;
        return;
    }

    /* Nearest reads the source pixel containing the cell's centre - the point the
     * span's average is weighted around - so the fast paint and the refinement
     * agree on the cell's position. Half units keep the rounding cheap. */
    int first = (kernel == KERNEL_NEAREST)
                ? (int)(((2LL * d + 1) * S) / (2 * D))
                : (int)((long long)d * S / D);
    int last  = (kernel == KERNEL_NEAREST)
                ? first + 1
                : (int)(((long long)(d + 1) * S + D - 1) / D);
    if (first < 0) first = 0;
    if (last > S)  last = S;
    if (last <= first) last = first + 1;

    a->first  = first;
    a->last   = last;
    a->linear = false;
    a->sum    = S;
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
 * the composite row by row is what makes a slow downsample interruptible. */
static pixel_bgra sample_column(const pixel_bgra* src, int sw, int sh, int stride, int dw,
                                int dx, ScaleKernel kernel, const Axis* ay)
{
    dx = clamp_index(dx, dw);

    if (kernel == KERNEL_NEAREST) {
        int sx = clamp_index((int)(((2LL * dx + 1) * sw) / (2 * dw)), sw);
        return src[(size_t)ay->first * (size_t)stride + (size_t)sx];
    }

    Axis ax;
    axis_of(dx, sw, dw, kernel, &ax);

    long long num[4] = { 0, 0, 0, 0 };   /* b, g, r, a */
    long long tot = 0;

    for (int sy = ay->first; sy < ay->last; ++sy) {
        long long wy = axis_weight(ay, sy);
        if (wy <= 0) continue;
        const pixel_bgra* row = src + (size_t)clamp_index(sy, sh) * (size_t)stride;

        for (int sx = ax.first; sx < ax.last; ++sx) {
            long long wx = axis_weight(&ax, sx);
            if (wx <= 0) continue;

            long long w  = wx * wy;
            pixel_bgra px = row[clamp_index(sx, sw)];
            num[0] += w * pixel_bgra_getb(px);
            num[1] += w * pixel_bgra_getg(px);
            num[2] += w * pixel_bgra_getr(px);
            num[3] += w * pixel_bgra_geta(px);
            tot += w;
        }
    }

    if (tot <= 0) {                      /* unreachable; nearest is the fallback */
        int sx = clamp_index((int)(((2LL * dx + 1) * sw) / (2 * dw)), sw);
        return src[(size_t)ay->first * (size_t)stride + (size_t)sx];
    }

    return pixel_bgra_of((int)((num[0] + tot / 2) / tot),
                         (int)((num[1] + tot / 2) / tot),
                         (int)((num[2] + tot / 2) / tot),
                         (int)((num[3] + tot / 2) / tot));
}

static ScaleKernel kernel_of(ScaleMethod method)
{
    return (method == SCALE_LINEAR) ? KERNEL_LINEAR : KERNEL_NEAREST;
}

/* The kernel the config picks for (sw,sh) -> (dw,dh). An unchanged axis is copied
 * pixel for pixel, so a mixed pair uses the kernel of the axis that moves. */
ScaleKernel scale_method_for(const Config* c, ScaleSource source, int sw, int sh, int dw, int dh)
{
    if (dw == sw && dh == sh) return KERNEL_NEAREST;

    /* A cell whose axis product leaves SAMPLING_AREA_LIMIT cannot be summed
     * exactly in 64 bits; nearest, whose weights are all 1, always can. */
    long long lx = dw > sw ? dw : sw;
    long long ly = dh > sh ? dh : sh;
    if (lx * ly > SAMPLING_AREA_LIMIT) return KERNEL_NEAREST;

    ScaleMethod up, down;
    switch (source) {
        case SCALE_VIDEO:     up = c->upscale_video;     down = c->downscale_video;     break;
        case SCALE_ANIMATION: up = c->upscale_animation; down = c->downscale_animation; break;
        default:              up = c->upscale_image;     down = c->downscale_image;     break;
    }

    if (dw > sw && dh > sh) return kernel_of(up);
    if (dw < sw && dh < sh) return kernel_of(down);
    return kernel_of((dw > sw || dh > sh) ? up : down);
}

/* --------------------------------------------------------------------------
 * Media background.
 * -------------------------------------------------------------------------- */

/* The second checkerboard tile: the configured media background shifted by 64
 * levels, away from whichever edge it is closest to, so the pattern always shows. */
static color_bgr partner_colour(color_bgr cl)
{
    pixel_channel v;
    v = color_bgr_getb(cl); cl = color_bgr_withb(cl, v + 64 <= 255 ? v + 64 : v - 64);
    v = color_bgr_getg(cl); cl = color_bgr_withg(cl, v + 64 <= 255 ? v + 64 : v - 64);
    v = color_bgr_getr(cl); cl = color_bgr_withr(cl, v + 64 <= 255 ? v + 64 : v - 64);
    return cl;
}

/* The colour of the checkerboard tile at tile column tx, tile row ty. */
static color_bgr tile_colour(const MediaBg* bg, int tx, int ty)
{
    return ((tx + ty) & 1) ? partner_colour(bg->rgb) : bg->rgb;
}

#ifndef WITHOUT_TESTS
color_bgr test_media_bg_colour(const MediaBg* bg, int screen_x, int screen_y)
{
    if (!bg) return 0;

    if (bg->mode == MEDIA_BG_SOLID || bg->tile <= 0) return bg->rgb;
    return tile_colour(bg, screen_x / bg->tile, screen_y / bg->tile);
}
#endif // !WITHOUT_TESTS

/* --------------------------------------------------------------------------
 * BGRA runs: a run of screen pixels is composited in one pass, nothing painted
 * underneath first. Runs are cut at checkerboard tile edges so each piece has
 * one background colour, and blend eight pixels at a time.
 * -------------------------------------------------------------------------- */

/* Fill `count` BGRA pixels with one pixel. */
void fill_bgra(pixel_bgra* dst, int count, pixel_bgra px)
{
    if (!dst || count <= 0) return;

    __m128i v = _mm_set1_epi32((int)px);
    int i = 0;

    for (; i + 4 <= count; i += 4)
        _mm_storeu_si128((__m128i*)(dst + i), v);

    for (; i < count; ++i)
        dst[i] = px;
}

/* n / 255, exactly, for the 0..65152 range a blend produces: 32897/2^23 is
 * slightly above 1/255 and the product never reaches the next quotient. */
static inline __m128i div255(__m128i n)
{
    return _mm_srli_epi16(_mm_mulhi_epu16(n, _mm_set1_epi16(32897)), 7);
}

/* Each of the four packed pixels' alpha, copied into its four channel lanes. */
static inline __m128i alpha_spread(__m128i p, bool high)
{
    __m128i a = _mm_srli_epi32(p, 24);                    /* A of every pixel, lanes 0,2,4,6 */
    __m128i pair = high ? _mm_unpackhi_epi16(a, a) : _mm_unpacklo_epi16(a, a);
    return _mm_or_si128(pair, _mm_slli_epi64(pair, 32));  /* [A,A,A,A, A,A,A,A] */
}

/* One BGRA pixel over one background colour. */
static void blend_px(pixel_bgra* out, const pixel_bgra* src, color_bgr back)
{
    pixel_bgra src_px = *src;
    int b = pixel_bgra_getb(src_px), g = pixel_bgra_getg(src_px),
        r = pixel_bgra_getr(src_px), a = pixel_bgra_geta(src_px);

    if (a >= 255) {
        *out = pixel_bgra_of(b, g, r, 255);
        return;
    }

    int inv = 255 - a;
    *out = pixel_bgra_of((b * a + color_bgr_getb(back) * inv + 127) / 255,
                         (g * a + color_bgr_getg(back) * inv + 127) / 255,
                         (r * a + color_bgr_getr(back) * inv + 127) / 255,
                         255);
}

static void blend_uniform(pixel_bgra* dst, const pixel_bgra* src, int count,
                          color_bgr back)
{
    const __m128i zero     = _mm_setzero_si128();
    const __m128i all_ff   = _mm_set1_epi8(0xFF);
    const __m128i c255     = _mm_set1_epi16(255);
    const __m128i c127     = _mm_set1_epi16(127);
    const __m128i alpha_l  = _mm_set_epi16(255, 0, 0, 0, 255, 0, 0, 0);  /* lanes 3 and 7 */
    const __m128i back_px  = _mm_set1_epi32((int)back);
    const __m128i back_lo  = _mm_unpacklo_epi8(back_px, zero);   /* pixels 0,1 of a pair */
    const __m128i back_hi  = _mm_unpackhi_epi8(back_px, zero);   /* pixels 2,3 of a pair */

    int i = 0;
    for (; i + 8 <= count; i += 8) {
        pixel_bgra* d = dst + i;
        __m128i p[2];
        p[0] = _mm_loadu_si128((const __m128i*)(src + (size_t)i));
        p[1] = _mm_loadu_si128((const __m128i*)(src + (size_t)i + 4));

        /* Opaque media: blending is the identity, so the run is a copy. The
         * alpha of each pixel is byte 3, 7, 11 or 15 of the pair. */
        if ((_mm_movemask_epi8(_mm_cmpeq_epi8(p[0], all_ff)) & 0x8888) == 0x8888 &&
            (_mm_movemask_epi8(_mm_cmpeq_epi8(p[1], all_ff)) & 0x8888) == 0x8888) {
            _mm_storeu_si128((__m128i*)d, p[0]);
            _mm_storeu_si128((__m128i*)(d + 4), p[1]);
            continue;
        }

        __m128i chan[4], alph[4], outv[4];
        chan[0] = _mm_unpacklo_epi8(p[0], zero);
        chan[1] = _mm_unpackhi_epi8(p[0], zero);
        chan[2] = _mm_unpacklo_epi8(p[1], zero);
        chan[3] = _mm_unpackhi_epi8(p[1], zero);
        alph[0] = alpha_spread(p[0], false);
        alph[1] = alpha_spread(p[0], true);
        alph[2] = alpha_spread(p[1], false);
        alph[3] = alpha_spread(p[1], true);

        for (int k = 0; k < 4; ++k) {
            __m128i back = (k & 1) ? back_hi : back_lo;
            __m128i inv  = _mm_sub_epi16(c255, alph[k]);
            __m128i n    = _mm_add_epi16(_mm_add_epi16(_mm_mullo_epi16(chan[k], alph[k]),
                                                      _mm_mullo_epi16(back, inv)), c127);
            outv[k] = _mm_or_si128(div255(n), alpha_l);
        }

        _mm_storeu_si128((__m128i*)d,        _mm_packus_epi16(outv[0], outv[1]));
        _mm_storeu_si128((__m128i*)(d + 4),  _mm_packus_epi16(outv[2], outv[3]));
    }

    for (; i < count; ++i)
        blend_px(dst + i, src + (size_t)i, back);
}

/* Blend `count` BGRA pixels of `src` onto the buffer at screen (screen_x,
 * screen_y): media and background in one write per pixel. */
static void blend_span(pixel_bgra* dst, const pixel_bgra* src, int count,
                       int screen_x, int screen_y, const MediaBg* bg)
{
    if (!dst || !src || count <= 0 || !bg) return;

    if (bg->mode == MEDIA_BG_SOLID || bg->tile <= 0) {
        blend_uniform(dst, src, count, bg->rgb);
        return;
    }

    int tile = bg->tile;
    int tx = screen_x / tile;
    int ty = screen_y / tile;
    int x = screen_x, i = 0;

    while (i < count) {
        int len = (tx + 1) * tile - x;
        if (len > count - i) len = count - i;

        color_bgr back = tile_colour(bg, tx, ty);
        blend_uniform(dst + i, src + (size_t)i, len, back);

        x += len;
        i += len;
        ++tx;
    }
}

/* One media pixel repeated over `count` destination pixels. */
static inline void write_pixels_bgra(pixel_bgra* dst, int count, pixel_bgra px)
{
    __m128i v = _mm_set1_epi32((int)px);

    if (count == 2) {
        _mm_storel_epi64((__m128i*)dst, v);
        return;
    }

    int i = 0;

    for (; i + 4 <= count; i += 4)
        _mm_storeu_si128((__m128i*)(dst + i), v);

    for (; i < count; ++i)
        dst[i] = px;
}

/* --------------------------------------------------------------------------
 * A destination row of a linear or area resample: the contributing source rows
 * fold into one scratch row, and the row's divisor is shared by every
 * destination pixel, so rounding multiplies by its reciprocal.
 * -------------------------------------------------------------------------- */

/* n / d with fixed divisor d and reciprocal m = 2^54/d. m is rounded down, so the
 * quotient can fall short by one; m == 0 means d is too large for an exact
 * reciprocal. n carries half the divisor, which makes the quotient the rounded
 * average. */
static inline int div_fixed(long long n, long long d, long long m)
{
    if (!m) return (int)(n / d);
    long long q = (n * m) >> 54;
    if ((q + 1) * d <= n) ++q;
    return (int)q;
}

static void composite_row_average(const Image* src, int dw, ScaleKernel kernel,
                                 pixel_bgra*  out, int x0, int x1,
                                 int origin_x, const Axis* ay)
{
    int sw = src->w, sh = src->h;
    const pixel_bgra* px = src->bgra;
    bool opaque = !image_has_alpha(src);
    /* Only a growing axis under KERNEL_LINEAR interpolates between two
     * columns; every other axis averages the columns it overlaps. */
    bool interp = kernel == KERNEL_LINEAR && dw > sw;
    int dx0 = x0 - origin_x, dx1 = x1 - 1 - origin_x;
    if (dx0 < 0) { out -= dx0; dx0 = 0; }   /* columns before the media */
    if (dx1 >= dw) dx1 = dw - 1;                            /* columns past its right edge */
    int count = dx1 - dx0 + 1;
    if (count <= 0) return;

    /* Source columns this stretch of the destination row reads. */
    int c0 = (int)((long long)dx0 * sw / dw);
    int c1 = interp ? (int)((long long)dx1 * sw / dw) + 1
                    : (int)(((long long)(dx1 + 1) * sw + dw - 1) / dw) - 1;
    if (c1 > sw - 1) c1 = sw - 1;
    if (c1 < c0) c1 = c0;
    int span = c1 - c0 + 1;

    /* cell[c][k] is source column c folded over the contributing rows; the extra
     * slot repeats the last column so an interpolated pixel never reads past the
     * end of the row. */
    long long tot = (long long)(interp ? dw : sw) * ay->sum;
    long long recip = tot < (1LL << 46) ? (1LL << 54) / tot : 0;
    long long half = tot / 2;
    int i = 0;

    long long* cell = malloc((size_t)(interp ? span + 1 : span) * 4 * sizeof(long long));
    if (!cell) return;

    if (ay->linear) {
        const pixel_bgra* r0 = px + (size_t)clamp_index(ay->first, sh) * (size_t)sw;
        const pixel_bgra* r1 = px + (size_t)clamp_index(ay->first + 1, sh) * (size_t)sw;
        long long w0 = ay->len - ay->frac, w1 = ay->frac;

        for (int c = 0; c < span; ++c) {
            pixel_bgra a = r0[c0 + c];
            pixel_bgra b = r1[c0 + c];
            long long* v = cell + (size_t)c * 4;
            v[0] = w0 * pixel_bgra_getb(a) + w1 * pixel_bgra_getb(b);
            v[1] = w0 * pixel_bgra_getg(a) + w1 * pixel_bgra_getg(b);
            v[2] = w0 * pixel_bgra_getr(a) + w1 * pixel_bgra_getr(b);
            v[3] = w0 * pixel_bgra_geta(a) + w1 * pixel_bgra_geta(b);
        }
    } else {
        memset(cell, 0, (size_t)span * 4 * sizeof(long long));
        for (int sy = ay->first; sy < ay->last; ++sy) {
            long long wy = axis_weight(ay, sy);
            if (wy <= 0) continue;
            const pixel_bgra* row = px + (size_t)clamp_index(sy, sh) * (size_t)sw;
            for (int c = 0; c < span; ++c) {
                pixel_bgra p   = row[c0 + c];
                long long* v   = cell + (size_t)c * 4;
                v[0] += wy * pixel_bgra_getb(p);
                v[1] += wy * pixel_bgra_getg(p);
                v[2] += wy * pixel_bgra_getr(p);
                v[3] += wy * pixel_bgra_geta(p);
            }
        }
    }

    if (interp) memcpy(cell + (size_t)span * 4, cell + (size_t)(span - 1) * 4,
                       4 * sizeof(long long));

    if (interp) {
        /* The column pair and its interpolation weight walk forward without
         * a division: the pair advances whenever the accumulator wraps. */
        long long first = (long long)dx0 * sw;
        int s  = (int)(first / dw);
        long long frac = first % dw;

        for (i = 0; i < count; ++i) {
            const long long* v = cell + (size_t)(s - c0) * 4;
            const long long* n = v + 4;
            pixel_bgra* o = out + i;

            *o = pixel_bgra_of(div_fixed(dw * v[0] + frac * (n[0] - v[0]) + half, tot, recip),
                   div_fixed(dw * v[1] + frac * (n[1] - v[1]) + half, tot, recip),
                   div_fixed(dw * v[2] + frac * (n[2] - v[2]) + half, tot, recip),
                   opaque ? 255
                          : div_fixed(dw * v[3] + frac * (n[3] - v[3]) + half, tot, recip));

            frac += sw;
            if (frac >= dw) { frac -= dw; ++s; }
        }
    } else {
        /* Each destination pixel averages the source columns its span overlaps. */
        long long lo = (long long)dx0 * sw;
        long long hi = lo + sw;
        int f = (int)(lo / dw);
        int l = (int)((hi + dw - 1) / dw) - 1;

        for (i = 0; i < count; ++i) {
            long long num[4] = { 0, 0, 0, 0 };

            for (int c = f; c <= l; ++c) {
                long long ps = (long long)c * dw;
                long long w = (hi < ps + dw ? hi : ps + dw) - (lo > ps ? lo : ps);
                if (w <= 0) continue;
                const long long* v = cell + (size_t)(c - c0) * 4;
                num[0] += w * v[0];
                num[1] += w * v[1];
                num[2] += w * v[2];
                num[3] += w * v[3];
            }

            pixel_bgra* o = out + i;
            *o = pixel_bgra_of(div_fixed(num[0] + half, tot, recip),
                   div_fixed(num[1] + half, tot, recip),
                   div_fixed(num[2] + half, tot, recip),
                   opaque ? 255 : div_fixed(num[3] + half, tot, recip));

            lo += sw;
            hi += sw;
            while ((long long)(f + 1) * dw <= lo) ++f;
            while ((long long)(l + 1) * dw < hi) ++l;
        }
    }

    free(cell);
}

void scale_composite_row(const Image* src, int dw, int dh, ScaleKernel kernel,
                         pixel_bgra* dst, int dst_w,
                         int origin_x, int origin_y,
                         int y, int x0, int x1, const MediaBg* bg)
{
    if (!image_is_valid(src) || !dst || dw <= 0 || dh <= 0) return;
    if (x1 <= x0) return;

    pixel_bgra* out = dst + (size_t)y * (size_t)dst_w + (size_t)x0;
    int sw = src->w;

    Axis ay;
    axis_of(clamp_index(y - origin_y, dh), src->h, dh, kernel, &ay);

    if (kernel == KERNEL_NEAREST) {
        const pixel_bgra* srow = src->bgra + (size_t)ay.first * (size_t)sw;
        int count = x1 - x0;

        /* One-to-one: the row is the source row. */
        if (dw == sw) {
            memcpy(out, srow + (size_t)(x0 - origin_x), (size_t)count * sizeof(pixel_bgra));
            if (!image_has_alpha(src)) return;
            blend_span(out, out, count, x0, y, bg);
            return;
        }

        /* Columns mapping to the same source pixel form a run. The accumulator
         * counts half cells (2*column*S over 2*D); `cur` is the cell column `i`
         * sits in and `rem` how far into it it is. A column moves by `step`, so
         * `cur` is found by carrying `rem` across the `den` boundary - only the
         * first column of the row is divided. Four consecutive columns take four
         * neighbouring source pixels exactly when each of the four carries once
         * (`rem + k*step >= (k+1)*den` for k=1,2,3): that is `rem >= 3*(den-step)`
         * and `rem + 3*step < 4*den`. Rows carrying alpha are blended against the
         * background afterwards. */
        const long long step = 2LL * sw;
        const long long den  = 2LL * dw;
        long long acc = (2LL * (x0 - origin_x) + 1) * sw;   /* half-cell of column x0 */
        int cur = (int)(acc / den);
        long long rem = acc - (long long)cur * den;
        int i = 0;
        bool opaque = !image_has_alpha(src);
        const __m128i all_ff = _mm_set1_epi8((char)0xFF);

        if (step < den) {
            /* The media is narrower than its destination span: columns share
             * source pixels in runs. */
            while (i < count) {
                if (i + 4 <= count &&
                    rem >= 3 * (den - step) && rem + 3 * step < 4 * den) {
                    __m128i p = _mm_loadu_si128((const __m128i*)(srow + (size_t)cur));
                    _mm_storeu_si128((__m128i*)(out + i), p);
                    if (!opaque &&
                        (_mm_movemask_epi8(_mm_cmpeq_epi8(p, all_ff)) & 0x8888) != 0x8888)
                        opaque = false;
                    i += 4;
                    cur += 3;
                    rem += 3 * (step - den) + step;   /* state of column i + 4 */
                    if (rem >= den) { rem -= den; ++cur; }
                    continue;
                }

                pixel_bgra p = srow[(size_t)cur];
                int run = 1;
                while (i + run < count) {
                    rem += step;
                    if (rem >= den) { rem -= den; ++cur; break; }
                    ++run;
                }

                write_pixels_bgra(out + i, run, p);
                if (pixel_bgra_geta(p) < 255) opaque = false;
                i += run;
            }
        } else {
            /* Every column lands on a different source pixel: each one crosses at
             * least one cell boundary, so `cur` grows by `jump` plus the carry. */
            const long long jump  = step / den;
            const long long carry = step - jump * den;

            for (; i < count; ++i) {
                pixel_bgra p = srow[(size_t)cur];
                out[i] = p;
                if (pixel_bgra_geta(p) < 255) opaque = false;

                rem += carry;
                if (rem >= den) { rem -= den; ++cur; }
                cur += (int)jump;
            }
        }

        if (!opaque) blend_span(out, out, count, x0, y, bg);
        return;
    }

    composite_row_average(src, dw, kernel, out, x0, x1, origin_x, &ay);
    if (!image_has_alpha(src)) return;
    blend_span(out, out, x1 - x0, x0, y, bg);
}

void scale_composite(const Image* src, int dw, int dh, ScaleKernel kernel,
                     pixel_bgra* dst, int dst_w,
                     int origin_x, int origin_y,
                     int x0, int y0, int x1, int y1,
                     const MediaBg* bg)
{
    if (!image_is_valid(src) || !dst || dw <= 0 || dh <= 0) return;
    if (x1 <= x0 || y1 <= y0) return;

    for (int y = y0; y < y1; ++y)
        scale_composite_row(src, dw, dh, kernel, dst, dst_w,
                            origin_x, origin_y, y, x0, x1, bg);
}

/* --------------------------------------------------------------------------
 * Cached destination cells: the grid covers the cells on screen, so its size
 * follows the visible rect, not the displayed image. The `exact` flag marks every
 * value already computed.
 * -------------------------------------------------------------------------- */

static bool grid_covers(const CellGrid* g, int dy, int x0, int x1)
{
    return g && g->cells && g->exact &&
           dy >= g->y0 && dy < g->y0 + g->grid_h &&
           x0 >= g->x0 && x1 <= g->x0 + g->grid_w && x1 > x0;
}

static pixel_bgra* grid_cell(CellGrid* g, int dy, int x)
{
    return g->cells + (size_t)(dy - g->y0) * (size_t)g->grid_w +
           (size_t)(x - g->x0);
}

static unsigned char* grid_flag(CellGrid* g, int dy, int x)
{
    return g->exact + (size_t)(dy - g->y0) * (size_t)g->grid_w + (size_t)(x - g->x0);
}

void scale_grid_nearest_bits(const pixel_bgra* src, int sw, int sh, int stride,
                             int dw, int dh, CellGrid* g, int dy, int x0, int x1)
{
    if (!src || sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) return;
    if (!grid_covers(g, dy, x0, x1)) return;

    int sy = clamp_index((int)(((2LL * dy + 1) * sh) / (2 * dh)), sh);
    const pixel_bgra* srow = src + (size_t)sy * (size_t)stride;

    pixel_bgra* out = grid_cell(g, dy, x0);
    unsigned char* done = grid_flag(g, dy, x0);

    /* The source index runs forward with an accumulator: every column crosses
     * `jump` whole cells plus a carry, so the carry check replaces the division
     * and the wrap. The half-cell numerator rounds to the pixel at the cell
     * centre. */
    const long long step  = 2LL * sw;
    const long long den   = 2LL * dw;
    const long long jump  = step / den;
    const long long carry = step - jump * den;
    long long first = (2LL * x0 + 1) * sw;
    int sx = (int)(first / den);
    long long rem = first - (long long)sx * den;

    for (int x = x0; x < x1; ++x, ++out, ++done) {
        if (!*done)
            *out = srow[sx];

        rem += carry;
        if (rem >= den) { rem -= den; ++sx; }
        sx += (int)jump;
    }
}

void scale_grid_nearest(const Image* src, int dw, int dh, CellGrid* g,
                        int dy, int x0, int x1)
{
    if (!image_is_valid(src) || dw <= 0 || dh <= 0) return;
    scale_grid_nearest_bits(src->bgra, src->w, src->h, src->w, dw, dh, g, dy, x0, x1);
}

int scale_grid_exact_bits(const pixel_bgra* src, int sw, int sh, int stride,
                          int dw, int dh, CellGrid* g, int dy, int x0, int x1)
{
    if (!src || sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) return 0;
    if (!grid_covers(g, dy, x0, x1)) return 0;

    Axis ay;
    axis_of(dy, sh, dh, KERNEL_LINEAR, &ay);

    pixel_bgra* out = grid_cell(g, dy, x0);
    unsigned char* done = grid_flag(g, dy, x0);
    int sampled = 0;

    for (int x = x0; x < x1; ++x, ++out, ++done) {
        if (*done) continue;

        *out = sample_column(src, sw, sh, stride, dw, x, KERNEL_LINEAR, &ay);
        *done = 1;
        ++sampled;
    }
    return sampled;
}

int scale_grid_exact(const Image* src, int dw, int dh, CellGrid* g,
                     int dy, int x0, int x1)
{
    if (!image_is_valid(src) || dw <= 0 || dh <= 0) return 0;
    return scale_grid_exact_bits(src->bgra, src->w, src->h, src->w, dw, dh, g, dy, x0, x1);
}

/* Blends a run of cached cells onto the buffer at (screen_x, screen_y), against
 * the media background. `dst` is the whole buffer, `dst_w` its width. */
void scale_blend_cells(const pixel_bgra* cells, int count,
                       pixel_bgra* dst, int dst_w,
                       int screen_x, int screen_y, const MediaBg* bg)
{
    if (!cells || !dst || count <= 0 || dst_w <= 0) return;

    blend_span(dst + (size_t)screen_y * (size_t)dst_w + (size_t)screen_x,
               cells, count, screen_x, screen_y, bg);
}

/* The same run blended into a buffer that holds one row: `row` is where the
 * cells go, `screen_x`/`screen_y` are where that row sits on screen, which is
 * what decides the checker tiles it is blended against. */
void scale_blend_cells_row(const pixel_bgra* cells, int count, pixel_bgra* row,
                           int screen_x, int screen_y, const MediaBg* bg)
{
    if (!cells || !row || count <= 0) return;
    blend_span(row, cells, count, screen_x, screen_y, bg);
}

#ifndef WITHOUT_TESTS
static pixel_bgra test_sample_px(const pixel_bgra* src, int sw, int sh, int dw, int dh,
                                 int dx, int dy, ScaleKernel kernel)
{
    Axis ay;
    axis_of(clamp_index(dy, dh), sh, dh, kernel, &ay);
    return sample_column(src, sw, sh, sw, dw, dx, kernel, &ay);
}

static bool test_run_kernel(const pixel_bgra* src, int sw, int sh,
                            pixel_bgra* dst, int dw, int dh, ScaleKernel kernel)
{
    if (!src || !dst || sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) return false;

    for (int y = 0; y < dh; ++y) {
        for (int x = 0; x < dw; ++x) {
            pixel_bgra px = test_sample_px(src, sw, sh, dw, dh, x, y, kernel);
            dst[(size_t)y * (size_t)dw + (size_t)x] = px;
        }
    }
    return true;
}

bool test_scale_nearest(const pixel_bgra* src, int sw, int sh,
                        pixel_bgra* dst, int dw, int dh)
{
    return test_run_kernel(src, sw, sh, dst, dw, dh, KERNEL_NEAREST);
}

bool test_scale_linear(const pixel_bgra* src, int sw, int sh,
                       pixel_bgra* dst, int dw, int dh)
{
    return test_run_kernel(src, sw, sh, dst, dw, dh, KERNEL_LINEAR);
}

bool test_scale_area(const pixel_bgra* src, int sw, int sh,
                     pixel_bgra* dst, int dw, int dh)
{
    return test_run_kernel(src, sw, sh, dst, dw, dh, KERNEL_AREA);
}
#endif // !WITHOUT_TESTS
