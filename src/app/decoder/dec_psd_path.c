#include "../definc.h"

#include "dec_psd_path.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "../util.h"

/* --------------------------------------------------------------------------
   The path records of a vector mask: 26 bytes each, a selector followed by the
   payload. A knot record holds the control point of the segment entering the
   anchor, the anchor itself and the control point of the segment leaving it.
   Consecutive knots make one cubic Bezier; it is cut into PSD_PATH_STEPS
   straight spans, and the path is then filled by scanline. doc/decoders/psd.md.
   -------------------------------------------------------------------------- */

#define PSD_PATH_RECORD 26
#define PSD_PATH_STEPS  16
#define PSD_PATH_SCALE  16777216.0   /* 8 bits before the binary point */

enum {
    PATH_CLOSED_LEN    = 0,
    PATH_CLOSED_KNOT   = 1,
    PATH_CLOSED_UNLINK = 2,
    PATH_OPEN_LEN      = 3,
    PATH_OPEN_KNOT     = 4,
    PATH_OPEN_UNLINK   = 5,
    PATH_FILL_RULE     = 6,
    PATH_CLIP          = 7,
    PATH_INITIAL_FILL  = 8
};

typedef struct PathKnot {
    double bx, by;   /* control point of the segment entering the anchor */
    double ax, ay;   /* the anchor */
    double cx, cy;   /* control point of the segment leaving the anchor */
} PathKnot;

typedef struct PathSub {
    int   first;     /* index of the first knot */
    int   count;     /* knots in the subpath */
    bool  closed;
} PathSub;

typedef struct Crossing { double x; int dir; } Crossing;

static int psd_be16u(const unsigned char* p)
{
    return (int)(((unsigned)p[0] << 8) | (unsigned)p[1]);
}

static int psd_be32s(const unsigned char* p)
{
    return (int)(((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) |
                 ((unsigned)p[2] << 8) | (unsigned)p[3]);
}

static double path_coord(const unsigned char* p, double scale)
{
    return (double)psd_be32s(p) / PSD_PATH_SCALE * scale;
}

static void cubic_point(const PathKnot* a, const PathKnot* b, double t,
                        double* x, double* y)
{
    double u = 1.0 - t;
    double p0 = a->cx, p1 = b->bx, p2 = b->ax, p3 = b->ax;
    double q0 = a->cy, q1 = b->by, q2 = b->ay, q3 = b->ay;

    /* The curve leaves `a` through its after-control and enters `b` through its
       before-control. The destination anchor is repeated as the last control so
       the piece ends exactly at it. */
    *x = u*u*u*p0 + 3*u*u*t*p1 + 3*u*t*t*p2 + t*t*t*p3;
    *y = u*u*u*q0 + 3*u*u*t*q1 + 3*u*t*t*q2 + t*t*t*q3;
}

static int crossing_cmp(const void* a, const void* b)
{
    double xa = ((const Crossing*)a)->x;
    double xb = ((const Crossing*)b)->x;
    if (xa < xb) return -1;
    if (xa > xb) return  1;
    return 0;
}

/* Cross one knot-to-knot piece with the scanline `sy`. */
static void add_crossings(const PathKnot* a, const PathKnot* b, double sy,
                          Crossing* out, int* count, int capacity)
{
    double px = a->cx, py = a->cy;

    for (int s = 1; s <= PSD_PATH_STEPS; ++s) {
        double t = (double)s / PSD_PATH_STEPS;
        double qx, qy;
        cubic_point(a, b, t, &qx, &qy);

        if (py == qy) { px = qx; py = qy; continue; }
        if ((py <= sy) == (qy <= sy)) { px = qx; py = qy; continue; }

        if (*count < capacity) {
            out[*count].x   = px + (sy - py) * (qx - px) / (qy - py);
            out[*count].dir = (qy > py) ? 1 : -1;
            ++*count;
        }
        px = qx; py = qy;
    }
}

bool psd_path_mask(const unsigned char* data, size_t len, int w, int h,
                   unsigned char* mask)
{
    app_assert(data != NULL);
    app_assert(mask != NULL);
    app_assert(w > 0 && h > 0);

    if (len < PSD_PATH_RECORD) return false;

    int    fill_rule     = 0;   /* 0 = even/odd, otherwise non-zero winding */
    bool   initial_fill  = false;
    int    knot_total    = 0;
    int    sub_total     = 0;
    size_t pos           = 0;

    while (pos + PSD_PATH_RECORD <= len) {
        int selector = psd_be16u(data + pos);
        if (selector == PATH_FILL_RULE)      fill_rule     = psd_be16u(data + pos + 2);
        if (selector == PATH_INITIAL_FILL)   initial_fill  = psd_be16u(data + pos + 2) != 0;
        if (selector == PATH_CLOSED_LEN || selector == PATH_OPEN_LEN) {
            ++sub_total;
            knot_total += psd_be16u(data + pos + 2);
        }
        pos += PSD_PATH_RECORD;
    }

    if (knot_total <= 0 || sub_total <= 0) {
        memset(mask, initial_fill ? 255 : 0, (size_t)w * (size_t)h);
        return true;
    }

    PathKnot* knots = (PathKnot*)heap_alloc_zero((size_t)knot_total * sizeof(PathKnot));
    PathSub*  subs  = (PathSub*)heap_alloc_zero((size_t)sub_total * sizeof(PathSub));
    Crossing* hits  = (Crossing*)heap_alloc_zero((size_t)knot_total * PSD_PATH_STEPS * sizeof(Crossing));
    if (!knots || !subs || !hits) {
        free(knots); free(subs); free(hits);
        return false;
    }

    int  knot_count = 0;
    int  sub_count  = 0;

    pos = 0;
    while (pos + PSD_PATH_RECORD <= len && knot_count < knot_total) {
        int selector = psd_be16u(data + pos);

        if (selector == PATH_CLOSED_LEN || selector == PATH_OPEN_LEN) {
            if (sub_count < sub_total) {
                subs[sub_count].first  = knot_count;
                subs[sub_count].count  = 0;
                subs[sub_count].closed = (selector == PATH_CLOSED_LEN);
                ++sub_count;
            }
        } else if (selector == PATH_CLOSED_KNOT || selector == PATH_CLOSED_UNLINK ||
                   selector == PATH_OPEN_KNOT   || selector == PATH_OPEN_UNLINK) {
            if (sub_count > 0) {
                /* The points are relative to the box: 0..1 spans its width and
                   height, so they become pixel coordinates by scaling. */
                PathKnot* k = &knots[knot_count++];
                k->bx = path_coord(data + pos + 2,  (double)w);  k->by = path_coord(data + pos + 6,  (double)h);
                k->ax = path_coord(data + pos + 10, (double)w);  k->ay = path_coord(data + pos + 14, (double)h);
                k->cx = path_coord(data + pos + 18, (double)w);  k->cy = path_coord(data + pos + 22, (double)h);
                ++subs[sub_count - 1].count;
            }
        }
        pos += PSD_PATH_RECORD;
    }

    memset(mask, initial_fill ? 255 : 0, (size_t)w * (size_t)h);

    for (int y = 0; y < h; ++y) {
        double sy = (double)y + 0.5;
        int    hit_count = 0;

        for (int s = 0; s < sub_count; ++s) {
            int first = subs[s].first;
            int n     = subs[s].count;
            if (n < 2) continue;

            for (int i = 0; i < n - 1; ++i)
                add_crossings(&knots[first + i], &knots[first + i + 1], sy, hits, &hit_count, knot_total * PSD_PATH_STEPS);

            if (subs[s].closed) {
                /* The closing piece is a cubic too, from the last knot back to
                   the first one. */
                PathKnot closing = knots[first + n - 1];
                PathKnot target  = knots[first];
                add_crossings(&closing, &target, sy, hits, &hit_count, knot_total * PSD_PATH_STEPS);
            } else {
                /* An open subpath is filled as if the ends were joined by a
                   straight line. */
                PathKnot a = knots[first + n - 1];
                PathKnot b = knots[first];
                a.cx = a.ax; a.cy = a.ay;
                b.bx = b.ax; b.by = b.ay;
                add_crossings(&a, &b, sy, hits, &hit_count, knot_total * PSD_PATH_STEPS);
            }
        }

        if (hit_count == 0) continue;

        qsort(hits, (size_t)hit_count, sizeof(Crossing), crossing_cmp);

        int winding = 0;
        for (int i = 0; i < hit_count; ++i) {
            winding += hits[i].dir;
            bool inside = fill_rule ? (winding != 0) : ((winding & 1) != 0);
            if (!inside || i + 1 >= hit_count) continue;

            double xa = hits[i].x, xb = hits[i + 1].x;
            int x0 = (int)ceil(xa - 0.5);
            int x1 = (int)floor(xb - 0.5);
            if (x0 < 0) x0 = 0;
            if (x1 >= w) x1 = w - 1;
            for (int x = x0; x <= x1; ++x)
                mask[(size_t)y * (size_t)w + x] ^= 255;
        }
    }

    free(knots); free(subs); free(hits);
    return true;
}
