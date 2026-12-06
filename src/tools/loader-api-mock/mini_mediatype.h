#ifndef MINI_MEDIATYPE_H
#define MINI_MEDIATYPE_H

/* Stand-in for src/app/mediatype.h so the mock compiles on its own. */

typedef enum MediaKind {
    KIND_UNKNOWN = 0,
    KIND_IMAGE,
    KIND_VIDEO,
    KIND_TEXT
} MediaKind;

typedef enum MediaFormat {
    FMT_UNKNOWN = 0,
    FMT_BMP,
    FMT_JPG,
    FMT_PNG,
    FMT_GIF,
    FMT_SVG,
    FMT_TXT,
    FMT_MP4,
    FMT_MOCK,          /* the mock's animated container */
    FMT_MOCK_STILL,   /* the mock's single-frame container */
    FMT_MOCK_VECTOR,  /* the mock's "svg-like" raster-on-demand container */
    FMT_COUNT
} MediaFormat;

typedef struct MediaProbe {
    MediaFormat format;
    MediaKind   kind;
    const char* error;      /* [0..1] NULL when the probe succeeded */
} MediaProbe;

static MediaKind mock_kind_of(MediaFormat f)
{
    switch (f) {
        case FMT_TXT:         return KIND_TEXT;
        case FMT_MP4:         return KIND_VIDEO;
        case FMT_UNKNOWN:     return KIND_UNKNOWN;
        default:              return KIND_IMAGE;
    }
}

#endif
