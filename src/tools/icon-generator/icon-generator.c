/* icon-generator.c - generates every .ico src/app/res.rc embeds: one glyph per
   menu command ("cmd-<command>.ico") plus the application icon ("app-icon.ico").

   Glyphs are vector primitives on a 16 x 16 grid, rasterised with 4x4
   supersampling. Command glyphs are white with coverage in the alpha, tinted by
   the viewer; the application icon is coloured, primitives painted in the order
   they are added. Each .ico holds one image per size: uncompressed 32-bit BGRA
   BMPs plus the 1-bit AND mask (1 = transparent).

   usage: icon-generator.exe [out-dir] [--size N] [--sizes L] [--preview]
     out-dir default "icons"; --size master size (96); --sizes comma-separated
     ladder (16,24,32,48,64 plus the master); --preview writes preview.png.
     Without --sizes, command glyphs use the default ladder and the app icon its
     own up to 256 px. The command list mirrors the labels in src/app/ui_menu.c.

     Every .ico is written together with a .png of the same stem: one cell per
     embedded size, side by side on a checkerboard.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <math.h>
#include <direct.h>
#include <windows.h>   /* BITMAPINFOHEADER / BI_RGB for the .ico writer */

#define PI 3.14159265358979323846

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../../external/stb/stb_image_write.h"

#define GRID         16.0   /* the logical glyph grid every coordinate lives on */
#define SUB          4      /* samples per pixel for the anti-aliasing          */
#define DEFAULT_SIZE 96

typedef struct Vec { double x, y; } Vec;

typedef enum PrimKind {
    P_POLY,     /* filled polygon                        */
    P_PATH,     /* stroked polyline, round joins         */
    P_DISC,     /* filled disc                           */
    P_RING,     /* stroked circle                        */
    P_ARC,      /* stroked circular arc                  */
    P_RRECT     /* rectangle, filled or stroked outline  */
} PrimKind;

typedef struct Prim {
    PrimKind kind;
    Vec      p[16];
    int      n;
    double   w;           /* stroke width                 */
    double   r;           /* disc/ring/arc radius         */
    double   a0, sweep;   /* arc start angle and sweep    */
    double   rx, ry, rw, rh, cr;  /* rectangle and corner */
    bool     hole;        /* true: this primitive cuts a hole */
    unsigned char ir, ig, ib;    /* ink colour             */
} Prim;

typedef struct Glyph {
    Prim prim[48];
    int  count;
} Glyph;

/* ---------------------------------------------------------------------------
   Primitive builders. Coordinates are grid units, x right, y down.
   --------------------------------------------------------------------------- */

/* Every primitive starts as white ink; the application icon tints its parts. */
static Prim* new_prim(Glyph* g)
{
    Prim* p = &g->prim[g->count++];
    memset(p, 0, sizeof(*p));
    p->ir = p->ig = p->ib = 255;
    return p;
}

/* Ink of the primitive just added. */
static void g_ink(Glyph* g, unsigned char r, unsigned char gr, unsigned char b)
{
    Prim* p = &g->prim[g->count - 1];
    p->ir = r; p->ig = gr; p->ib = b;
}

static void g_poly(Glyph* g, const double* pts, int n)
{
    Prim* p = new_prim(g);
    p->kind = P_POLY;
    p->n = n;
    for (int i = 0; i < n; ++i) { p->p[i].x = pts[2*i]; p->p[i].y = pts[2*i+1]; }
}

static void g_path(Glyph* g, const double* pts, int n, double w)
{
    Prim* p = new_prim(g);
    p->kind = P_PATH;
    p->n = n;
    p->w = w;
    for (int i = 0; i < n; ++i) { p->p[i].x = pts[2*i]; p->p[i].y = pts[2*i+1]; }
}

static void g_seg(Glyph* g, double x1, double y1, double x2, double y2, double w)
{
    double pts[4] = { x1, y1, x2, y2 };
    g_path(g, pts, 2, w);
}

static void g_disc(Glyph* g, double cx, double cy, double r)
{
    Prim* p = new_prim(g);
    p->kind = P_DISC; p->p[0].x = cx; p->p[0].y = cy; p->r = r;
}

static void g_hole(Glyph* g, double cx, double cy, double r)
{
    Prim* p = new_prim(g);
    p->kind = P_DISC; p->p[0].x = cx; p->p[0].y = cy; p->r = r; p->hole = true;
}

static void g_ring(Glyph* g, double cx, double cy, double r, double w)
{
    Prim* p = new_prim(g);
    p->kind = P_RING; p->p[0].x = cx; p->p[0].y = cy; p->r = r; p->w = w;
}

static void g_arc(Glyph* g, double cx, double cy, double r,
                  double a0, double sweep, double w)
{
    Prim* p = new_prim(g);
    p->kind = P_ARC; p->p[0].x = cx; p->p[0].y = cy;
    p->r = r; p->a0 = a0; p->sweep = sweep; p->w = w;
}

static void g_rect(Glyph* g, double x, double y, double w, double h, double cr)
{
    Prim* p = new_prim(g);
    p->kind = P_RRECT; p->rx = x; p->ry = y; p->rw = w; p->rh = h; p->cr = cr;
}

static void g_rect_outline(Glyph* g, double x, double y, double w, double h,
                           double cr, double stroke)
{
    g_rect(g, x, y, w, h, cr);
    g->prim[g->count - 1].w = stroke;   /* a positive width means "outline" */
}

/* A stroked segment with a triangular arrowhead at its end. The shaft stops at
   the head's base, so its round cap cannot blunt the point. */
static void g_arrow(Glyph* g, double x0, double y0, double x1, double y1, double w)
{
    double dx = x1 - x0, dy = y1 - y0;
    double len = sqrt(dx*dx + dy*dy);
    if (len < 1e-9) return;
    double ux = dx / len, uy = dy / len;
    double nx = -uy, ny = ux;

    double back = 0.45 * len;
    if (back > 3.2) back = 3.2;
    double hw = 0.8 * back;
    double bx = x1 - ux * back, by = y1 - uy * back;

    g_seg(g, x0, y0, bx, by, w);

    double pts[6] = { x1, y1, bx + nx * hw, by + ny * hw, bx - nx * hw, by - ny * hw };
    g_poly(g, pts, 3);
}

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
   The glyphs. Each sits inside the grid with a comfortable margin: 2.0 unit
   strokes for the main lines, 1.5-1.7 for detail.
   --------------------------------------------------------------------------- */

static void icon_prev(Glyph* g)
{
    static const double c[] = { 10.8, 3.4, 5.4, 8.0, 10.8, 12.6 };
    g_path(g, c, 3, 2.2);
}

static void icon_next(Glyph* g)
{
    static const double c[] = { 5.2, 3.4, 10.6, 8.0, 5.2, 12.6 };
    g_path(g, c, 3, 2.2);
}

static void icon_fullscreen(Glyph* g)
{
    /* The four corners of the monitor, drawn as brackets opening outwards. */
    g_seg(g, 2.4, 6.4, 2.4, 2.4, 2.0); g_seg(g, 2.4, 2.4, 6.4, 2.4, 2.0);
    g_seg(g, 9.6, 2.4, 13.6, 2.4, 2.0); g_seg(g, 13.6, 2.4, 13.6, 6.4, 2.0);
    g_seg(g, 13.6, 9.6, 13.6, 13.6, 2.0); g_seg(g, 13.6, 13.6, 9.6, 13.6, 2.0);
    g_seg(g, 6.4, 13.6, 2.4, 13.6, 2.0); g_seg(g, 2.4, 13.6, 2.4, 9.6, 2.0);
}

static void icon_exit_fullscreen(Glyph* g)
{
    /* Four arrows converging on the centre. */
    g_arrow(g, 2.4, 2.4, 7.0, 7.0, 1.9);
    g_arrow(g, 13.6, 2.4, 9.0, 7.0, 1.9);
    g_arrow(g, 13.6, 13.6, 9.0, 9.0, 1.9);
    g_arrow(g, 2.4, 13.6, 7.0, 9.0, 1.9);
}

static void icon_rename(Glyph* g)
{
    /* A pencil along the grid diagonal: tip at the lower left, shaft, eraser at the
       upper right. `u` runs along the axis, `n` perpendicular to it; every part
       is built from the axis. The gaps between the parts make it read as a
       pencil. */
    const double ax = 2.4,  ay = 12.0;             /* the tip                */
    const double ux = 0.7071, uy = -0.7071;        /* tip -> eraser          */
    const double nx = 0.7071, ny = 0.7071;         /* across the pencil      */

    double cone[6] = {
        ax, ay,
        ax + ux * 3.0 + nx * 1.6, ay + uy * 3.0 + ny * 1.6,
        ax + ux * 3.0 - nx * 1.6, ay + uy * 3.0 - ny * 1.6
    };
    g_poly(g, cone, 3);

    double shaft[8] = {
        ax + ux * 3.6 + nx * 1.6, ay + uy * 3.6 + ny * 1.6,
        ax + ux * 10.2 + nx * 1.6, ay + uy * 10.2 + ny * 1.6,
        ax + ux * 10.2 - nx * 1.6, ay + uy * 10.2 - ny * 1.6,
        ax + ux * 3.6 - nx * 1.6, ay + uy * 3.6 - ny * 1.6
    };
    g_poly(g, shaft, 4);

    double eraser[8] = {
        ax + ux * 10.8 + nx * 1.8, ay + uy * 10.8 + ny * 1.8,
        ax + ux * 12.0 + nx * 1.8, ay + uy * 12.0 + ny * 1.8,
        ax + ux * 12.0 - nx * 1.8, ay + uy * 12.0 - ny * 1.8,
        ax + ux * 10.8 - nx * 1.8, ay + uy * 10.8 - ny * 1.8
    };
    g_poly(g, eraser, 4);

    g_seg(g, 2.2, 13.4, 10.4, 13.4, 1.4);          /* the line it writes on  */
}

static void icon_folder(Glyph* g)
{
    static const double c[] = {
        2.2, 13.6, 2.2, 6.2, 6.6, 6.2, 8.4, 4.0, 13.8, 4.0, 13.8, 13.6, 2.2, 13.6
    };
    g_path(g, c, 7, 1.8);
}

static void icon_zoom_cycle(Glyph* g)
{
    /* A magnifier with a cycle arrow turning around the lens. The arc's gap
       faces the handle, so the two never overlap. */
    double cx = 6.9, cy = 6.9, ar = 6.0;
    g_ring(g, cx, cy, 3.2, 1.8);
    g_seg(g, 9.2, 9.2, 13.4, 13.4, 2.0);

    g_arc(g, cx, cy, ar, 15.0, -300.0, 1.6);

    double end = 75.0 * PI / 180.0;
    double ex = cx + ar * cos(end), ey = cy + ar * sin(end);
    double tx = sin(end), ty = -cos(end);      /* direction of travel         */
    double nx = -ty, ny = tx;
    double pts[6] = {
        ex + tx * 1.4,            ey + ty * 1.4,
        ex - tx * 2.2 + nx * 1.7, ey - ty * 2.2 + ny * 1.7,
        ex - tx * 2.2 - nx * 1.7, ey - ty * 2.2 - ny * 1.7
    };
    g_poly(g, pts, 3);
}

static void g_lens(Glyph* g)
{
    g_ring(g, 6.8, 6.8, 4.2, 1.8);
    g_seg(g, 9.8, 9.8, 13.8, 13.8, 2.0);
}

static void icon_zoom_in(Glyph* g)
{
    g_lens(g);
    g_seg(g, 4.2, 6.8, 9.4, 6.8, 1.6);
    g_seg(g, 6.8, 4.2, 6.8, 9.4, 1.6);
}

static void icon_zoom_out(Glyph* g)
{
    g_lens(g);
    g_seg(g, 4.2, 6.8, 9.4, 6.8, 1.7);
}

static void icon_pan(Glyph* g, int dir)   /* 0=left 1=right 2=up 3=down */
{
    double tipx = 8.0, tipy = 8.0, tailx = 8.0, taily = 8.0;
    if (dir == 0) { tipx = 3.2; tailx = 13.0; }
    if (dir == 1) { tipx = 12.8; tailx = 3.0; }
    if (dir == 2) { tipy = 3.2; taily = 13.0; }
    if (dir == 3) { tipy = 12.8; taily = 3.0; }

    g_arrow(g, tailx, taily, tipx, tipy, 1.9);
}

static void icon_play_pause(Glyph* g)
{
    static const double tri[] = { 2.4, 3.4, 9.4, 8.0, 2.4, 12.6 };
    g_poly(g, tri, 3);
    g_rect(g, 10.4, 3.4, 2.2, 9.2, 0.8);
    g_rect(g, 13.4, 3.4, 2.2, 9.2, 0.8);
}

/* One frame stepped across the frame boundary: a solid bar standing for the
   frame edge, a solid triangle pointing at it. */
static void icon_prev_frame(Glyph* g)
{
    g_rect(g, 2.2, 3.6, 1.8, 8.8, 0.5);
    static const double tri[] = { 12.2, 3.6, 12.2, 12.4, 5.4, 8.0 };
    g_poly(g, tri, 3);
}

static void icon_next_frame(Glyph* g)
{
    static const double tri[] = { 3.8, 3.6, 3.8, 12.4, 10.6, 8.0 };
    g_poly(g, tri, 3);
    g_rect(g, 12.0, 3.6, 1.8, 8.8, 0.5);
}

/* Two triangles pointing the way the run jumps: rewind and fast-forward. The
   back glyph is the forward one mirrored in the middle of the grid. */
static void icon_seek(Glyph* g, int dir)   /* 0 = back, 1 = forward */
{
    static const double fwd[] = {
        2.2, 3.6, 2.2, 12.4, 7.8, 8.0,
        7.8, 3.6, 7.8, 12.4, 13.4, 8.0
    };
    double pts[12];
    for (int i = 0; i < 12; ++i) pts[i] = dir ? fwd[i] : 16.0 - fwd[i];
    g_poly(g, pts, 3);
    g_poly(g, pts + 6, 3);
}

static void g_speaker(Glyph* g)
{
    static const double s[] = {
        2.2, 6.4, 6.2, 6.4, 10.0, 2.8, 10.0, 13.2, 6.2, 9.6, 2.2, 9.6
    };
    g_poly(g, s, 6);
}

static void icon_volume_up(Glyph* g)
{
    g_speaker(g);
    g_seg(g, 11.2, 8.0, 15.0, 8.0, 1.7);
    g_seg(g, 13.1, 6.1, 13.1, 9.9, 1.7);
}

static void icon_volume_down(Glyph* g)
{
    g_speaker(g);
    g_seg(g, 11.2, 8.0, 15.0, 8.0, 1.8);
}

static void icon_volume_mute(Glyph* g)
{
    g_speaker(g);
    g_seg(g, 11.2, 5.6, 14.8, 10.4, 1.6);
    g_seg(g, 14.8, 5.6, 11.2, 10.4, 1.6);
}

static void icon_settings(Glyph* g)
{
    /* A cog: a solid wheel with eight flat-topped teeth and an axle hole. The
       teeth are short, wide trapezoids, so the notches between them stay
       readable even at 16 px. */
    double cx = 8.0, cy = 8.0;
    g_disc(g, cx, cy, 4.6);

    for (int i = 0; i < 8; ++i) {
        double th = (i * 45.0) * PI / 180.0;
        double r0 = 4.2, r1 = 6.6;
        double half = 13.0 * PI / 180.0, tip = 9.0 * PI / 180.0;
        double pts[8];
        pts[0] = cx + r0 * cos(th - half); pts[1] = cy + r0 * sin(th - half);
        pts[2] = cx + r1 * cos(th - tip);  pts[3] = cy + r1 * sin(th - tip);
        pts[4] = cx + r1 * cos(th + tip);  pts[5] = cy + r1 * sin(th + tip);
        pts[6] = cx + r0 * cos(th + half); pts[7] = cy + r0 * sin(th + half);
        g_poly(g, pts, 4);
    }

    g_hole(g, cx, cy, 1.7);
}

static void icon_open_externally(Glyph* g)
{
    /* A window with an arrow leaving it at the top right. */
    g_rect_outline(g, 2.2, 6.4, 7.8, 7.6, 1.4, 1.6);
    g_seg(g, 7.2, 9.4, 13.4, 3.2, 1.7);
    g_seg(g, 13.4, 3.2, 13.4, 6.8, 1.6);
    g_seg(g, 13.4, 3.2, 9.8, 3.2, 1.6);
}

/* The file and its copy: an outlined sheet behind a solid one whose top-right
   corner is folded back. */
static void icon_copy_filename(Glyph* g)
{
    g_rect_outline(g, 2.0, 2.2, 8.0, 10.2, 1.2, 1.5);

    static const double copy[] = {
        6.4, 4.6, 11.6, 4.6, 14.0, 7.0, 14.0, 13.8, 6.4, 13.8
    };
    g_poly(g, copy, 5);
}

/* Quote marks and the colon that introduces a position. Each quote is one
   stroked path of even width, so the tail flows out of the bar instead of
   meeting it as a thinner separate stroke. */
static void icon_copy_reference(Glyph* g)
{
    static const double q1[] = { 4.6, 3.4, 4.6, 5.8, 3.4, 7.0 };
    static const double q2[] = { 7.8, 3.4, 7.8, 5.8, 6.6, 7.0 };
    g_path(g, q1, 3, 2.0);
    g_path(g, q2, 3, 2.0);

    g_disc(g, 12.4, 7.2, 1.4);
    g_disc(g, 12.4, 11.8, 1.4);
}

/* A wastebasket: the lid and its handle above a tapered, ribbed body. */
static void icon_move_to_trash(Glyph* g)
{
    static const double handle[] = { 6.4, 3.6, 6.4, 1.7, 9.6, 1.7, 9.6, 3.6 };
    g_path(g, handle, 4, 1.3);                  /* the handle       */
    g_seg(g, 3.6, 3.6, 12.4, 3.6, 1.6);         /* the lid          */

    g_seg(g, 4.4, 3.8, 5.4, 13.4, 1.5);         /* the sides        */
    g_seg(g, 11.6, 3.8, 10.6, 13.4, 1.5);
    g_seg(g, 5.4, 13.4, 10.6, 13.4, 1.5);       /* the base         */

    g_seg(g, 6.8, 5.8, 7.0, 11.0, 1.1);         /* the ribs         */
    g_seg(g, 9.2, 5.8, 9.0, 11.0, 1.1);
}

static void icon_reload(Glyph* g)
{
    /* One arrow turning almost a full circle. The head sits on the end of the
       arc, pointing along the direction of travel into the gap. */
    double cx = 8.0, cy = 8.0, ar = 5.4;
    g_arc(g, cx, cy, ar, 70.0, -300.0, 1.8);

    double end = (70.0 - 300.0) * PI / 180.0;   /* the arc's end           */
    double ex = cx + ar * cos(end), ey = cy + ar * sin(end);
    double tx = sin(end), ty = -cos(end);        /* direction of travel     */
    double nx = -ty, ny = tx;                    /* across the head         */
    double pts[6] = {
        ex + tx * 3.1,            ey + ty * 3.1,
        ex + nx * 2.0, ey + ny * 2.0,
        ex - nx * 2.0, ey - ny * 2.0
    };
    g_poly(g, pts, 3);
}

/* A window with an X across it. */
static void icon_close(Glyph* g)
{
    g_rect_outline(g, 2.2, 2.2, 11.6, 11.6, 1.4, 1.6);
    g_seg(g, 5.4, 5.4, 10.6, 10.6, 1.7);
    g_seg(g, 10.6, 5.4, 5.4, 10.6, 1.7);
}

/* ---------------------------------------------------------------------------
   The application icon: a dark bezelled panel split like the split-screen layout -
   left half a picture (sun above mountains), right half text lines above a play
   triangle. Amber = light, teal = content, pale grey = text, orange = playing.
   --------------------------------------------------------------------------- */

static void icon_app(Glyph* g)
{
    g_rect(g, 0.6, 0.6, 14.8, 14.8, 3.0);          /* the bezel      */
    g_ink(g, 0x2E, 0x3E, 0x52);
    g_rect(g, 1.8, 1.8, 12.4, 12.4, 2.0);          /* the display    */
    g_ink(g, 0x11, 0x18, 0x22);

    g_seg(g, 8.0, 2.4, 8.0, 13.6, 0.7);            /* the separator  */
    g_ink(g, 0x3A, 0x4A, 0x5E);

    g_disc(g, 4.4, 4.6, 1.6);                      /* the sun        */
    g_ink(g, 0xFF, 0xC2, 0x4B);

    static const double mountains[] = {
        2.4, 13.4, 4.4, 7.8, 5.8, 10.4, 7.0, 8.4, 7.6, 13.4
    };
    g_poly(g, mountains, 5);
    g_ink(g, 0x35, 0xC4, 0xB0);

    static const double lines[] = {
        9.2, 4.0, 13.8, 4.0,
        9.2, 6.2, 13.2, 6.2,
        9.2, 8.4, 12.6, 8.4
    };
    for (int i = 0; i < 3; ++i) {
        g_seg(g, lines[4*i], lines[4*i+1], lines[4*i+2], lines[4*i+3], 1.3);
        g_ink(g, 0xE9, 0xEE, 0xF4);
    }

    static const double play[] = { 9.4, 10.2, 9.4, 13.6, 13.6, 11.9 };
    g_poly(g, play, 3);
    g_ink(g, 0xFF, 0x6A, 0x3C);
}

typedef struct IconDef {
    const char*  name;
    const char*  label;
    int          dir;          /* used by the directional glyphs */
    const int*   sizes;        /* NULL: the default ladder */
    void         (*build)(Glyph*, int);
} IconDef;

/* Every builder takes the direction argument, so the table is uniform. */
static void build_prev(Glyph* g, int d)             { (void)d; icon_prev(g); }
static void build_next(Glyph* g, int d)            { (void)d; icon_next(g); }
static void build_fs(Glyph* g, int d)              { (void)d; icon_fullscreen(g); }
static void build_exitfs(Glyph* g, int d)          { (void)d; icon_exit_fullscreen(g); }
static void build_rename(Glyph* g, int d)          { (void)d; icon_rename(g); }
static void build_folder(Glyph* g, int d)          { (void)d; icon_folder(g); }
static void build_zoomcycle(Glyph* g, int d)       { (void)d; icon_zoom_cycle(g); }
static void build_zoomin(Glyph* g, int d)          { (void)d; icon_zoom_in(g); }
static void build_zoomout(Glyph* g, int d)         { (void)d; icon_zoom_out(g); }
static void build_pan(Glyph* g, int d)             { icon_pan(g, d); }
static void build_playpause(Glyph* g, int d)       { (void)d; icon_play_pause(g); }
static void build_prevframe(Glyph* g, int d)       { (void)d; icon_prev_frame(g); }
static void build_nextframe(Glyph* g, int d)       { (void)d; icon_next_frame(g); }
static void build_seekback(Glyph* g, int d)        { icon_seek(g, d); }
static void build_seekforward(Glyph* g, int d)     { icon_seek(g, d); }
static void build_volup(Glyph* g, int d)           { (void)d; icon_volume_up(g); }
static void build_voldown(Glyph* g, int d)         { (void)d; icon_volume_down(g); }
static void build_volmute(Glyph* g, int d)         { (void)d; icon_volume_mute(g); }
static void build_settings(Glyph* g, int d)        { (void)d; icon_settings(g); }
static void build_openext(Glyph* g, int d)         { (void)d; icon_open_externally(g); }
static void build_reload(Glyph* g, int d)          { (void)d; icon_reload(g); }
static void build_copyfilename(Glyph* g, int d)   { (void)d; icon_copy_filename(g); }
static void build_copyreference(Glyph* g, int d)  { (void)d; icon_copy_reference(g); }
static void build_movetrash(Glyph* g, int d)      { (void)d; icon_move_to_trash(g); }
static void build_close(Glyph* g, int d)          { (void)d; icon_close(g); }
static void build_app(Glyph* g, int d)           { (void)d; icon_app(g); }

/* The file names double as the resource names embedded in media-viewer.exe by
   src/app/res.rc: "cmd-<command>" for the glyphs, "app-icon" for the icon
   Windows shows for the executable. */
static const int APP_ICON_SIZES[] = { 16, 24, 32, 48, 64, 128, 256 };

static const IconDef ICONS[] = {
    { "app-icon",             "Application icon",        0, APP_ICON_SIZES, build_app      },
    { "cmd-prev",             "Previous",                0, NULL,           build_prev     },
    { "cmd-next",             "Next",                    0, NULL,           build_next     },
    { "cmd-fullscreen",       "Fullscreen",              0, NULL,           build_fs       },
    { "cmd-exit-fullscreen",  "Exit fullscreen",         0, NULL,           build_exitfs   },
    { "cmd-rename",           "Rename file",             0, NULL,           build_rename   },
    { "cmd-show-in-explorer", "Show in Explorer",        0, NULL,           build_folder   },
    { "cmd-zoom-cycle",       "Zoom: fit / fill / 100%", 0, NULL,           build_zoomcycle},
    { "cmd-zoom-in",          "Zoom in",                 0, NULL,           build_zoomin   },
    { "cmd-zoom-out",         "Zoom out",                0, NULL,           build_zoomout  },
    { "cmd-pan-left",         "Pan left",                0, NULL,           build_pan      },
    { "cmd-pan-right",        "Pan right",               1, NULL,           build_pan      },
    { "cmd-pan-up",           "Pan up",                  2, NULL,           build_pan      },
    { "cmd-pan-down",         "Pan down",                3, NULL,           build_pan      },
    { "cmd-play-pause",       "Play / pause",            0, NULL,           build_playpause},
    { "cmd-prev-frame",       "Previous frame",          0, NULL,           build_prevframe},
    { "cmd-next-frame",       "Next frame",              0, NULL,           build_nextframe},
    { "cmd-seek-back",        "Seek back",               0, NULL,           build_seekback },
    { "cmd-seek-forward",     "Seek forward",            1, NULL,           build_seekforward},
    { "cmd-volume-up",        "Volume up",               0, NULL,           build_volup    },
    { "cmd-volume-down",      "Volume down",             0, NULL,           build_voldown  },
    { "cmd-volume-mute",      "Mute / unmute",           0, NULL,           build_volmute  },
    { "cmd-settings",         "Settings...",             0, NULL,           build_settings },
    { "cmd-open-externally",  "Open in default program", 0, NULL,           build_openext  },
    { "cmd-reload",           "Reload",                  0, NULL,           build_reload   },
    { "cmd-copy-filename",    "Copy filename",           0, NULL,           build_copyfilename },
    { "cmd-copy-reference",   "Copy reference",          0, NULL,           build_copyreference  },
    { "cmd-move-to-trash",    "Move to trash",           0, NULL,           build_movetrash      },
    { "cmd-close",            "Close",                   0, NULL,           build_close    },
};

#define ICON_COUNT ((int)(sizeof(ICONS) / sizeof(ICONS[0])))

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
    PNG previews: each .ico gets a sibling .png with one cell per embedded size
    on a checkerboard, so the glyphs can be inspected as plain images.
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

static bool write_icon_png(const char* path, const Glyph* g, const int* sizes, int ns)
{
    int max = 0, W = 2 * PREVIEW_PAD, H = 2 * PREVIEW_PAD;
    for (int k = 0; k < ns; ++k) {
        if (sizes[k] > max) max = sizes[k];
        W += sizes[k] + 2 * PREVIEW_PAD;
        if (sizes[k] + 2 * PREVIEW_PAD > H) H = sizes[k] + 2 * PREVIEW_PAD;
    }

    unsigned char* sheet = (unsigned char*)malloc((size_t)W * H * 4);
    unsigned char* rgba  = (unsigned char*)malloc((size_t)max * max * 4);
    if (!sheet || !rgba) { free(sheet); free(rgba); return false; }

    fill_checker(sheet, W, H);

    int x = PREVIEW_PAD;
    for (int k = 0; k < ns; ++k) {
        int n = sizes[k];
        render_glyph(g, n, rgba);
        blit_rgba(sheet, W, x, (H - n) / 2, rgba, n);
        x += n + 2 * PREVIEW_PAD;
    }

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
