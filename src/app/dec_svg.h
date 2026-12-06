#ifndef APP_DEC_SVG_H
#define APP_DEC_SVG_H

#include "definc.h"
//

#include "loader.h"
#include "image.h"
#include "mediatype.h"

/* dec_svg.c - the SVG handler: nanosvg parses the whole file in open, every
   paint rasterizes the region it is about to show. There is no frame path. */

/* Device pixels the nanosvg rasterizer addresses: its edges are held in an
   `int` counting 1024ths of a pixel, so a displayed side beyond this overflows.
   The zoom of a vector item is capped by it (see doc/transform.md). */
#define SVG_RASTERIZER_RANGE (1 << 20)

LoadStatus dec_svg_open (ByteSource* src, const LoaderOptions* opts,
                         CancelCheckFn cancel, void* cancel_cookie,
                         LoaderCtx** ctx, LoaderInfo* info);

LoadStatus dec_svg_raster(const LoaderCtx* ctx, Image* out, const RasterRequest* req,
                          CancelCheckFn cancel, void* cancel_cookie);

void     dec_svg_close  (LoaderCtx* ctx);


#ifndef WITHOUT_TESTS
/* Pixel buffers the handler has allocated for rasters since it was wired up,
   and the size of the raster it produced last. */
long long test_svg_raster_alloc_count(void);
void      test_svg_last_raster_size(int* w, int* h);
#endif // !WITHOUT_TESTS
#endif
