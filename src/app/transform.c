#include "definc.h"

#include "transform.h"

#include <limits.h>
#include "config.h"
#include "util.h"

/* --------------------------------------------------------------------------
 * The zoom/pan model of one media pane, in whole numbers: zoom = zn / zd
 * (reduced, positive), media centred on the pane and shifted by (pan_x, pan_y)
 * device pixels, displayed size round(src * zn / zd). All arithmetic is
 * integer - the .ini's decimal zoom-step is recovered as an exact rational.
 * The caller owns the Transform object; only this file touches its members.
 * Rails and modes: doc/transform.md.
 * -------------------------------------------------------------------------- */

#define ZOOM_MAG_LIMIT (1LL << 30)
#define ZOOM_QUOT_DEN  1000LL

/* A destination cell's weights add up to the displayed area (or the pane,
 * whichever is smaller), and the weighted channel sum is that total times at
 * most 255. DISPLAY_LIMIT is the largest side whose product fits a signed 64-bit
 * value, keeping every weight and sum in scale.c exact. Raster-on-demand handlers
 * pass a smaller limit. */
typedef char display_limit_inside_64_bits[
    (255LL * DISPLAY_LIMIT * DISPLAY_LIMIT <= LLONG_MAX) ? 1 : -1];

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

/* n1/d1 < n2/d2, all values positive. Cross products can overflow 64 bits, so the
 * fractions are compared by continued fractions: strip equal integer parts,
 * compare the inverted remainders. Each step shrinks both denominators. */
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

/* A .ini decimal, recovered as an exact rational. */
static void decimal_rational(double s, long long* n, long long* d)
{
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

static void zoom_step_rational(const Transform* t, long long* n, long long* d)
{
    decimal_rational(t->_config->zoom_step, n, d);
}

/* Keep the ratio inside the rails. */
static void quantise_zoom(long long* n, long long* d)
{
    reduce(n, d);
    if (n[0] <= ZOOM_MAG_LIMIT && n[0] >= -ZOOM_MAG_LIMIT &&
        d[0] <= ZOOM_MAG_LIMIT && d[0] >= -ZOOM_MAG_LIMIT) return;

    /* The ratio itself is larger than anything a display can show: cap it
     * instead of letting the rounding multiply overflow. */
    if (d[0] > 0 && n[0] / d[0] >= ZOOM_MAG_LIMIT) { *n = ZOOM_MAG_LIMIT; *d = 1; return; }

    long long num = mul_div_round(*n, ZOOM_QUOT_DEN, *d);
    if (num < 1) num = 1;              /* a zoom is never zero */
    *n = num;
    *d = ZOOM_QUOT_DEN;
    reduce(n, d);
}

/* --------------------------------------------------------------- geometry */

/* The media scaled so one side exactly matches its pane: the smaller of
 * pane_w/media_w and pane_h/media_h is Fit, the larger is Fill. */
static void pane_zoom(const Transform* t, long long* n, long long* d, int take_larger)
{
    if (t->_media_w <= 0 || t->_media_h <= 0 || t->_pane_w <= 0 || t->_pane_h <= 0) {
        *n = 1; *d = 1; return;
    }
    long long wn = t->_pane_w, wd = t->_media_w;
    long long hn = t->_pane_h, hd = t->_media_h;

    int w_bigger = wn * hd >= hn * wd;
    if (take_larger) {
        if (w_bigger) { *n = wn; *d = wd; } else { *n = hn; *d = hd; }
    } else {
        if (w_bigger) { *n = hn; *d = hd; } else { *n = wn; *d = wd; }
    }
    reduce(n, d);
}

/* Auto-fit: Fit, raised to 1/1 when Fit would upscale. The whole media is
 * always visible, and a media smaller than the pane keeps its own pixels. */
static void auto_fit_zoom(const Transform* t, long long* n, long long* d)
{
    pane_zoom(t, n, d, 0);
    if (!rational_less(*n, *d, 1, 1)) { *n = 1; *d = 1; }   /* never upscale */
}

/* Smallest allowed zoom. A mode that keeps the media inside its pane never lets a
 * media bigger than the pane go below Fit; a media smaller than the pane stops at
 * its own pixels. With `always` the shorter side may shrink to a single pixel, at
 * zoom 1/(2*shorter). */
static void min_zoom(const Transform* t, long long* n, long long* d)
{
    if (t->_config->pan_edges_mode == PAN_EDGES_ALWAYS) {
        int shorter = t->_media_w < t->_media_h ? t->_media_w : t->_media_h;
        if (shorter <= 0) { *n = 1; *d = 1; return; }
        *n = 1; *d = 2LL * shorter;
        return;
    }

    pane_zoom(t, n, d, 0);
    if (rational_less(1, 1, *n, *d)) { *n = 1; *d = 1; }   /* Fit upscales: 100% is the floor */
}

/* Largest zoom: a displayed side stays inside what the handler can paint. */
static void max_zoom(const Transform* t, long long* n, long long* d)
{
    int longer = t->_media_w > t->_media_h ? t->_media_w : t->_media_h;
    if (longer <= 0) { *n = 1; *d = 1; return; }
    *n = t->_paint_limit;
    *d = longer;
    reduce(n, d);
}

static void clamp_zoom(const Transform* t, long long* n, long long* d)
{
    long long mn, md, mx, mxd;
    min_zoom(t, &mn, &md);
    max_zoom(t, &mx, &mxd);

    /* Back on the rails first: the comparisons below then multiply numbers
     * that are small enough to stay exact in 64 bits. */
    quantise_zoom(n, d);

    if (rational_less(*n, *d, mn, md))      { *n = mn; *d = md; }
    else if (rational_less(mx, mxd, *n, *d)) { *n = mx; *d = mxd; }
    quantise_zoom(n, d);
}

/* The zoom that actually applies right now. */
static void effective_zoom(const Transform* t, long long* n, long long* d)
{
    switch (t->_mode) {
        case ZOOM_FIT:     pane_zoom(t, n, d, 0); break;
        case ZOOM_FILL:    pane_zoom(t, n, d, 1); break;
        case ZOOM_HUNDRED: *n = 1; *d = 1;        break;
        case ZOOM_AUTO_FIT: auto_fit_zoom(t, n, d); break;
        default:           *n = t->_zn; *d = t->_zd; clamp_zoom(t, n, d); break;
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

/* The origins one axis may take: a bounded media stays inside the pane (a larger
 * one covers it), so the origin lies in [lo, hi]. `never` additionally pins an
 * axis the media does not fill to the exact centre of the pane. */
static void origin_limit(int size, int pane, PanEdgesMode mode, long long* lo, long long* hi)
{
    long long span = (long long)pane - (long long)size;
    if (mode == PAN_EDGES_NEVER && span > 0) {
        *lo = *hi = (long long)pane / 2 - (long long)size / 2;
        return;
    }
    *lo = span < 0 ? span : 0;
    *hi = span > 0 ? span : 0;
}

/* Bring the pan back inside the range that keeps the media within the pane. A
 * pan-navigate gesture moves the media sideways only, so while it is held the
 * horizontal rails are lifted and the vertical ones stay closed. */
static void clamp_pan(Transform* t)
{
    PanEdgesMode mode = t->_config->pan_edges_mode;
    if (mode == PAN_EDGES_ALWAYS) return;

    long long n, d, lo, hi;
    int dw, dh;
    effective_zoom(t, &n, &d);
    displayed_size(t->_media_w, t->_media_h, n, d, &dw, &dh);

    if (!t->_pan_free_x) {
        origin_limit(dw, t->_pane_w, mode, &lo, &hi);
        long long centre_x = (long long)t->_pane_w / 2 - dw / 2;
        if (t->_pan_x < lo - centre_x) t->_pan_x = lo - centre_x;
        if (t->_pan_x > hi - centre_x) t->_pan_x = hi - centre_x;
    }

    origin_limit(dh, t->_pane_h, mode, &lo, &hi);
    long long centre_y = (long long)t->_pane_h / 2 - dh / 2;
    if (t->_pan_y < lo - centre_y) t->_pan_y = lo - centre_y;
    if (t->_pan_y > hi - centre_y) t->_pan_y = hi - centre_y;
}

/* ------------------------------------------------------------- public state */

void transform_init(Transform* t, Config* cfg)
{
    app_assert(t != NULL);
    app_assert(cfg != NULL);
    t->_config = cfg;
    t->_media_w = t->_media_h = 0;
    t->_pane_w  = t->_pane_h  = 0;
    t->_paint_limit = DISPLAY_LIMIT;
    t->_pan_free_x = false;
    /* No media has been noted yet: the still-image default applies until the
     * item's first stage settles its class. */
    transform_reset(t, config_default_zoom(cfg, KIND_UNKNOWN, false));
}

void transform_note_media(Transform* t, int w, int h, int paint_limit)
{
    t->_paint_limit = paint_limit > 0 ? paint_limit : DISPLAY_LIMIT;
    if (w == t->_media_w && h == t->_media_h) return;
    if (t->_media_w <= 0 || t->_media_h <= 0) { t->_pan_x = 0; t->_pan_y = 0; }
    t->_media_w = w;
    t->_media_h = h;
    clamp_pan(t);
}

void transform_note_area(Transform* t, int w, int h)
{
    t->_pane_w = w;
    t->_pane_h = h;
    clamp_pan(t);
}

void transform_reset(Transform* t, ZoomMode mode)
{
    t->_mode = mode;
    t->_zn = 1; t->_zd = 1;
    t->_pan_x = 0; t->_pan_y = 0;
}

void transform_copy(Transform* dst, const Transform* src)
{
    app_assert(dst != NULL);
    app_assert(src != NULL);

    dst->_mode       = src->_mode;
    dst->_zn         = src->_zn;
    dst->_zd         = src->_zd;
    dst->_pan_x      = src->_pan_x;
    dst->_pan_y      = src->_pan_y;
    dst->_media_w    = src->_media_w;
    dst->_media_h    = src->_media_h;
    dst->_pane_w     = src->_pane_w;
    dst->_pane_h     = src->_pane_h;
    dst->_paint_limit = src->_paint_limit;
}

ZoomMode transform_mode(const Transform* t) { return t->_mode; }

void transform_set_mode(Transform* t, ZoomMode mode)
{
    app_assert(t != NULL);
    app_assert(mode <= ZOOM_AUTO_FIT);   /* a custom level is not a rule to set */

    t->_mode = mode;
    t->_zn = 1; t->_zd = 1;
    t->_pan_x = 0; t->_pan_y = 0;
}

void transform_cycle_mode(Transform* t)
{
    switch (t->_mode) {
        case ZOOM_FIT:     t->_mode = ZOOM_FILL;    break;
        case ZOOM_FILL:    t->_mode = ZOOM_HUNDRED; break;
        case ZOOM_HUNDRED: t->_mode = ZOOM_FIT;     break;
        default:           t->_mode = ZOOM_FIT;     break;
    }
    t->_pan_x = 0; t->_pan_y = 0;
}

void transform_zoom_rational(const Transform* t, long long* n, long long* d)
{
    if (n) *n = 1;
    if (d) *d = 1;
    effective_zoom(t, n, d);
}

int transform_zoom_percent(const Transform* t)
{
    long long n, d;
    effective_zoom(t, &n, &d);
    long long pct = mul_div_round(n, 100, d);
    if (pct > INT_MAX) pct = INT_MAX;
    if (pct < 0)      pct = 0;
    return (int)pct;
}

/* One pan press moves the media by zoom-step of its displayed size, so the
 * distance tracks the zoom: at 4x the keys move four times as far. */
void transform_pan_delta(const Transform* t, int* dx, int* dy)
{
    long long n, d, sn, sd;
    int dw, dh;

    effective_zoom(t, &n, &d);
    displayed_size(t->_media_w, t->_media_h, n, d, &dw, &dh);
    zoom_step_rational(t, &sn, &sd);

    long long step_x = mul_div_round(dw, sn, sd);
    long long step_y = mul_div_round(dh, sn, sd);
    if (step_x < 1) step_x = 1;
    if (step_y < 1) step_y = 1;
    /* A step of ten at the largest possible displayed size is a hundred times
     * 2^30: it would not fit in an int and would wrap to a negative pan. */
    if (step_x > INT_MAX) step_x = INT_MAX;
    if (step_y > INT_MAX) step_y = INT_MAX;

    if (dx) *dx = (int)step_x;
    if (dy) *dy = (int)step_y;
}

void transform_pan(Transform* t, int dx, int dy)
{
    t->_pan_x += dx;
    t->_pan_y += dy;
    clamp_pan(t);
}

void transform_pan_get(const Transform* t, long long* pan_x, long long* pan_y)
{
    if (pan_x) *pan_x = t->_pan_x;
    if (pan_y) *pan_y = t->_pan_y;
}

/* A pan-navigate gesture takes the media out of its pane even when the config
 * forbids it: the rails are lifted for the length of the gesture and the pan is
 * brought back to the nearest allowed position when it ends. */
void transform_pan_free_begin(Transform* t)
{
    app_assert(t != NULL);
    t->_pan_free_x = true;
}

bool transform_pan_free_end(Transform* t)
{
    app_assert(t != NULL);
    long long pan_x = t->_pan_x, pan_y = t->_pan_y;

    t->_pan_free_x = false;
    clamp_pan(t);

    return t->_pan_x != pan_x || t->_pan_y != pan_y;
}

/* Multiply the zoom by num/den. anchor is the screen point that must stay on
 * the same media point; anchored = 0 keeps the media centre fixed instead. */
static void apply_zoom(Transform* t, long long num, long long den,
                       int anchor_x, int anchor_y, int anchored)
{
    if (num <= 0 || den <= 0) return;

    long long n0, d0, n1, d1;
    effective_zoom(t, &n0, &d0);

    quantise_zoom(&num, &den);
    n1 = n0 * num;
    d1 = d0 * den;
    clamp_zoom(t, &n1, &d1);

    /* A zoom clamped at Fit leaves the Fit/Fill/100% mode in place. */
    if (n1 == n0 && d1 == d0) return;

    if (anchored) {
        MediaRect old;
        transform_rect(t, &old);

        int dw1, dh1;
        displayed_size(t->_media_w, t->_media_h, n1, d1, &dw1, &dh1);

        /* Destination cell d covers the media span [d*S/D, (d+1)*S/D), so the cell
         * under the anchor scales with the displayed size: new = round(old * D1 /
         * D0). Both sizes are railed, so the product stays in 64 bits. */
        long long new_dx = mul_div_round((long long)anchor_x - old.x0, dw1, old.dw);
        long long new_dy = mul_div_round((long long)anchor_y - old.y0, dh1, old.dh);

        t->_pan_x = (long long)anchor_x - new_dx - (long long)(t->_pane_w / 2 - dw1 / 2);
        t->_pan_y = (long long)anchor_y - new_dy - (long long)(t->_pane_h / 2 - dh1 / 2);
    }

    t->_zn = n1; t->_zd = d1;
    t->_mode = ZOOM_CUSTOM;
    clamp_pan(t);
}

static void apply_zoom_step(Transform* t, int direction, int anchor_x, int anchor_y, int anchored)
{
    long long sn, sd;
    zoom_step_rational(t, &sn, &sd);

    if (direction > 0) apply_zoom(t, sn + sd, sd, anchor_x, anchor_y, anchored);
    else               apply_zoom(t, sd, sn + sd, anchor_x, anchor_y, anchored);
}

void transform_zoom_about(Transform* t, int anchor_x, int anchor_y, int direction)
{
    apply_zoom_step(t, direction, anchor_x, anchor_y, 1);
}

void transform_zoom_in(Transform* t)  { apply_zoom_step(t, +1, 0, 0, 0); }
void transform_zoom_out(Transform* t) { apply_zoom_step(t, -1, 0, 0, 0); }

/* Multiply the zoom by num/den (any size, not a step), keeping the media centre.
 * Both factors are railed first, so products stay inside 64 bits. */
void transform_zoom_ratio(Transform* t, long long num, long long den)
{
    apply_zoom(t, num, den, 0, 0, 0);
}

/* The same factor, held about a screen point instead of the media centre. */
void transform_zoom_ratio_about(Transform* t, int anchor_x, int anchor_y,
                                long long num, long long den)
{
    apply_zoom(t, num, den, anchor_x, anchor_y, 1);
}

/* Pointer held and moved `dy` device pixels: the zoom is multiplied by
 * 1 - dy * middle-zoom-step, so a pointer that moved up (negative dy) zooms in
 * and one that moved down zooms out. Held about the caller's anchor, the point
 * the hold began at. */
void transform_zoom_about_pointer_dy(Transform* t, int anchor_x, int anchor_y, int dy)
{
    app_assert(t != NULL);

    long long n, d;
    decimal_rational(t->_config->middle_zoom_step, &n, &d);

    long long num = d - (long long)dy * n;   /* dy < 0 makes the factor > 1 */
    if (num < 1) num = 1;                    /* a zoom is never zero */

    apply_zoom(t, num, d, anchor_x, anchor_y, 1);
}

void transform_rect(const Transform* t, MediaRect* out)
{
    long long n, d;
    int dw, dh;

    app_assert(out != NULL);
    effective_zoom(t, &n, &d);
    displayed_size(t->_media_w, t->_media_h, n, d, &dw, &dh);

    long long origin_x = (long long)t->_pane_w / 2 + t->_pan_x - (long long)dw / 2;
    long long origin_y = (long long)t->_pane_h / 2 + t->_pan_y - (long long)dh / 2;

    if (t->_config->pan_edges_mode != PAN_EDGES_ALWAYS) {
        /* The media never leaves its pane: it is either inside it or
         * covering it, and `never` centres every axis it does not fill. A held
         * pan-navigate gesture frees the horizontal axis only. */
        long long lo, hi;
        if (!t->_pan_free_x) {
            origin_limit(dw, t->_pane_w, t->_config->pan_edges_mode, &lo, &hi);
            if (origin_x < lo) origin_x = lo;
            if (origin_x > hi) origin_x = hi;
        }

        origin_limit(dh, t->_pane_h, t->_config->pan_edges_mode, &lo, &hi);
        if (origin_y < lo) origin_y = lo;
        if (origin_y > hi) origin_y = hi;
    }

    /* The rect is reported in int coordinates. Unclamped panning can push the
     * origin out of that range, so it is pinned to the widest interval keeping
     * origin + size inside an int: the media simply draws off screen. */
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
                    origin_x + dw > t->_pane_w || origin_y + dh > t->_pane_h) ? 1 : 0;
}
