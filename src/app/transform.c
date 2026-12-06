#include "definc.h"
//

#include "transform.h"

#include <limits.h>
#include "config.h"
#include "util.h"

/* --------------------------------------------------------------------------
   The zoom/pan model, in whole numbers.

   zoom = zn / zd (reduced, positive). The media is centred on the media area
   and shifted by (pan_x, pan_y) device pixels; its displayed size is
   round(src * zn / zd), computed with integer arithmetic only. Nothing in the view is computed in floating point:
   the .ini's decimal zoom-step is turned into an exact rational before use, so two
   presses of "+" with zoom-step 0.15 is exactly 1.15^2, never 1.1499999.

   Two rails keep the arithmetic safe:

     - a zoom ratio whose numerator or denominator grows past ZOOM_MAG_LIMIT is
       re-expressed with a denominator of at most ZOOM_QUOT_DEN. That is far
       finer than any zoom step the .ini can spell, so the view does not change
       measurably, and every later product stays inside 64 bits.
     - the displayed size never exceeds DISPLAY_LIMIT. Beyond it the pixels on
       screen are identical - only the visible rectangle is ever sampled - and
       the sampling weights of one cell would no longer add up inside 64 bits.
   -------------------------------------------------------------------------- */

#define ZOOM_MAG_LIMIT (1LL << 30)
#define ZOOM_QUOT_DEN  1000LL

/* A destination cell's sampling weights add up to the area of the displayed
   image (or to the media area, whichever is smaller), and the sum of the
   weighted channel values is that total times at most 255. DISPLAY_LIMIT is the
   largest side for which that product still fits in a signed 64-bit value, so
   every weight and every sum in scale.c stays exact. A handler that rasterizes
   on demand passes a smaller limit: its rasterizer has a narrower range. */
typedef char display_limit_inside_64_bits[
    (255LL * DISPLAY_LIMIT * DISPLAY_LIMIT <= LLONG_MAX) ? 1 : -1];

static ZoomMode  g_mode     = ZOOM_FIT;
static long long g_zn = 1, g_zd = 1;           /* the custom zoom           */
static long long g_pan_x = 0, g_pan_y = 0;     /* px off the area centre    */
static int       g_media_w = 0, g_media_h = 0;
static int       g_area_w = 0, g_area_h = 0;
static int       g_paint_limit = DISPLAY_LIMIT;  /* largest displayed side the
                                                    handler can produce        */

/* ------------------------------------------------------------ rationals */

static long long gcd64(long long a, long long b)
{
    if (a < 0) a = -a;
    if (b < 0) b = -b;
    while (b) { long long t = a % b; a = b; b = t; }
    return a;
}

static void reduce(long long* n, long long* d)
{
    if (!*d) { *n = 1; *d = 1; return; }
    if (*d < 0) { *n = -*n; *d = -*d; }
    long long g = gcd64(*n, *d);
    if (g > 1) { *n /= g; *d /= g; }
}

/* num/den rounded to the nearest integer, halves away from zero. den > 0. */
static long long round_div(long long num, long long den)
{
    if (den <= 0) return 0;
    if (num >= 0) return (num + den / 2) / den;
    return -(((-num) + den / 2) / den);
}

/* round(a*b/c) without letting the 64-bit product wrap. */
static long long mul_div_round(long long a, long long b, long long c)
{
    if (c <= 0) return 0;

    int neg = (a < 0) ^ (b < 0);
    unsigned long long ua = (unsigned long long)(a < 0 ? -a : a);
    unsigned long long ub = (unsigned long long)(b < 0 ? -b : b);
    unsigned long long uc = (unsigned long long)c;

    if (ub && ua > 0xFFFFFFFFFFFFFFFFULL / ub) {
        /* Past every rail of the model: saturate, keeping the sign. */
        return neg ? LLONG_MIN : LLONG_MAX;
    }
    return neg ? -round_div((long long)(ua * ub), (long long)uc)
               :  round_div((long long)(ua * ub), (long long)uc);
}

/* Is n1/d1 < n2/d2 ? All four values are positive. The cross products are not
   guaranteed to fit in 64 bits, so the fractions are compared by continued
   fraction: equal integer parts are stripped and the proper remainders are
   compared inverted. Each step makes both denominators smaller, so it ends. */
static int rational_less(long long n1, long long d1, long long n2, long long d2)
{
    while (1) {
        long long q1 = n1 / d1, q2 = n2 / d2;
        if (q1 != q2) return q1 < q2;

        long long r1 = n1 % d1, r2 = n2 % d2;
        if (!r1 || !r2) return (!r1 && r2);   /* equal only when both are exact */

        /* r1/d1 < r2/d2 is the same as d2/r2 < d1/r1. */
        long long a = d2, b = r2, c = d1, e = r1;
        n1 = a; d1 = b; n2 = c; d2 = e;
    }
}

/* zoom-step is a decimal in the .ini: recover it as an exact rational. */
static void zoom_step_rational(long long* n, long long* d)
{
    double s = config()->zoom_step;
    if (s <= 0.0) { *n = 1; *d = 1; return; }

    for (long long den = 1; den <= 1000000LL; den *= 10) {
        long long num = (long long)(s * (double)den + 0.5);
        if (num > 0 && (double)num / (double)den == s) {
            *n = num; *d = den; reduce(n, d); return;
        }
    }
    *n = (long long)(s * 1000.0 + 0.5);      /* not a short decimal */
    *d = 1000;
    reduce(n, d);
    if (*n <= 0) { *n = 1; *d = 1; }
}

/* Keep the ratio inside the rails. */
static void quantise_zoom(long long* n, long long* d)
{
    reduce(n, d);
    if (n[0] <= ZOOM_MAG_LIMIT && n[0] >= -ZOOM_MAG_LIMIT &&
        d[0] <= ZOOM_MAG_LIMIT && d[0] >= -ZOOM_MAG_LIMIT) return;

    /* The ratio itself is larger than anything a display can show: cap it
       instead of letting the rounding multiply overflow. */
    if (d[0] > 0 && n[0] / d[0] >= ZOOM_MAG_LIMIT) { *n = ZOOM_MAG_LIMIT; *d = 1; return; }

    long long num = mul_div_round(*n, ZOOM_QUOT_DEN, *d);
    if (num < 1) num = 1;              /* a zoom is never zero */
    *n = num;
    *d = ZOOM_QUOT_DEN;
    reduce(n, d);
}

/* --------------------------------------------------------------- geometry */

/* The media scaled so one side exactly matches the media area: the smaller of
   area_w/media_w and area_h/media_h is Fit, the larger is Fill. */
static void area_zoom(long long* n, long long* d, int take_larger)
{
    if (g_media_w <= 0 || g_media_h <= 0 || g_area_w <= 0 || g_area_h <= 0) {
        *n = 1; *d = 1; return;
    }
    long long wn = g_area_w, wd = g_media_w;
    long long hn = g_area_h, hd = g_media_h;

    int w_bigger = wn * hd >= hn * wd;
    if (take_larger) {
        if (w_bigger) { *n = wn; *d = wd; } else { *n = hn; *d = hd; }
    } else {
        if (w_bigger) { *n = hn; *d = hd; } else { *n = wn; *d = wd; }
    }
    reduce(n, d);
}

/* Auto-fit: Fit, raised to 1/1 when Fit would upscale. The whole media is
   always visible, and a media smaller than the area keeps its own pixels. */
static void auto_fit_zoom(long long* n, long long* d)
{
    area_zoom(n, d, 0);
    if (!rational_less(*n, *d, 1, 1)) { *n = 1; *d = 1; }   /* never upscale */
}

/* Smallest zoom the view allows. Without pan-beyond-edges the media may never
   become smaller than Fit; with it, it may shrink until its shorter side is a
   single pixel: at zoom 1/(2*shorter) that side rounds to exactly 1. */
static void min_zoom(long long* n, long long* d)
{
    if (!config()->pan_beyond_edges) { area_zoom(n, d, 0); return; }

    int shorter = g_media_w < g_media_h ? g_media_w : g_media_h;
    if (shorter <= 0) { *n = 1; *d = 1; return; }
    *n = 1; *d = 2LL * shorter;
}

/* Largest zoom: a displayed side stays inside what the handler can paint. */
static void max_zoom(long long* n, long long* d)
{
    int longer = g_media_w > g_media_h ? g_media_w : g_media_h;
    if (longer <= 0) { *n = 1; *d = 1; return; }
    *n = g_paint_limit;
    *d = longer;
    reduce(n, d);
}

static void clamp_zoom(long long* n, long long* d)
{
    long long mn, md, mx, mxd;
    min_zoom(&mn, &md);
    max_zoom(&mx, &mxd);

    /* Back on the rails first: the comparisons below then multiply numbers
       that are small enough to stay exact in 64 bits. */
    quantise_zoom(n, d);

    if (rational_less(*n, *d, mn, md))      { *n = mn; *d = md; }
    else if (rational_less(mx, mxd, *n, *d)) { *n = mx; *d = mxd; }
    quantise_zoom(n, d);
}

/* The zoom that actually applies right now. */
static void effective_zoom(long long* n, long long* d)
{
    switch (g_mode) {
        case ZOOM_FIT:     area_zoom(n, d, 0); break;
        case ZOOM_FILL:    area_zoom(n, d, 1); break;
        case ZOOM_HUNDRED: *n = 1; *d = 1;     break;
        case ZOOM_AUTO_FIT: auto_fit_zoom(n, d); break;
        default:           *n = g_zn; *d = g_zd; clamp_zoom(n, d); break;
    }
    if (*d <= 0) { *n = 1; *d = 1; }
}

static void displayed_size(int src_w, int src_h,
                           long long zn, long long zd, int* dw, int* dh)
{
    if (src_w <= 0) src_w = 1;
    if (src_h <= 0) src_h = 1;
    if (zd <= 0) { *dw = src_w; *dh = src_h; return; }

    long long w = round_div((long long)src_w * zn, zd);
    long long h = round_div((long long)src_h * zn, zd);
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (w > DISPLAY_LIMIT) w = DISPLAY_LIMIT;
    if (h > DISPLAY_LIMIT) h = DISPLAY_LIMIT;
    *dw = (int)w;
    *dh = (int)h;
}

/* --------------------------------------------------------------- pan limits */

/* With pan-beyond-edges off the media rect never leaves the media area: a media
   smaller than the area stays inside it, a larger one always covers it. The
   origin may then lie in [lo, hi]. */
static void origin_limit(int size, int area, long long* lo, long long* hi)
{
    long long span = (long long)area - (long long)size;
    *lo = span < 0 ? span : 0;
    *hi = span > 0 ? span : 0;
}

/* Bring the pan back inside the range that keeps the media within the area. */
static void clamp_pan(void)
{
    if (config()->pan_beyond_edges) return;

    long long n, d, lo, hi;
    int dw, dh;
    effective_zoom(&n, &d);
    displayed_size(g_media_w, g_media_h, n, d, &dw, &dh);

    origin_limit(dw, g_area_w, &lo, &hi);
    long long centre_x = (long long)g_area_w / 2 - dw / 2;
    if (g_pan_x < lo - centre_x) g_pan_x = lo - centre_x;
    if (g_pan_x > hi - centre_x) g_pan_x = hi - centre_x;

    origin_limit(dh, g_area_h, &lo, &hi);
    long long centre_y = (long long)g_area_h / 2 - dh / 2;
    if (g_pan_y < lo - centre_y) g_pan_y = lo - centre_y;
    if (g_pan_y > hi - centre_y) g_pan_y = hi - centre_y;
}

/* ------------------------------------------------------------- public state */

void transform_note_media(int w, int h, int paint_limit)
{
    g_paint_limit = paint_limit > 0 ? paint_limit : DISPLAY_LIMIT;
    if (w == g_media_w && h == g_media_h) return;
    if (g_media_w <= 0 || g_media_h <= 0) { g_pan_x = 0; g_pan_y = 0; }
    g_media_w = w;
    g_media_h = h;
    clamp_pan();
}

void transform_note_area(int w, int h)
{
    g_area_w = w;
    g_area_h = h;
    clamp_pan();
}

void transform_reset(void)
{
    g_mode = config()->default_zoom;
    g_zn = 1; g_zd = 1;
    g_pan_x = 0; g_pan_y = 0;
}

void test_transform_set_mode(ZoomMode mode)
{
    /* ZOOM_AUTO_FIT has no UI route: it is only ever set from the config. */
    if (mode < ZOOM_FIT || mode > ZOOM_HUNDRED) return;
    g_mode = mode;
    g_pan_x = 0; g_pan_y = 0;
}

ZoomMode transform_mode(void) { return g_mode; }

void transform_cycle_mode(void)
{
    switch (g_mode) {
        case ZOOM_FIT:     g_mode = ZOOM_FILL;    break;
        case ZOOM_FILL:    g_mode = ZOOM_HUNDRED; break;
        case ZOOM_HUNDRED: g_mode = ZOOM_FIT;     break;
        default:           g_mode = ZOOM_FIT;     break;
    }
    g_pan_x = 0; g_pan_y = 0;
}

void transform_zoom_rational(long long* n, long long* d)
{
    if (n) *n = 1;
    if (d) *d = 1;
    effective_zoom(n, d);
}

int transform_zoom_percent(void)
{
    long long n, d;
    effective_zoom(&n, &d);
    long long pct = mul_div_round(n, 100, d);
    if (pct > INT_MAX) pct = INT_MAX;
    if (pct < 0)      pct = 0;
    return (int)pct;
}

/* One pan press moves the media by zoom-step of its displayed size, so the
   on-screen distance tracks the zoom: at 4x the keys move four times as far as
   at 1x. */
void transform_pan_delta(int* dx, int* dy)
{
    long long n, d, sn, sd;
    int dw, dh;

    effective_zoom(&n, &d);
    displayed_size(g_media_w, g_media_h, n, d, &dw, &dh);
    zoom_step_rational(&sn, &sd);

    long long step_x = mul_div_round(dw, sn, sd);
    long long step_y = mul_div_round(dh, sn, sd);
    if (step_x < 1) step_x = 1;
    if (step_y < 1) step_y = 1;
    /* A step of ten at the largest possible displayed size is a hundred times
       2^30: it would not fit in an int and would wrap to a negative pan. */
    if (step_x > INT_MAX) step_x = INT_MAX;
    if (step_y > INT_MAX) step_y = INT_MAX;

    if (dx) *dx = (int)step_x;
    if (dy) *dy = (int)step_y;
}

void transform_pan(int dx, int dy)
{
    g_pan_x += dx;
    g_pan_y += dy;
    clamp_pan();
}

/* Multiply the zoom by num/den. anchor is the screen point that must stay on
   the same media point; anchored = 0 keeps the media centre fixed instead. */
static void apply_zoom(long long num, long long den, int anchor_x, int anchor_y, int anchored)
{
    if (num <= 0 || den <= 0) return;

    long long n0, d0, n1, d1;
    effective_zoom(&n0, &d0);

    quantise_zoom(&num, &den);
    n1 = n0 * num;
    d1 = d0 * den;
    clamp_zoom(&n1, &d1);

    /* A zoom clamped at Fit leaves the Fit/Fill/100% mode in place. */
    if (n1 == n0 && d1 == d0) return;

    if (anchored) {
        MediaRect old;
        transform_rect(&old);

        int dw1, dh1;
        displayed_size(g_media_w, g_media_h, n1, d1, &dw1, &dh1);

        /* Destination cell d covers the media span [d*S/D, (d+1)*S/D), so the
           cell sitting under the anchor scales with the displayed size:
           new = round(old * D1 / D0). Both sizes are railed, so the product
           never leaves 64 bits. */
        long long new_dx = mul_div_round((long long)anchor_x - old.x0, dw1, old.dw);
        long long new_dy = mul_div_round((long long)anchor_y - old.y0, dh1, old.dh);

        g_pan_x = (long long)anchor_x - new_dx - (long long)(g_area_w / 2 - dw1 / 2);
        g_pan_y = (long long)anchor_y - new_dy - (long long)(g_area_h / 2 - dh1 / 2);
    }

    g_zn = n1; g_zd = d1;
    g_mode = ZOOM_CUSTOM;
    clamp_pan();
}

static void apply_zoom_step(int direction, int anchor_x, int anchor_y, int anchored)
{
    long long sn, sd;
    zoom_step_rational(&sn, &sd);

    if (direction > 0) apply_zoom(sn + sd, sd, anchor_x, anchor_y, anchored);
    else               apply_zoom(sd, sn + sd, anchor_x, anchor_y, anchored);
}

void transform_zoom_about(int anchor_x, int anchor_y, int direction)
{
    apply_zoom_step(direction, anchor_x, anchor_y, 1);
}

void transform_zoom_in(void)  { apply_zoom_step(+1, 0, 0, 0); }
void transform_zoom_out(void) { apply_zoom_step(-1, 0, 0, 0); }

/* Multiply the zoom by num/den: a factor of any size, not a step. The media
   centre stays put. Both factors are railed before multiplying, so the
   products stay inside 64 bits. */
void transform_zoom_ratio(long long num, long long den)
{
    apply_zoom(num, den, 0, 0, 0);
}

/* The same factor, held about a screen point instead of the media centre. */
void transform_zoom_ratio_about(int anchor_x, int anchor_y, long long num, long long den)
{
    apply_zoom(num, den, anchor_x, anchor_y, 1);
}

void transform_rect(MediaRect* out)
{
    long long n, d;
    int dw, dh;

    if (!out) return;
    effective_zoom(&n, &d);
    displayed_size(g_media_w, g_media_h, n, d, &dw, &dh);

    long long origin_x = (long long)g_area_w / 2 + g_pan_x - (long long)dw / 2;
    long long origin_y = (long long)g_area_h / 2 + g_pan_y - (long long)dh / 2;

    if (!config()->pan_beyond_edges) {
        /* The media never leaves the media area: it is either inside it or
           covering it. */
        long long lo, hi;
        origin_limit(dw, g_area_w, &lo, &hi);
        if (origin_x < lo) origin_x = lo;
        if (origin_x > hi) origin_x = hi;

        origin_limit(dh, g_area_h, &lo, &hi);
        if (origin_y < lo) origin_y = lo;
        if (origin_y > hi) origin_y = hi;
    }

    /* The rect is reported in int coordinates. With panning unclamped the
       origin can leave that range, so it is pinned to the widest interval that
       still keeps origin + size inside an int: the media is then simply drawn
       off screen instead of wrapping around. */
    long long lo_x = (long long)INT_MIN, hi_x = (long long)INT_MAX - dw;
    long long lo_y = (long long)INT_MIN, hi_y = (long long)INT_MAX - dh;
    if (origin_x < lo_x) origin_x = lo_x;
    if (origin_x > hi_x) origin_x = hi_x;
    if (origin_y < lo_y) origin_y = lo_y;
    if (origin_y > hi_y) origin_y = hi_y;

    out->x0 = (int)origin_x;
    out->y0 = (int)origin_y;
    out->x1 = (int)(origin_x + dw);
    out->y1 = (int)(origin_y + dh);
    out->dw = dw;
    out->dh = dh;
    out->zn = n;
    out->zd = d;
    out->clipped = (origin_x < 0 || origin_y < 0 ||
                    origin_x + dw > g_area_w || origin_y + dh > g_area_h) ? 1 : 0;
}
