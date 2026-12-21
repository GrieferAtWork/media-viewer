#ifndef APP_DECODER_DEC_PSD_H
#define APP_DECODER_DEC_PSD_H

#include "../definc.h"

#include "../loader.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   dec_psd.c - Photoshop documents (.psd and .psb): the "8BPS" header, the
   layer and mask section and the flattened composite, read through libopenpsd.
   The document's own layer visibility is replaced by the one the caller passes
   in FrameInfo and the picture is composited bottom-up. doc/decoders/psd.md.
   -------------------------------------------------------------------------- */

LoadStatus dec_psd_open(ByteSource* src, const LoaderOptions* opts,
                        CancelCheckFn cancel, void* cancel_cookie,
                        LoaderCtx** ctx, LoaderInfo* info);

LoadStatus dec_psd_load(LoaderCtx* ctx, ThumbnailSinkFn sink, void* sink_cookie,
                        CancelCheckFn cancel, void* cancel_cookie);

LoadStatus dec_psd_first(LoaderCtx* ctx, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie);

void       dec_psd_close(LoaderCtx* ctx);

#endif
