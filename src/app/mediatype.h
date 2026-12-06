#ifndef APP_MEDIATYPE_H
#define APP_MEDIATYPE_H

#include "definc.h"
//

#include <stddef.h>
#include <windows.h>

/* --------------------------------------------------------------------------
   mediatype.c - "what is this file?"

   Evidence is used in this order:
     1. the header: the first MEDIATYPE_HEAD_BYTES bytes;
     2. the extension: the table of supported extensions;
     3. the "looks like plain text" rule, when 1 and 2 say nothing.
   A conclusive header beats the extension; the plain-text rule applies only when
   neither identified the file. A binary signature is trusted only when the head
   contains a byte plain text cannot produce (SVG is exempt: SVG is text).
   -------------------------------------------------------------------------- */

#define MEDIATYPE_HEAD_BYTES 64

typedef enum MediaKind {
    KIND_UNKNOWN = 0,
    KIND_IMAGE   = 1,
    KIND_TEXT    = 2,
    KIND_VIDEO   = 3
} MediaKind;

typedef enum MediaFormat {
    FMT_UNKNOWN = 0,
    FMT_BMP,  /* bitmap                     */
    FMT_JPG,  /* jpeg                       */
    FMT_PNG,  /* png, incl. apng            */
    FMT_GIF,
    FMT_SVG,
    FMT_PSD,
    FMT_TGA,
    FMT_PPM,
    FMT_PGM,
    FMT_TXT,
    FMT_MP4,  /* mp4 / mov                  */
    FMT_MKV,
    FMT_AVI,
    FMT_FLV,
    FMT_COUNT /* number of entries + 1; used by the registry consistency check */
} MediaFormat;

/* Result of the pure header sniff. */
typedef struct HeaderProbe {
    MediaFormat format;     /* FMT_UNKNOWN when nothing conclusive was seen */
    MediaKind   kind;
    int         complete;   /* the whole minimum header was inside the head */
    int         conclusive; /* the header settles the question: a signature matched,
                            or the family was identified as unsupported */
    const char* rule;       /* which magic matched, for the error view */
} HeaderProbe;

/* The full answer: header + extension + config filtering. */
typedef struct MediaProbe {
    char*       path;        /* heap copy of the file name (owned by the probe) */
    HeaderProbe header;
    MediaFormat format;
    MediaKind   kind;
    int         from_header; /* 1 when the header, not the extension, decided */
    int         allowed;     /* the config enables this media category */
    char*       detail;      /* heap string; technical description for the error view */
    char*       extension;   /* heap string; the extension without the dot (may be "") */
} MediaProbe;

/* Pure sniff: no file I/O, works on at most MEDIATYPE_HEAD_BYTES bytes. */
HeaderProbe mediatype_probe_header(const unsigned char* head, size_t head_len);

MediaFormat mediatype_format_from_extension(const char* path);
MediaKind   mediatype_kind_of_format(MediaFormat fmt);
int         mediatype_format_is_supported(MediaFormat fmt);
const char* mediatype_format_name(MediaFormat fmt);
const char* mediatype_kind_name(MediaKind kind);

/* Combine a sniffed header with a path. Writes *out (the caller frees it with
   mediatype_probe_free); *out is zero-initialised, so a probe must be freed
   with mediatype_probe_free before mediatype_detect is called on it again.
   Returns 1 when a kind was identified. */
int  mediatype_detect(const char* path, const unsigned char* head, size_t head_len,
                      MediaProbe* out);

/* Read the head from disk and detect. 0 on a read error (util_last_error()). */
int  mediatype_probe_file(const char* path, MediaProbe* out);
void mediatype_probe_free(MediaProbe* p);

/* Config category filtering. The initial file is never filtered, so pass
   is_initial_file = 1 for the file the app was launched with. */
int mediatype_allowed(const MediaProbe* p, int is_initial_file);

/* Text for the error view; never NULL for a probe built by mediatype_detect. */
const char* mediatype_error_text(const MediaProbe* p);

#endif
