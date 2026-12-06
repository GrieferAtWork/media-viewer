#include "definc.h"
//

#include "scale.h"

#include <string.h>
#include <emmintrin.h>     /* SSE2: baseline on every x86-64 target */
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
    bool      linear;   /* true: the axis grew and interpolates          */
    int       len;      /* destination length this axis is built for     */
    long long sum;      /* total weight of one destination cell          */
    long long frac;     /* weight of first+1                            */
    long long lo, hi;   /* the span, in units of 1/len                  */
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

    /* Nearest reads the source pixel that contains the cell's centre - the point
       the average of the span is weighted around - so the fast paint and the
       exact refinement agree on where the cell sits. Half units keep the
       rounding as cheap as the truncation it replaces. `lo`/`hi` describe the
       span; nearest never weights it. */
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
   the composite row by row is what makes a slow downsample interruptible. */
static void sample_column(const unsigned char* src, int sw, int sh, int dw,
                          int dx, ScaleKernel kernel, const Axis* ay,
                          int* r, int* g, int* b, int* a)
{
    dx = clamp_index(dx, dw);

    if (kernel == KERNEL_NEAREST) {
        int sx = clamp_index((int)(((2LL * dx + 1) * sw) / (2 * dw)), sw);
        const unsigned char* p = src + ((size_t)ay->first * (size_t)sw + (size_t)sx) * 4;
        *b = p[0]; *g = p[1]; *r = p[2]; *a = p[3];
        return;
    }

    Axis ax;
    axis_of(dx, sw, dw, kernel, &ax);

    long long num[4] = { 0, 0, 0, 0 };   /* b, g, r, a */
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
        int sx = clamp_index((int)(((2LL * dx + 1) * sw) / (2 * dw)), sw);
        const unsigned char* p = src + ((size_t)ay->first * (size_t)sw + (size_t)sx) * 4;
        *b = p[0]; *g = p[1]; *r = p[2]; *a = p[3];
        return;
    }

    *b = (int)((num[0] + tot / 2) / tot);
    *g = (int)((num[1] + tot / 2) / tot);
    *r = (int)((num[2] + tot / 2) / tot);
    *a = (int)((num[3] + tot / 2) / tot);
}

static ScaleKernel kernel_of(ScaleMethod method)
{
    return (method == SCALE_LINEAR) ? KERNEL_LINEAR : KERNEL_NEAREST;
}

/* Which kernel the config picks for going from (sw,sh) to (dw,dh). An axis
   that does not change is copied pixel for pixel, so a mixed pair uses the
   kernel of the axis that does move. The answer is a ScaleKernel. */
ScaleKernel scale_method_for(const Config* c, ScaleSource source, int sw, int sh, int dw, int dh)
{
    if (dw == sw && dh == sh) return KERNEL_NEAREST;

    /* A cell whose axis product leaves SAMPLING_AREA_LIMIT cannot be summed
       exactly in 64 bits; nearest, whose weights are all 1, always can. */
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

/* The colour of the checkerboard tile at tile column tx, tile row ty. */
static void tile_colour(const MediaBg* bg, int tx, int ty, unsigned char* out)
{
    unsigned char alt[3];
    partner_colour(bg->rgb, alt);
    const unsigned char* c = ((tx + ty) & 1) ? alt : bg->rgb;
    out[0] = c[0]; out[1] = c[1]; out[2] = c[2];
}

void media_bg_colour(const MediaBg* bg, int screen_x, int screen_y,
                     unsigned char* out)
{
    if (!bg || !out) return;

    if (bg->mode == MEDIA_BG_SOLID || bg->tile <= 0) {
        out[0] = bg->rgb[0]; out[1] = bg->rgb[1]; out[2] = bg->rgb[2];
        return;
    }

    tile_colour(bg, screen_x / bg->tile, screen_y / bg->tile, out);
}

/* --------------------------------------------------------------------------
   BGRA runs.

   A run of screen pixels is composited in one pass: the media pixel and the
   background are combined where the run lands, nothing is painted underneath
   first. Runs are cut at checkerboard tile edges so every pixel of a piece
   shares one background colour, and each piece blends eight pixels at a time.
   -------------------------------------------------------------------------- */

/* Fill `count` BGRA pixels with one colour. */
void fill_bgra(unsigned char* dst, int count,
               unsigned char r, unsigned char g, unsigned char b, unsigned char a)
{
    if (!dst || count <= 0) return;

    unsigned int px = (unsigned int)b | ((unsigned int)g << 8) |
                      ((unsigned int)r << 16) | ((unsigned int)a << 24);
    __m128i v = _mm_set1_epi32((int)px);
    size_t bytes = (size_t)count * 4;
    size_t i = 0;

    for (; i + 16 <= bytes; i += 16)
        _mm_storeu_si128((__m128i*)(dst + i), v);

    for (; i < bytes; i += 4)
        memcpy(dst + i, &px, 4);
}

/* n / 255, exactly, for the 0..65152 range a blend produces: 32897/2^23 is
   slightly above 1/255 and the product never reaches the next quotient. */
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
static void blend_px(unsigned char* out, const unsigned char* src,
                     unsigned char rb, unsigned char gb, unsigned char bb)
{
    int b = src[0], g = src[1], r = src[2], a = src[3];

    if (a >= 255) {
        out[0] = (unsigned char)b; out[1] = (unsigned char)g;
        out[2] = (unsigned char)r; out[3] = 255;
        return;
    }

    int inv = 255 - a;
    out[0] = (unsigned char)((b * a + bb * inv + 127) / 255);
    out[1] = (unsigned char)((g * a + gb * inv + 127) / 255);
    out[2] = (unsigned char)((r * a + rb * inv + 127) / 255);
    out[3] = 255;
}

static void blend_uniform(unsigned char* dst, const unsigned char* src, int count,
                          unsigned char rb, unsigned char gb, unsigned char bb)
{
    const __m128i zero     = _mm_setzero_si128();
    const __m128i all_ff   = _mm_set1_epi8(0xFF);
    const __m128i c255     = _mm_set1_epi16(255);
    const __m128i c127     = _mm_set1_epi16(127);
    const __m128i alpha_l  = _mm_set_epi16(255, 0, 0, 0, 255, 0, 0, 0);  /* lanes 3 and 7 */
    const __m128i back_px  = _mm_set1_epi32((int)((unsigned)bb | ((unsigned)gb << 8) |
                                                  ((unsigned)rb << 16)));
    const __m128i back_lo  = _mm_unpacklo_epi8(back_px, zero);   /* pixels 0,1 of a pair */
    const __m128i back_hi  = _mm_unpackhi_epi8(back_px, zero);   /* pixels 2,3 of a pair */

    int i = 0;
    for (; i + 8 <= count; i += 8) {
        unsigned char* d = dst + (size_t)i * 4;
        __m128i p[2];
        p[0] = _mm_loadu_si128((const __m128i*)(src + (size_t)i * 4));
        p[1] = _mm_loadu_si128((const __m128i*)(src + (size_t)i * 4 + 16));

        /* Opaque media: blending is the identity, so the run is a copy. The
           alpha of each pixel is byte 3, 7, 11 or 15 of the pair. */
        if ((_mm_movemask_epi8(_mm_cmpeq_epi8(p[0], all_ff)) & 0x8888) == 0x8888 &&
            (_mm_movemask_epi8(_mm_cmpeq_epi8(p[1], all_ff)) & 0x8888) == 0x8888) {
            _mm_storeu_si128((__m128i*)d, p[0]);
            _mm_storeu_si128((__m128i*)(d + 16), p[1]);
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

        _mm_storeu_si128((__m128i*)d,      _mm_packus_epi16(outv[0], outv[1]));
        _mm_storeu_si128((__m128i*)(d + 16), _mm_packus_epi16(outv[2], outv[3]));
    }

    for (; i < count; ++i)
        blend_px(dst + (size_t)i * 4, src + (size_t)i * 4, rb, gb, bb);
}

/* Blend `count` BGRA pixels of `src` onto the buffer at screen (screen_x,
   screen_y): media and background in one write per pixel. */
static void blend_span(unsigned char* dst, const unsigned char* src, int count,
                       int screen_x, int screen_y, const MediaBg* bg)
{
    if (!dst || !src || count <= 0 || !bg) return;

    if (bg->mode == MEDIA_BG_SOLID || bg->tile <= 0) {
        blend_uniform(dst, src, count, bg->rgb[0], bg->rgb[1], bg->rgb[2]);
        return;
    }

    int tile = bg->tile;
    int tx = screen_x / tile;
    int ty = screen_y / tile;
    int x = screen_x, i = 0;

    while (i < count) {
        int len = (tx + 1) * tile - x;
        if (len > count - i) len = count - i;

        unsigned char back[3];
        tile_colour(bg, tx, ty, back);
        blend_uniform(dst + (size_t)i * 4, src + (size_t)i * 4, len,
                     back[0], back[1], back[2]);

        x += len;
        i += len;
        ++tx;
    }
}

/* One media pixel repeated over `count` destination pixels. */
static inline void write_pixels_bgra(unsigned char* dst, int count,
                                     const unsigned char* src)
{
    unsigned int px;
    memcpy(&px, src, 4);

    if (count == 1) {
        memcpy(dst, &px, 4);
        return;
    }

    __m128i v = _mm_set1_epi32((int)px);

    if (count == 2) {
        _mm_storel_epi64((__m128i*)dst, v);
        return;
    }

    size_t bytes = (size_t)count * 4;
    size_t i = 0;

    for (; i + 16 <= bytes; i += 16)
        _mm_storeu_si128((__m128i*)(dst + i), v);

    for (; i < bytes; i += 4)
        memcpy(dst + i, &px, 4);
}

/* --------------------------------------------------------------------------
   A destination row of a linear or area resample.

   The contributing source rows are folded into one scratch row, so every
   destination pixel of the row weights each source pixel once. The row's
   divisor is the same for every destination pixel, so rounding uses its
   reciprocal instead of a division.
   -------------------------------------------------------------------------- */

/* n / d for a fixed divisor d whose reciprocal is m = 2^54/d. m is rounded
   down, so the quotient can fall short by one; m == 0 marks a divisor too
   large for the reciprocal to stay exact. n already carries half the divisor,
   which is what makes the quotient the rounded average. */
static inline int div_fixed(long long n, long long d, long long m)
{
    if (!m) return (int)(n / d);
    long long q = (n * m) >> 54;
    if ((q + 1) * d <= n) ++q;
    return (int)q;
}

static void composite_row_average(const Image* src, int dw, ScaleKernel kernel,
                                 unsigned char* out, int x0, int x1,
                                 int origin_x, const Axis* ay)
{
    int sw = src->w, sh = src->h;
    const unsigned char* px = src->bgra;
    bool opaque = !src->has_alpha;
    /* Only a growing axis under KERNEL_LINEAR interpolates between two
       columns; every other axis averages the columns it overlaps. */
    bool interp = kernel == KERNEL_LINEAR && dw > sw;
    int dx0 = x0 - origin_x, dx1 = x1 - 1 - origin_x;
    if (dx0 < 0) { out += (size_t)(-dx0) * 4; dx0 = 0; }   /* columns before the media */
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

    /* cell[c][k] is the source column c folded over the contributing rows. An
       extra slot repeats the last column, so an interpolated pixel never reads
       past the end of the row. */
    long long tot = (long long)(interp ? dw : sw) * ay->sum;
    long long recip = tot < (1LL << 46) ? (1LL << 54) / tot : 0;
    long long half = tot / 2;
    int i = 0;

    long long* cell = heap_alloc((size_t)(interp ? span + 1 : span) * 4 * sizeof(long long));
    if (!cell) return;

    if (ay->linear) {
        const unsigned char* r0 = px + (size_t)clamp_index(ay->first, sh) * (size_t)sw * 4;
        const unsigned char* r1 = px + (size_t)clamp_index(ay->first + 1, sh) * (size_t)sw * 4;
        long long w0 = ay->len - ay->frac, w1 = ay->frac;

        for (int c = 0; c < span; ++c) {
            const unsigned char* p0 = r0 + (size_t)(c0 + c) * 4;
            const unsigned char* p1 = r1 + (size_t)(c0 + c) * 4;
            long long* v = cell + (size_t)c * 4;
            v[0] = w0 * p0[0] + w1 * p1[0];
            v[1] = w0 * p0[1] + w1 * p1[1];
            v[2] = w0 * p0[2] + w1 * p1[2];
            v[3] = w0 * p0[3] + w1 * p1[3];
        }
    } else {
        memset(cell, 0, (size_t)span * 4 * sizeof(long long));
        for (int sy = ay->first; sy < ay->last; ++sy) {
            long long wy = axis_weight(ay, sy);
            if (wy <= 0) continue;
            const unsigned char* row = px + (size_t)clamp_index(sy, sh) * (size_t)sw * 4;
            for (int c = 0; c < span; ++c) {
                const unsigned char* p = row + (size_t)(c0 + c) * 4;
                long long* v = cell + (size_t)c * 4;
                v[0] += wy * p[0];
                v[1] += wy * p[1];
                v[2] += wy * p[2];
                v[3] += wy * p[3];
            }
        }
    }

    if (interp) memcpy(cell + (size_t)span * 4, cell + (size_t)(span - 1) * 4,
                       4 * sizeof(long long));

    if (interp) {
        /* The column pair and its interpolation weight walk forward without
           a division: the pair advances whenever the accumulator wraps. */
        long long first = (long long)dx0 * sw;
        int s  = (int)(first / dw);
        long long frac = first % dw;

        for (i = 0; i < count; ++i) {
            const long long* v = cell + (size_t)(s - c0) * 4;
            const long long* n = v + 4;
            unsigned char* o = out + (size_t)i * 4;

            o[0] = (unsigned char)div_fixed(dw * v[0] + frac * (n[0] - v[0]) + half, tot, recip);
            o[1] = (unsigned char)div_fixed(dw * v[1] + frac * (n[1] - v[1]) + half, tot, recip);
            o[2] = (unsigned char)div_fixed(dw * v[2] + frac * (n[2] - v[2]) + half, tot, recip);
            o[3] = opaque ? 255
                          : (unsigned char)div_fixed(dw * v[3] + frac * (n[3] - v[3]) + half, tot, recip);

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

            unsigned char* o = out + (size_t)i * 4;
            o[0] = (unsigned char)div_fixed(num[0] + half, tot, recip);
            o[1] = (unsigned char)div_fixed(num[1] + half, tot, recip);
            o[2] = (unsigned char)div_fixed(num[2] + half, tot, recip);
            o[3] = opaque ? 255 : (unsigned char)div_fixed(num[3] + half, tot, recip);

            lo += sw;
            hi += sw;
            while ((long long)(f + 1) * dw <= lo) ++f;
            while ((long long)(l + 1) * dw < hi) ++l;
        }
    }

    free(cell);
}

void scale_composite_row(const Image* src, int dw, int dh, ScaleKernel kernel,
                         unsigned char* dst, int dst_w,
                         int origin_x, int origin_y,
                         int y, int x0, int x1, const MediaBg* bg)
{
    if (!image_is_valid(src) || !dst || dw <= 0 || dh <= 0) return;
    if (x1 <= x0) return;

    unsigned char* out = dst + ((size_t)y * (size_t)dst_w + (size_t)x0) * 4;
    int sw = src->w;

    Axis ay;
    axis_of(clamp_index(y - origin_y, dh), src->h, dh, kernel, &ay);

    if (kernel == KERNEL_NEAREST) {
        const unsigned char* srow = src->bgra + (size_t)ay.first * (size_t)sw * 4;
        int count = x1 - x0;

        /* One-to-one: the row is the source row. */
        if (dw == sw) {
            memcpy(out, srow + (size_t)(x0 - origin_x) * 4, (size_t)count * 4);
            if (!src->has_alpha) return;
            blend_span(out, out, count, x0, y, bg);
            return;
        }

        /* Screen columns that map to the same source pixel form a run; the
           source index advances with an accumulator, so no column needs a
           division. The accumulator counts in half cells (2*column*S over 2*D):
           dividing it gives the pixel containing the cell's centre. Four columns
           in a row that map to four consecutive source pixels are written as one
           vector. Only a row that carries alpha is blended against the media
           background afterwards. */
        const long long step = 2LL * sw;
        const long long den  = 2LL * dw;
        long long first = (2LL * (x0 - origin_x) + 1) * sw;
        int sx  = (int)(first / den);
        long long rem = first % den;
        int i = 0;
        bool opaque = !src->has_alpha;
        const __m128i all_ff = _mm_set1_epi8((char)0xFF);

        while (i < count) {
            if (i + 4 <= count) {
                long long r = rem;
                int s = sx;
                for (int k = 0; k < 4; ++k) {
                    r += step;
                    while (r >= den) { r -= den; ++s; }
                }
                if (s == sx + 4) {              /* four different source pixels */
                    __m128i p = _mm_loadu_si128(
                        (const __m128i*)(srow + (size_t)sx * 4));
                    _mm_storeu_si128((__m128i*)(out + (size_t)i * 4), p);
                    if (!opaque &&
                        (_mm_movemask_epi8(_mm_cmpeq_epi8(p, all_ff)) & 0x8888) != 0x8888)
                        opaque = false;
                    rem = r;
                    sx = s;
                    i += 4;
                    continue;
                }
            }

            int cur = sx;
            int len = 0;

            do {
                ++len;
                rem += step;
                while (rem >= den) { rem -= den; ++sx; }
            } while (sx == cur && i + len < count);

            const unsigned char* p = srow + (size_t)cur * 4;
            write_pixels_bgra(out + (size_t)i * 4, len, p);
            if (p[3] < 255) opaque = false;
            i += len;
        }

        if (!opaque) blend_span(out, out, count, x0, y, bg);
        return;
    }

    composite_row_average(src, dw, kernel, out, x0, x1, origin_x, &ay);
    if (!src->has_alpha) return;
    blend_span(out, out, x1 - x0, x0, y, bg);
}

void scale_composite(const Image* src, int dw, int dh, ScaleKernel kernel,
                     unsigned char* dst, int dst_w,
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
   Cached destination cells.

   The grid covers the destination cells that are on screen, so its size follows
   the visible rect instead of the displayed image. A cell is sampled once: the
   `exact` flag keeps every value already computed, and cells that scrolled off
   screen are simply not part of the grid.
   -------------------------------------------------------------------------- */

static bool grid_covers(const CellGrid* g, int dy, int x0, int x1)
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

    int sy = clamp_index((int)(((2LL * dy + 1) * src->h) / (2 * dh)), src->h);
    const unsigned char* srow = src->bgra + (size_t)sy * (size_t)src->w * 4;

    unsigned char* out = grid_cell(g, dy, x0);
    unsigned char* done = grid_flag(g, dy, x0);

    /* The source index runs forward with an accumulator, so no column needs a
       division; the half-cell numerator rounds to the pixel at the cell centre. */
    const long long step = 2LL * src->w;
    const long long den  = 2LL * dw;
    long long first = (2LL * x0 + 1) * src->w;
    int sx  = (int)(first / den);
    long long rem = first % den;

    for (int x = x0; x < x1; ++x, out += 4, ++done) {
        if (!*done)
            memcpy(out, srow + (size_t)sx * 4, 4);

        rem += step;
        while (rem >= den) { rem -= den; ++sx; }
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
        sample_column(src->bgra, src->w, src->h, dw, x, KERNEL_LINEAR,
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

/* Blends a run of cached cells onto the buffer at (screen_x, screen_y), against
   the media background. */
void scale_blend_cells(const unsigned char* cells, int count,
                       unsigned char* dst, int dst_w,
                       int screen_x, int screen_y, const MediaBg* bg)
{
    if (!cells || !dst || count <= 0 || dst_w <= 0) return;

    blend_span(dst + ((size_t)screen_y * (size_t)dst_w + (size_t)screen_x) * 4,
               cells, count, screen_x, screen_y, bg);
}

#ifndef WITHOUT_TESTS
static void test_sample_px(const unsigned char* src, int sw, int sh, int dw, int dh,
                           int dx, int dy, ScaleKernel kernel,
                           int* r, int* g, int* b, int* a)
{
    Axis ay;
    axis_of(clamp_index(dy, dh), sh, dh, kernel, &ay);
    sample_column(src, sw, sh, dw, dx, kernel, &ay, r, g, b, a);
}

static bool test_run_kernel(const unsigned char* src, int sw, int sh,
                            unsigned char* dst, int dw, int dh, ScaleKernel kernel)
{
    if (!src || !dst || sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) return false;

    for (int y = 0; y < dh; ++y) {
        for (int x = 0; x < dw; ++x) {
            int r, g, b, a;
            test_sample_px(src, sw, sh, dw, dh, x, y, kernel, &r, &g, &b, &a);
            size_t i = ((size_t)y * (size_t)dw + (size_t)x) * 4;
            dst[i]     = (unsigned char)b;
            dst[i + 1] = (unsigned char)g;
            dst[i + 2] = (unsigned char)r;
            dst[i + 3] = (unsigned char)a;
        }
    }
    return true;
}

bool test_scale_nearest(const unsigned char* src, int sw, int sh,
                        unsigned char* dst, int dw, int dh)
{
    return test_run_kernel(src, sw, sh, dst, dw, dh, KERNEL_NEAREST);
}

bool test_scale_linear(const unsigned char* src, int sw, int sh,
                       unsigned char* dst, int dw, int dh)
{
    return test_run_kernel(src, sw, sh, dst, dw, dh, KERNEL_LINEAR);
}

bool test_scale_area(const unsigned char* src, int sw, int sh,
                     unsigned char* dst, int dw, int dh)
{
    return test_run_kernel(src, sw, sh, dst, dw, dh, KERNEL_AREA);
}
#endif // !WITHOUT_TESTS
