#ifndef APP_LOADER_H
#define APP_LOADER_H

#include "definc.h"
//

#include <stddef.h>
#include "mediatype.h"

/* --------------------------------------------------------------------------
   loader.c - the handler registry (Phase 3).

   A handler is exactly one struct: the formats it covers plus its
   capabilities. Routing a media item to a decoder is a table lookup, so
   supporting a new format means adding one struct to g_loaders[] - no other
   code has to change. There is one handler per library entry point: stb is
   split per format, because its capabilities differ per decoder (jpg carries
   an EXIF thumbnail, bmp does not).

   The open / load_frame / close entry points are NULL for handlers whose
   decoder is not compiled in yet: stb formats and libpng decode today,
   gif, nanosvg, text and FFmpeg arrive with their own phases. The routing and
   the capability flags are already in effect: the loader thread dispatches on
   them, and the zoom, preloading and streaming rules read them.
   -------------------------------------------------------------------------- */

#define LOADER_FORMATS_PER_HANDLER 8

typedef struct LoaderCtx LoaderCtx;   /* opaque: each decoder defines its own state */

typedef int  (*LoaderOpenFn)(const char* path, const MediaProbe* probe, LoaderCtx** ctx);
/* load_frame writes a heap-allocated RGBA buffer (w*h*4) into *rgba; the
   caller frees it. There is no frame index: how frames are addressed is an
   animation decision, and no animation API is defined before Phase 8. */
typedef int  (*LoaderFrameFn)(LoaderCtx* ctx, unsigned char** rgba, int* w, int* h);
typedef void (*LoaderCloseFn)(LoaderCtx* ctx);

typedef struct Loader {
    const char*  name;                  /* the library the handler wraps */
    MediaKind    kind;
    MediaFormat  formats[LOADER_FORMATS_PER_HANDLER]; /* FMT_UNKNOWN terminated */

    int supports_animation;             /* the format can carry more than one frame */
    int supports_thumbnail;             /* an embedded thumbnail/poster can be shown early */
    int rasterize_at_zoom;              /* svg: raster produced per render, never cached */
    int keep_full_resolution;           /* fast pan/zoom keeps the native-resolution image */
    int preloadable;                    /* may be pre-loaded into memory (images only) */

    LoaderOpenFn  open;
    LoaderFrameFn load_frame;
    LoaderCloseFn close;
} Loader;

int           loader_count(void);
const Loader* loader_at(int index);
const Loader* loader_find_format(MediaFormat fmt);
const Loader* loader_find_kind(MediaKind kind);      /* first handler for a kind */
const Loader* loader_for_probe(const MediaProbe* p); /* the handler this item routes to */

int           loader_decoder_ready(const Loader* l);      /* decoder wired up yet? */
int           loader_formats_covered(void);               /* formats claimed by the table */
int           loader_registry_consistent(void);           /* 1: no gaps, no double claims */

#endif
