#ifndef APP_DECODER_DEC_SGI_H
#define APP_DECODER_DEC_SGI_H

#include "../definc.h"

#include "../loader.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   dec_sgi.c - Silicon Graphics Image (.sgi, .rgb, .rgba, .bw, .int, .inta):
   a 512-byte big-endian header, then one picture whose planes follow one
   another (red, green, blue, alpha), each plane's scanlines bottom row first.
   Samples are 1 or 2 bytes; a 2-byte sample is scaled by 257. Storage 1 is
   run-length encoded: an offset table, a length table, then one block per
   scanline. doc/decoders/sgi.md.
   -------------------------------------------------------------------------- */

LoadStatus dec_sgi_open(ByteSource* src, const LoaderOptions* opts,
                        CancelCheckFn cancel, void* cancel_cookie,
                        LoaderCtx** ctx, LoaderInfo* info);

LoadStatus dec_sgi_first(LoaderCtx* ctx, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie);

void dec_sgi_close(LoaderCtx* ctx);

#endif
