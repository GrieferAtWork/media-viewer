#ifndef APP_DEC_TXT_H
#define APP_DEC_TXT_H

#include "definc.h"
//

#include "loader.h"

/* --------------------------------------------------------------------------
   dec_txt.c - the text handler.

   The whole stream is read and turned into one UTF-8 document with LF line
   endings. The encoding is taken from a BOM, otherwise from the shape the NUL
   bytes make, otherwise CP1252. Code points that make no sense in their
   encoding become U+FFFD.

   The document may contain NUL bytes: `len`, not a terminator, bounds it.
   -------------------------------------------------------------------------- */

/* Read the stream into *out, which then owns its heap buffer. */
LoadStatus dec_txt_read(ByteSource* src, TextDoc* out,
                        CancelCheckFn cancel, void* cancel_cookie);

#endif
