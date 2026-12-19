#ifndef APP_DECODER_DEC_TXT_H
#define APP_DECODER_DEC_TXT_H

#include "../definc.h"

#include "../loader.h"

/* --------------------------------------------------------------------------
   dec_txt.c - reads the whole stream as one UTF-8 document with LF endings.
   Encoding comes from a BOM, otherwise the NUL pattern, otherwise CP1252;
   invalid code points become U+FFFD. The document may contain NUL bytes: len
   bounds it, not a terminator. doc/decoders/txt.md.
   -------------------------------------------------------------------------- */

/* Read the stream into *out, which then owns its heap buffer. */
LoadStatus dec_txt_read(ByteSource* src, TextDoc* out,
                        CancelCheckFn cancel, void* cancel_cookie);

#endif
