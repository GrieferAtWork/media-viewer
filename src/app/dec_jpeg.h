#ifndef APP_DEC_JPEG_H
#define APP_DEC_JPEG_H

#include "definc.h"
//

#include "loader.h"

/* --------------------------------------------------------------------------
   dec_jpeg.c - JPEG through libjpeg (the libjpeg-turbo static build).

   The decoder always produces 8-bit BGRA: libjpeg decodes into its own output
   space - one channel for a grayscale source, three for RGB or YCbCr, four for
   CMYK - and each row is widened to four bytes per pixel before it reaches the
   image. `open` reads the header - size only, a JPEG has a single frame - and
   keeps the decompressor on the byte source; `load` and `first` decode that
   stream. A handle that cannot be re-wound is read in one pass.
   -------------------------------------------------------------------------- */

LoadStatus dec_jpeg_open(ByteSource* src, const LoaderOptions* opts,
                         CancelCheckFn cancel, void* cancel_cookie,
                         LoaderCtx** ctx, LoaderInfo* info);

LoadStatus dec_jpeg_load(LoaderCtx* ctx, ThumbnailSinkFn sink, void* sink_cookie,
                         CancelCheckFn cancel, void* cancel_cookie);

LoadStatus dec_jpeg_first(LoaderCtx* ctx, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie);

void       dec_jpeg_close(LoaderCtx* ctx);

#endif
