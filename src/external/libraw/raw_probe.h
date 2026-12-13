#ifndef LIBRAW_RAW_PROBE_H
#define LIBRAW_RAW_PROBE_H

/* Project patch to LibRaw (implemented in src/external/libraw/src/src/utils/
   raw_header_probe.cpp): the head bytes are zero-padded to 2048 and run through
   LibRaw's identify(); the result is true when identify() picked a decoder for
   a raw format. Returns false for a NULL or empty head. */
#include <stdbool.h>
#include <stddef.h>

bool is_raw_image_header(const unsigned char* head, size_t head_len);

#endif // LIBRAW_RAW_PROBE_H
