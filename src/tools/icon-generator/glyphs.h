/* glyphs.h - the vector geometry of every icon the generator draws.
   Coordinates live on a 16 x 16 grid, x right, y down. icon-generator.c
   rasterises these primitives into the .ico and .png files. */

#ifndef TOOLS_ICON_GENERATOR_GLYPHS_H
#define TOOLS_ICON_GENERATOR_GLYPHS_H

#include <stdbool.h>

#define GRID 16.0
#define PI   3.14159265358979323846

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

/* One icon to write: its file stem, the label printed while generating, the
   direction argument its builder takes and the sizes to embed. */
typedef struct IconDef {
    const char*  name;
    const char*  label;
    int          dir;          /* used by the directional glyphs */
    const int*   sizes;        /* NULL: the default ladder */
    void         (*build)(Glyph*, int);
} IconDef;

extern const IconDef ICONS[];
extern const int     ICON_COUNT;

#endif
