#ifndef APP_DECODER_DEC_DDS_H
#define APP_DECODER_DEC_DDS_H

#include "../definc.h"

#include "../loader.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   dec_dds.c - DirectDraw Surface (.dds): the magic "DDS ", a 124-byte header
   and the pixels of the top level. Uncompressed pixels are read through the
   channel masks of the pixel format; "DXT1".."DXT5" and the DX10 header's BC1,
   BC2 and BC3 codes are decoded as 4x4 blocks. doc/decoders/dds.md.
   -------------------------------------------------------------------------- */

LoadStatus dec_dds_open(ByteSource* src, const LoaderOptions* opts,
                        CancelCheckFn cancel, void* cancel_cookie,
                        LoaderCtx** ctx, LoaderInfo* info);

LoadStatus dec_dds_first(LoaderCtx* ctx, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie);

void dec_dds_close(LoaderCtx* ctx);

#endif
