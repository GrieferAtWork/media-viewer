#ifndef APP_DECODER_DEC_PDN_H
#define APP_DECODER_DEC_PDN_H

#include "../definc.h"

#include "../loader.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   dec_pdn.c - Paint.NET (.pdn): the ascii magic "PDN3", a length-prefixed XML
   header (whose `<thumb png="...">` is the embedded preview), a .NET
   BinaryFormatter object graph describing the layers, and after it one chunk
   stream per layer surface. Visible layers are composited bottom-up with their
   opacity and blend op. doc/decoders/pdn.md.
   -------------------------------------------------------------------------- */

LoadStatus dec_pdn_open(ByteSource* src, const LoaderOptions* opts,
                        CancelCheckFn cancel, void* cancel_cookie,
                        LoaderCtx** ctx, LoaderInfo* info);

LoadStatus dec_pdn_load(LoaderCtx* ctx, ThumbnailSinkFn sink, void* sink_cookie,
                        CancelCheckFn cancel, void* cancel_cookie);

LoadStatus dec_pdn_first(LoaderCtx* ctx, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie);

void       dec_pdn_close(LoaderCtx* ctx);

#endif
