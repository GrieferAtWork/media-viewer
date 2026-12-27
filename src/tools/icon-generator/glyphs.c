/* glyphs.c - the primitives and the glyph of every icon embedded by
 * src/app/res.rc. Glyphs sit inside the 16-unit grid with a comfortable
 * margin: 2.0 unit strokes for the main lines, 1.5-1.7 for detail. Each
 * primitive starts as white ink; the application icon tints its parts. */

#include <string.h>
#include <math.h>

#include "glyphs.h"

/* ---------------------------------------------------------------------------
 * Primitive builders. Coordinates are grid units, x right, y down.
 * --------------------------------------------------------------------------- */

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
 * the head's base, so its round cap cannot blunt the point. */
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
 * The glyphs
 * --------------------------------------------------------------------------- */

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

static void icon_enter_fullscreen(Glyph* g)
{
    /* Four arrows diverging towards the corners of the monitor. */
    g_arrow(g, 7.0, 7.0, 2.4, 2.4, 1.9);
    g_arrow(g, 9.0, 7.0, 13.6, 2.4, 1.9);
    g_arrow(g, 9.0, 9.0, 13.6, 13.6, 1.9);
    g_arrow(g, 7.0, 9.0, 2.4, 13.6, 1.9);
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
     * upper right. `u` runs along the axis, `n` perpendicular to it; every part
     * is built from the axis. The gaps between the parts make it read as a
     * pencil. */
    const double ax = 2.4,  ay = 12.0;             /* the tip */
    const double ux = 0.7071, uy = -0.7071;        /* tip -> eraser */
    const double nx = 0.7071, ny = 0.7071;         /* across the pencil */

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

    g_seg(g, 2.2, 13.4, 10.4, 13.4, 1.4);          /* the line it writes on */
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
     * faces the handle, so the two never overlap. */
    double cx = 6.9, cy = 6.9, ar = 6.0;
    g_ring(g, cx, cy, 3.2, 1.8);
    g_seg(g, 9.2, 9.2, 13.4, 13.4, 2.0);

    g_arc(g, cx, cy, ar, 15.0, -300.0, 1.6);

    double end = 75.0 * PI / 180.0;
    double ex = cx + ar * cos(end), ey = cy + ar * sin(end);
    double tx = sin(end), ty = -cos(end);      /* direction of travel */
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

/* The zoom rules: the outlined square is the display area, the solid shape inside
 * it the media as that rule displays it. */
static void g_pane(Glyph* g)
{
    g_rect_outline(g, 2.2, 2.2, 11.6, 11.6, 1.2, 1.5);
}

static void icon_zoom_auto(Glyph* g)
{
    /* Auto-fit: the area and the letter A - fit, never below the media's own
     * pixels. */
    g_pane(g);
    g_seg(g, 4.8, 11.2, 8.0, 4.6, 1.7);
    g_seg(g, 8.0, 4.6, 11.2, 11.2, 1.7);
    g_seg(g, 5.6, 9.2, 10.4, 9.2, 1.3);
}

static void icon_zoom_fit(Glyph* g)
{
    g_rect(g, 3.4, 5.6, 9.2, 4.8, 0.6);         /* whole media inside, bars above
                                                 * and below */
    g_pane(g);
}

static void icon_zoom_fill(Glyph* g)
{
    g_rect(g, 3.4, 3.4, 9.2, 9.2, 0.6);         /* the media covers the area */
    g_pane(g);
}

static void icon_zoom_hundred(Glyph* g)
{
    /* "100" inside the area: the media at its own pixels. */
    g_pane(g);
    g_rect(g, 3.6, 6.4, 1.2, 3.3, 0.2);     /* the one, with its flag */
    g_seg(g, 3.6, 7.2, 4.35, 6.3, 0.7);
    g_ring(g, 7.0, 8.05, 1.25, 0.8);        /* the two zeros */
    g_ring(g, 10.95, 8.05, 1.25, 0.8);
}

static void icon_zoom_custom(Glyph* g)
{
    /* A percent sign inside the area: a level the wheel or +/- set. */
    g_pane(g);
    g_disc(g, 5.0, 5.2, 1.1);
    g_disc(g, 11.0, 10.8, 1.1);
    g_seg(g, 11.6, 4.4, 4.4, 11.6, 1.0);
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

/* The four-way pan arrow: a cross with a head on each end. */
static void icon_pan_all(Glyph* g)
{
    g_seg(g, 5.2, 8.0, 10.8, 8.0, 2.0);          /* the cross */
    g_seg(g, 8.0, 5.2, 8.0, 10.8, 2.0);

    g_arrow(g, 8.0, 8.0, 8.0,  2.4, 1.6);
    g_arrow(g, 8.0, 8.0, 8.0, 13.6, 1.6);
    g_arrow(g, 8.0, 8.0,  2.4, 8.0, 1.6);
    g_arrow(g, 8.0, 8.0, 13.6, 8.0, 1.6);
}

static void icon_play_pause(Glyph* g)
{
    static const double tri[] = { 2.4, 3.4, 9.4, 8.0, 2.4, 12.6 };
    g_poly(g, tri, 3);
    g_rect(g, 10.4, 3.4, 2.2, 9.2, 0.8);
    g_rect(g, 13.4, 3.4, 2.2, 9.2, 0.8);
}

/* The run started: a triangle pointing right, its point at the middle height. */
static void icon_play(Glyph* g)
{
    static const double tri[] = { 3.0, 3.4, 13.0, 8.0, 3.0, 12.6 };
    g_poly(g, tri, 3);
}

/* The run stopped: two bars, one on each side of the middle. */
static void icon_pause(Glyph* g)
{
    g_rect(g, 3.4, 3.4, 2.6, 9.2, 0.8);
    g_rect(g, 10.0, 3.4, 2.6, 9.2, 0.8);
}

/* One frame stepped across the frame boundary: a solid bar standing for the
 * frame edge, a solid triangle pointing at it. */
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
 * back glyph is the forward one mirrored in the middle of the grid. */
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
     * teeth are short, wide trapezoids, so the notches between them stay
     * readable even at 16 px. */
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
 * corner is folded back. */
static void icon_copy_filename(Glyph* g)
{
    g_rect_outline(g, 2.0, 2.2, 8.0, 10.2, 1.2, 1.5);

    static const double copy[] = {
        6.4, 4.6, 11.6, 4.6, 14.0, 7.0, 14.0, 13.8, 6.4, 13.8
    };
    g_poly(g, copy, 5);
}

/* Quote marks and the colon that introduces a position. Each quote is one
 * stroked path of even width, so the tail flows out of the bar instead of
 * meeting it as a thinner separate stroke. */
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
    g_path(g, handle, 4, 1.3);                  /* the handle */
    g_seg(g, 3.6, 3.6, 12.4, 3.6, 1.6);         /* the lid */

    g_seg(g, 4.4, 3.8, 5.4, 13.4, 1.5);         /* the sides */
    g_seg(g, 11.6, 3.8, 10.6, 13.4, 1.5);
    g_seg(g, 5.4, 13.4, 10.6, 13.4, 1.5);       /* the base */

    g_seg(g, 6.8, 5.8, 7.0, 11.0, 1.1);         /* the ribs */
    g_seg(g, 9.2, 5.8, 9.0, 11.0, 1.1);
}

static void icon_reload(Glyph* g)
{
    /* One arrow turning almost a full circle. The head sits on the end of the
     * arc, pointing along the direction of travel into the gap. */
    double cx = 8.0, cy = 8.0, ar = 5.4;
    g_arc(g, cx, cy, ar, 70.0, -300.0, 1.8);

    double end = (70.0 - 300.0) * PI / 180.0;   /* the arc's end */
    double ex = cx + ar * cos(end), ey = cy + ar * sin(end);
    double tx = sin(end), ty = -cos(end);        /* direction of travel */
    double nx = -ty, ny = tx;                    /* across the head */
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
 * The application icon: a dark bezelled panel split like the split-screen layout -
 * left half a picture (sun above mountains), right half text lines above a play
 * triangle. Amber = light, teal = content, pale grey = text, orange = playing.
 * --------------------------------------------------------------------------- */

static void icon_app(Glyph* g)
{
    g_rect(g, 0.6, 0.6, 14.8, 14.8, 3.0);          /* the bezel */
    g_ink(g, 0x2E, 0x3E, 0x52);
    g_rect(g, 1.8, 1.8, 12.4, 12.4, 2.0);          /* the display */
    g_ink(g, 0x11, 0x18, 0x22);

    g_seg(g, 8.0, 2.4, 8.0, 13.6, 0.7);            /* the separator */
    g_ink(g, 0x3A, 0x4A, 0x5E);

    g_disc(g, 4.4, 4.6, 1.6);                      /* the sun */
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

/* Three sheets stacked: the layers of a picture. */
static void icon_layers(Glyph* g)
{
    g_rect_outline(g, 2.4, 2.0, 11.2, 3.4, 0.8, 1.4);
    g_rect_outline(g, 2.4, 6.3, 11.2, 3.4, 0.8, 1.4);
    g_rect_outline(g, 2.4, 10.6, 11.2, 3.4, 0.8, 1.4);
}

/* The mark of a layer that is painted: a tick. */
static void icon_layer_on(Glyph* g)
{
    static const double tick[] = { 3.4, 8.4, 6.8, 11.8, 12.8, 4.4 };
    g_path(g, tick, 3, 2.2);
}

/* The mark of a layer selection that differs from the file's own: a solid disc
 * tangent to the top and right edges of the grid, drawn over another glyph. */
static void icon_layer_mark(Glyph* g)
{
    g_disc(g, 11.3, 4.7, 4.68);
    g_ink(g, 0x2F, 0x6F, 0xD0);
}

/* Every builder takes the direction argument, so the table is uniform. */
static void build_prev(Glyph* g, int d)             { (void)d; icon_prev(g); }
static void build_next(Glyph* g, int d)            { (void)d; icon_next(g); }
static void build_fs(Glyph* g, int d)              { (void)d; icon_fullscreen(g); }
static void build_enterfs(Glyph* g, int d)         { (void)d; icon_enter_fullscreen(g); }
static void build_exitfs(Glyph* g, int d)          { (void)d; icon_exit_fullscreen(g); }
static void build_rename(Glyph* g, int d)          { (void)d; icon_rename(g); }
static void build_folder(Glyph* g, int d)          { (void)d; icon_folder(g); }
static void build_zoomcycle(Glyph* g, int d)       { (void)d; icon_zoom_cycle(g); }
static void build_zoomauto(Glyph* g, int d)        { (void)d; icon_zoom_auto(g); }
static void build_zoomfit(Glyph* g, int d)         { (void)d; icon_zoom_fit(g); }
static void build_zoomfill(Glyph* g, int d)        { (void)d; icon_zoom_fill(g); }
static void build_zoomhundred(Glyph* g, int d)     { (void)d; icon_zoom_hundred(g); }
static void build_zoomcustom(Glyph* g, int d)      { (void)d; icon_zoom_custom(g); }
static void build_zoomin(Glyph* g, int d)          { (void)d; icon_zoom_in(g); }
static void build_zoomout(Glyph* g, int d)         { (void)d; icon_zoom_out(g); }
static void build_pan(Glyph* g, int d)             { icon_pan(g, d); }
static void build_panall(Glyph* g, int d)         { (void)d; icon_pan_all(g); }
static void build_playpause(Glyph* g, int d)       { (void)d; icon_play_pause(g); }
static void build_play(Glyph* g, int d)            { (void)d; icon_play(g); }
static void build_pause(Glyph* g, int d)           { (void)d; icon_pause(g); }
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
static void build_copyfilename(Glyph* g, int d)    { (void)d; icon_copy_filename(g); }
static void build_copyreference(Glyph* g, int d)   { (void)d; icon_copy_reference(g); }
static void build_movetrash(Glyph* g, int d)       { (void)d; icon_move_to_trash(g); }
static void build_close(Glyph* g, int d)           { (void)d; icon_close(g); }
static void build_layers(Glyph* g, int d)          { (void)d; icon_layers(g); }
static void build_layeron(Glyph* g, int d)         { (void)d; icon_layer_on(g); }
static void build_layermark(Glyph* g, int d)       { (void)d; icon_layer_mark(g); }
static void build_app(Glyph* g, int d)             { (void)d; icon_app(g); }

/* The file names double as the resource names embedded in media-viewer.exe by
 * src/app/res.rc: "cmd-<command>" for the glyphs, "app-icon" for the icon
 * Windows shows for the executable. */
static const int APP_ICON_SIZES[] = { 16, 24, 32, 48, 64, 128, 256 };

const IconDef ICONS[] = {
    { "app-icon",             "Application icon",        0, APP_ICON_SIZES, build_app      },
    { "cmd-prev",             "Previous",                0, NULL,           build_prev     },
    { "cmd-next",             "Next",                    0, NULL,           build_next     },
    { "cmd-fullscreen",       "Fullscreen",              0, NULL,           build_fs       },
    { "cmd-enter-fullscreen", "Enter fullscreen",        0, NULL,           build_enterfs  },
    { "cmd-exit-fullscreen",  "Exit fullscreen",         0, NULL,           build_exitfs   },
    { "cmd-rename",           "Rename file",             0, NULL,           build_rename   },
    { "cmd-show-in-explorer", "Show in Explorer",        0, NULL,           build_folder   },
    { "cmd-zoom-cycle",       "Zoom: fit / fill / 100%", 0, NULL,           build_zoomcycle},
    { "cmd-zoom-auto",        "Zoom: auto-fit",          0, NULL,           build_zoomauto },
    { "cmd-zoom-fit",         "Zoom: fit",               0, NULL,           build_zoomfit  },
    { "cmd-zoom-fill",        "Zoom: fill",              0, NULL,           build_zoomfill },
    { "cmd-zoom-hundred",     "Zoom: 100%",              0, NULL,           build_zoomhundred},
    { "cmd-zoom-custom",      "Zoom: custom level",      0, NULL,           build_zoomcustom},
    { "cmd-zoom-in",          "Zoom in",                 0, NULL,           build_zoomin   },
    { "cmd-zoom-out",         "Zoom out",                0, NULL,           build_zoomout  },
    { "cmd-pan-left",         "Pan left",                0, NULL,           build_pan      },
    { "cmd-pan-right",        "Pan right",               1, NULL,           build_pan      },
    { "cmd-pan-up",           "Pan up",                  2, NULL,           build_pan      },
    { "cmd-pan-down",         "Pan down",                3, NULL,           build_pan      },
    { "cmd-pan",              "Pan (four-way arrow)",    0, NULL,           build_panall   },
    { "cmd-play-pause",       "Play / pause",            0, NULL,           build_playpause},
    { "cmd-play",             "Play",                    0, NULL,           build_play     },
    { "cmd-pause",            "Pause",                   0, NULL,           build_pause    },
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
    { "cmd-layers",           "Layers",                  0, NULL,           build_layers   },
    { "cmd-layer-on",         "Layer shown",             0, NULL,           build_layeron  },
    { "cmd-layer-mark",       "Layer mark",              0, NULL,           build_layermark},
};

const int ICON_COUNT = (int)(sizeof(ICONS) / sizeof(ICONS[0]));
