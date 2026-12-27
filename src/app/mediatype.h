#ifndef APP_MEDIATYPE_H
#define APP_MEDIATYPE_H

#include "definc.h"

#include <stddef.h>
#include <stdio.h>
#include <windows.h>

/* --------------------------------------------------------------------------
 * mediatype.c - "what is this file?" Evidence order: header bytes, then
 * extension, then the plain-text rule. A conclusive header beats the extension;
 * a binary signature counts only when the head holds a byte plain text cannot
 * produce (SVG is text and is exempt). doc/mediatype.md.
 * -------------------------------------------------------------------------- */

#define MEDIATYPE_HEAD_BYTES 64           /* read before the sniff starts */
#define MEDIATYPE_HEAD_PROBE_BYTES 2048   /* the most the head grows to when a
                                           * sniff needs more bytes (the raw rule) */

typedef enum MediaKind {
    KIND_UNKNOWN = 0,
    KIND_IMAGE   = 1,
    KIND_TEXT    = 2,
    KIND_VIDEO   = 3
} MediaKind;

typedef enum MediaFormat {
    FMT_UNKNOWN = 0,
    FMT_BMP,  /* bitmap */
    FMT_JPG,  /* jpeg */
    FMT_PNG,  /* png, incl. apng */
    FMT_GIF,
    FMT_SVG,
    FMT_PSD,
    FMT_TGA,
    FMT_PPM,
    FMT_PGM,
    FMT_ICO,  /* icon: one image per directory entry */
    FMT_CUR,  /* cursor: an icon directory with a hotspot */
    FMT_ANI,  /* animated cursor: RIFF/ACON of CUR frames */
    FMT_TXT,
    FMT_MP4,   /* mp4 / mov / m4v / 3gp */
    FMT_MKV,   /* mkv / webm: same EBML container */
    FMT_AVI,
    FMT_FLV,
    FMT_ASF,   /* asf / wmv */
    FMT_MPEG,  /* MPEG-1/2 program stream */
    FMT_MPEGTS,/* MPEG-2 transport stream */
    FMT_OGG,   /* Ogg carrying video */
    FMT_WEBP,  /* webp, still or animated */
    FMT_RAW,   /* camera raw: any format LibRaw identifies */
    FMT_PCX,   /* PCX: .pcx/.pcc, and .dcx, which bundles several PCX pages */
    FMT_TIFF,  /* TIFF: .tif/.tiff, one image per directory */
    FMT_JBIG,  /* JBIG: .jbg/.jbig, one bi-level or multi-plane image */
    FMT_LERC,  /* Lerc: .lerc1/.lerc2, one image per blob */
    FMT_JP2,   /* JPEG 2000: the JP2 container or a bare J2K codestream */
    FMT_JXL,   /* JPEG XL: a codestream, or a container carrying one */
    FMT_FF,    /* farbfeld: raw big-endian 16-bit RGBA */
    FMT_JXR,   /* JPEG XR: .jxr, .hdp, .wdp */
    FMT_AVIF,  /* AVIF: .avif, .avifs; still or animated, alpha optional */
    FMT_WBMP,  /* WBMP: .wbmp, a monochrome wireless bitmap */
    FMT_RAST,  /* Sun Raster: .ras/.sun/.sunras/.im1/.im8/.im24/.im32, one or more pictures */
    FMT_SGI,   /* SGI: .sgi/.rgb/.rgba/.bw/.int/.inta, one picture */
    FMT_DDS,   /* DDS: .dds, one picture, uncompressed or block-compressed */
    FMT_PDN,   /* Paint.NET: .pdn, one picture composited from its layers */
    FMT_COUNT  /* number of entries + 1; used by the registry consistency check */
} MediaFormat;

/* Result of the pure header sniff. */
typedef struct HeaderProbe {
    MediaFormat format;     /* FMT_UNKNOWN when nothing conclusive was seen */
    MediaKind   kind;
    bool        conclusive; /* the header settles the question: a signature matched,
                             * or the family was identified as unsupported */
    const char* rule;       /* [1..1] which magic matched, for the error view */
} HeaderProbe;

/* The full answer: header + extension. */
typedef struct MediaProbe {
    char*       path;        /* [0..1] [owned] heap copy of the file name */
    HeaderProbe header;
    MediaFormat format;
    MediaKind   kind;
    bool        from_header; /* true when the header, not the extension, decided */
    char*       detail;      /* [0..1] [owned] technical description for the error view */
    char*       extension;   /* [0..1] [owned] the extension without the dot (may be "") */
    FILE*       stream;      /* [0..1] [owned] the open read handle, handed to the decoder */
    unsigned char* head;     /* [0..1] [owned] heap buffer of the bytes the header
                              * sniff saw; grown through `stream` while sniffing */
    size_t      head_len;    /* how many of them there are */
} MediaProbe;

MediaFormat mediatype_format_from_extension(const char* path);
MediaKind   mediatype_kind_of_format(MediaFormat fmt);
const char* mediatype_format_name(MediaFormat fmt);
const char* mediatype_kind_name(MediaKind kind);

/* Combine a sniffed header with a path. Writes *out (the caller frees it with
 * mediatype_probe_fini); *out is zero-initialised, so a probe must be freed
 * with mediatype_probe_fini before mediatype_detect is called on it again.
 * Returns true when a kind was identified. */
bool  mediatype_detect(const char* path, const unsigned char* head, size_t head_len,
                       MediaProbe* out);

/* Read the head from disk and detect. false on a read error (util_last_error()).
 * `cfg` (config.h) decides whether the opened handle keeps the file's
 * last-access time from being refreshed. */
struct Config;
bool  mediatype_probe_file(struct Config* cfg, const char* path, MediaProbe* out);
void  mediatype_probe_fini(MediaProbe* p);

/* Text for the error view; never NULL for a probe built by mediatype_detect. */
const char* mediatype_error_text(const MediaProbe* p);


#ifndef WITHOUT_TESTS
/* The probe with the running self-test's config. */
bool  test_mediatype_probe_file(const char* path, MediaProbe* out);

/* The supported extensions, in table order: index 0..count-1, NULL beyond. */
int         test_mediatype_supported_extension_count(void);
const char* test_mediatype_supported_extension(int index);
#endif // !WITHOUT_TESTS
#endif
