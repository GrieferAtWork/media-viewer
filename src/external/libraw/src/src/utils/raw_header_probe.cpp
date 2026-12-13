/* -*- C++ -*-
 *
 * Header-only raw probe (project patch, not upstream LibRaw).
 *
 * is_raw_image_header() hands the head bytes to identify() through a buffer
 * datastream. identify() clears load_raw before matching and sets it only for a
 * family it can decode, so a recognised raw format leaves load_raw non-NULL.
 * load_raw is a private member of LibRaw, so this translation unit opens the
 * class to reach it; nothing else in the file touches internals.
 */

#include <cstddef>
#include <cstring>

#define protected public
#include "../../libraw/libraw.h"
#undef protected

/* identify() insists on 64 readable bytes and parses the metadata tables that
   follow the magic; a shorter head is zero padded. */
#define LIBRAW_PROBE_MAX_HEAD 2048

extern "C" bool is_raw_image_header(const unsigned char *head, size_t head_len)
{
    if (!head || head_len == 0)
        return false;

    static const size_t want = LIBRAW_PROBE_MAX_HEAD;
    unsigned char buf[LIBRAW_PROBE_MAX_HEAD];
    memset(buf, 0, sizeof buf);
    memcpy(buf, head, head_len > want ? want : head_len);

    LibRaw ip;
    ip.open_buffer(buf, want);
    return ip.load_raw != 0;
}
