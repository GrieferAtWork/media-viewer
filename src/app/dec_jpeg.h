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
   keeps the decompressor on the FILE handle; `load` and `first` decode that
   stream.
   -------------------------------------------------------------------------- */

LoadStatus dec_jpeg_open(const char* path, const MediaProbe* probe,
                         const LoaderOptions* opts,
                         CancelCheckFn cancel, void* cancel_cookie,
                         LoaderCtx** ctx, LoaderInfo* info);

LoadStatus dec_jpeg_load(LoaderCtx* ctx, ThumbnailSinkFn sink, void* sink_cookie,
                         CancelCheckFn cancel, void* cancel_cookie);

LoadStatus dec_jpeg_first(LoaderCtx* ctx, Image* out, bool last_call, FrameInfo* info,
                          CancelCheckFn cancel, void* cancel_cookie);

void       dec_jpeg_close(LoaderCtx* ctx);

#endif
