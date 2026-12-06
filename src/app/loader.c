#include "definc.h"
//

#include <stddef.h>
#include <string.h>

#include "loader.h"
#include "mediatype.h"

/* --------------------------------------------------------------------------
   One struct per handler. This table is the whole loader: routing, capability
   flags and the "which formats exist" answer all come from it. stb is split
   into one handler per decoder, so a capability never has to be shared by
   formats that do not actually have it.
   -------------------------------------------------------------------------- */

static const Loader g_loaders[] = {
    /* name          kind        formats                     anim thumb raster fullres preload */
    { "stb bmp",     KIND_IMAGE, { FMT_BMP,  FMT_UNKNOWN },
      0, 0, 0, 1, 1, NULL, NULL, NULL },

    { "stb jpg",     KIND_IMAGE, { FMT_JPG,  FMT_UNKNOWN },
      0, 1, 0, 1, 1, NULL, NULL, NULL },   /* EXIF thumbnail */

    { "stb tga",     KIND_IMAGE, { FMT_TGA,  FMT_UNKNOWN },
      0, 0, 0, 1, 1, NULL, NULL, NULL },

    { "stb psd",     KIND_IMAGE, { FMT_PSD,  FMT_UNKNOWN },
      0, 1, 0, 1, 1, NULL, NULL, NULL },   /* embedded PSD thumbnail */

    { "stb ppm",     KIND_IMAGE, { FMT_PPM,  FMT_UNKNOWN },
      0, 0, 0, 1, 1, NULL, NULL, NULL },

    { "stb pgm",     KIND_IMAGE, { FMT_PGM,  FMT_UNKNOWN },
      0, 0, 0, 1, 1, NULL, NULL, NULL },

    { "libpng",      KIND_IMAGE, { FMT_PNG,  FMT_UNKNOWN },
      1, 0, 0, 1, 1, NULL, NULL, NULL },

    { "stb gif",     KIND_IMAGE, { FMT_GIF,  FMT_UNKNOWN },
      1, 0, 0, 1, 1, NULL, NULL, NULL },

    { "nanosvg",     KIND_IMAGE, { FMT_SVG,  FMT_UNKNOWN },
      0, 0, 1, 0, 0, NULL, NULL, NULL },

    { "ffmpeg",      KIND_VIDEO, { FMT_MP4, FMT_MKV, FMT_AVI, FMT_FLV, FMT_UNKNOWN },
      1, 1, 0, 0, 0, NULL, NULL, NULL },

    { "gdi textbox", KIND_TEXT,  { FMT_TXT,  FMT_UNKNOWN },
      0, 0, 0, 0, 0, NULL, NULL, NULL }
};

static const int g_loader_count = (int)(sizeof(g_loaders) / sizeof(g_loaders[0]));

int loader_count(void) { return g_loader_count; }

const Loader* loader_at(int index)
{
    if (index < 0 || index >= g_loader_count) return NULL;
    return &g_loaders[index];
}

const Loader* loader_find_format(MediaFormat fmt)
{
    if (fmt == FMT_UNKNOWN) return NULL;

    for (int i = 0; i < g_loader_count; ++i) {
        const Loader* l = &g_loaders[i];
        for (int j = 0; j < LOADER_FORMATS_PER_HANDLER; ++j) {
            if (l->formats[j] == FMT_UNKNOWN) break;
            if (l->formats[j] == fmt) return l;
        }
    }
    return NULL;
}

const Loader* loader_find_kind(MediaKind kind)
{
    for (int i = 0; i < g_loader_count; ++i)
        if (g_loaders[i].kind == kind) return &g_loaders[i];
    return NULL;
}

const Loader* loader_for_probe(const MediaProbe* p)
{
    if (!p) return NULL;
    return loader_find_format(p->format);
}

int loader_decoder_ready(const Loader* l)
{
    return l && l->open && l->load_frame && l->close;
}

int loader_formats_covered(void)
{
    int seen[FMT_COUNT];
    memset(seen, 0, sizeof(seen));

    for (int i = 0; i < g_loader_count; ++i) {
        const Loader* l = &g_loaders[i];
        for (int j = 0; j < LOADER_FORMATS_PER_HANDLER; ++j) {
            MediaFormat f = l->formats[j];
            if (f == FMT_UNKNOWN) break;
            if (f > FMT_UNKNOWN && f < FMT_COUNT) ++seen[f];
        }
    }

    int n = 0;
    for (int f = 1; f < FMT_COUNT; ++f)
        if (seen[f]) ++n;
    return n;
}

/* The registry is consistent when every supported format is claimed by
   exactly one handler and every handler's kind matches the kinds of the
   formats it claims. A gap or a double claim is a bug in the table. */
int loader_registry_consistent(void)
{
    int claims[FMT_COUNT];
    memset(claims, 0, sizeof(claims));

    for (int i = 0; i < g_loader_count; ++i) {
        const Loader* l = &g_loaders[i];
        int claimed = 0;

        for (int j = 0; j < LOADER_FORMATS_PER_HANDLER; ++j) {
            MediaFormat f = l->formats[j];
            if (f == FMT_UNKNOWN) break;
            if (f <= FMT_UNKNOWN || f >= FMT_COUNT) return 0;
            if (mediatype_kind_of_format(f) != l->kind) return 0;
            ++claims[f];
            ++claimed;
        }
        if (claimed == 0) return 0;
    }

    for (int f = 1; f < FMT_COUNT; ++f) {
        if (!mediatype_format_is_supported((MediaFormat)f)) {
            if (claims[f]) return 0;   /* a handler claims a format nothing detects */
            continue;
        }
        if (claims[f] != 1) return 0;  /* gap or double claim */
    }
    return 1;
}
