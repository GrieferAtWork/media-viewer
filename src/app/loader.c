#include "definc.h"

#include <stddef.h>
#include <string.h>

#include "loader.h"
#include "image.h"
#include "mediatype.h"
#include "decoder/dec_stb.h"
#include "decoder/dec_png.h"
#include "decoder/dec_webp.h"
#include "decoder/dec_jpeg.h"
#include "decoder/dec_gif.h"
#include "decoder/dec_ico.h"
#include "decoder/dec_ani.h"
#include "decoder/dec_raw.h"
#include "decoder/dec_pcx.h"
#include "decoder/dec_tiff.h"
#include "decoder/dec_jbig.h"
#include "decoder/dec_lerc.h"
#include "decoder/dec_j2k.h"
#include "decoder/dec_jxl.h"
#include "decoder/dec_ff.h"
#include "decoder/dec_jxr.h"
#include "decoder/dec_avif.h"
#include "decoder/dec_wbmp.h"
#include "decoder/dec_rast.h"
#include "decoder/dec_sgi.h"
#include "decoder/dec_dds.h"
#include "decoder/dec_pdn.h"
#include "decoder/dec_psd.h"
#include "decoder/dec_svg.h"
#include "decoder/dec_txt.h"

/* --------------------------------------------------------------------------
   One struct per handler: this table is the whole loader - routing, which formats
   exist, the entry points, and the capabilities no entry point expresses. Capability
   is which pointers are present plus the bits in `caps`. A handler with no decoder
   compiled in has NULL entry points and the media engine shows a technical message
   instead of pixels. doc/loader.md.
   -------------------------------------------------------------------------- */

static const Loader g_loaders[] = {
    /* name        kind        formats              caps             open          load          first         next  seek  raster text  close */
    { "stb bmp",   KIND_IMAGE, { FMT_BMP,  FMT_UNKNOWN },      0,
      dec_stb_open, dec_stb_load, dec_stb_first, NULL, NULL, NULL, NULL, dec_stb_close },

    { "libjpeg jpg", KIND_IMAGE, { FMT_JPG,  FMT_UNKNOWN },    0,
      dec_jpeg_open, dec_jpeg_load, dec_jpeg_first, NULL, NULL, NULL, NULL, dec_jpeg_close },

    { "stb tga",   KIND_IMAGE, { FMT_TGA,  FMT_UNKNOWN },      0,
      dec_stb_open, dec_stb_load, dec_stb_first, NULL, NULL, NULL, NULL, dec_stb_close },

    { "openpsd psd", KIND_IMAGE, { FMT_PSD,  FMT_UNKNOWN },    LOADER_CAP_LAYERS,
      dec_psd_open, dec_psd_load, dec_psd_first, NULL, NULL, NULL, NULL, dec_psd_close },

    { "stb ppm",   KIND_IMAGE, { FMT_PPM,  FMT_UNKNOWN },      0,
      dec_stb_open, dec_stb_load, dec_stb_first, NULL, NULL, NULL, NULL, dec_stb_close },

    { "stb pgm",   KIND_IMAGE, { FMT_PGM,  FMT_UNKNOWN },      0,
      dec_stb_open, dec_stb_load, dec_stb_first, NULL, NULL, NULL, NULL, dec_stb_close },

    { "libpng",    KIND_IMAGE, { FMT_PNG,  FMT_UNKNOWN },      0,
      dec_png_open, dec_png_load, dec_png_first, dec_png_next, dec_png_seek, NULL, NULL, dec_png_close },

    { "libwebp",   KIND_IMAGE, { FMT_WEBP, FMT_UNKNOWN },      0,
      dec_webp_open, NULL, dec_webp_first, dec_webp_next, dec_webp_seek, NULL, NULL, dec_webp_close },

    { "gif",       KIND_IMAGE, { FMT_GIF,  FMT_UNKNOWN },      0,
      dec_gif_open, NULL, dec_gif_first, dec_gif_next, dec_gif_seek, NULL, NULL, dec_gif_close },

    { "icon reader", KIND_IMAGE, { FMT_ICO, FMT_CUR, FMT_UNKNOWN }, 0,
      dec_ico_open, NULL, dec_ico_first, dec_ico_next, dec_ico_seek, NULL, NULL, dec_ico_close },

    { "ani reader", KIND_IMAGE, { FMT_ANI, FMT_UNKNOWN },      0,
      dec_ani_open, NULL, dec_ani_first, dec_ani_next, dec_ani_seek, NULL, NULL, dec_ani_close },

    { "nanosvg",   KIND_IMAGE, { FMT_SVG,  FMT_UNKNOWN },      0,
      dec_svg_open, NULL, NULL, NULL, NULL, dec_svg_raster, NULL, dec_svg_close },

    { "scintilla", KIND_TEXT,  { FMT_TXT,  FMT_UNKNOWN },      0,
      NULL, NULL, NULL, NULL, NULL, NULL, dec_txt_read, NULL },

    { "ffmpeg",    KIND_VIDEO, { FMT_MP4, FMT_MKV, FMT_AVI, FMT_FLV, FMT_ASF,
                                 FMT_MPEG, FMT_MPEGTS, FMT_OGG, FMT_UNKNOWN }, 0,
      NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL },

    { "libraw",    KIND_IMAGE, { FMT_RAW, FMT_UNKNOWN },       0,
      dec_raw_open, dec_raw_load, dec_raw_first, NULL, NULL, NULL, NULL, dec_raw_close },

    { "pcx reader", KIND_IMAGE, { FMT_PCX, FMT_UNKNOWN },      0,
      dec_pcx_open, NULL, dec_pcx_first, dec_pcx_next, dec_pcx_seek, NULL, NULL, dec_pcx_close },

    { "libtiff",    KIND_IMAGE, { FMT_TIFF, FMT_UNKNOWN },     0,
      dec_tiff_open, NULL, dec_tiff_first, dec_tiff_next, dec_tiff_seek, NULL, NULL, dec_tiff_close },

    { "libjbig",    KIND_IMAGE, { FMT_JBIG, FMT_UNKNOWN },     0,
      dec_jbig_open, NULL, dec_jbig_first, NULL, NULL, NULL, NULL, dec_jbig_close },

    { "liblerc",    KIND_IMAGE, { FMT_LERC, FMT_UNKNOWN },     0,
      dec_lerc_open, NULL, dec_lerc_first, NULL, NULL, NULL, NULL, dec_lerc_close },

    { "libopenjpeg", KIND_IMAGE, { FMT_JP2, FMT_UNKNOWN },     0,
      dec_j2k_open, NULL, dec_j2k_first, NULL, NULL, NULL, NULL, dec_j2k_close },

    { "libjxl",      KIND_IMAGE, { FMT_JXL, FMT_UNKNOWN },     LOADER_CAP_LAYERS,
      dec_jxl_open, dec_jxl_load, dec_jxl_first, dec_jxl_next, dec_jxl_seek,
      NULL, NULL, dec_jxl_close },

    { "farbfeld reader", KIND_IMAGE, { FMT_FF, FMT_UNKNOWN },  0,
      dec_ff_open, NULL, dec_ff_first, NULL, NULL, NULL, NULL, dec_ff_close },

    { "libjxr",      KIND_IMAGE, { FMT_JXR, FMT_UNKNOWN },     0,
      dec_jxr_open, NULL, dec_jxr_first, NULL, NULL, NULL, NULL, dec_jxr_close },

    { "libavif",     KIND_IMAGE, { FMT_AVIF, FMT_UNKNOWN },    0,
      dec_avif_open, NULL, dec_avif_first, dec_avif_next, dec_avif_seek,
      NULL, NULL, dec_avif_close },

    { "wbmp reader", KIND_IMAGE, { FMT_WBMP, FMT_UNKNOWN },    0,
      dec_wbmp_open, NULL, dec_wbmp_first, NULL, NULL, NULL, NULL, dec_wbmp_close },

    { "sun raster reader", KIND_IMAGE,
      { FMT_RAST, FMT_UNKNOWN },      0,
      dec_rast_open, NULL, dec_rast_first, dec_rast_next, dec_rast_seek,
      NULL, NULL, dec_rast_close },

    { "sgi reader", KIND_IMAGE,
      { FMT_SGI, FMT_UNKNOWN },       0,
      dec_sgi_open, NULL, dec_sgi_first, NULL, NULL, NULL, NULL, dec_sgi_close },

    { "dds reader", KIND_IMAGE,
      { FMT_DDS, FMT_UNKNOWN },       0,
      dec_dds_open, NULL, dec_dds_first, NULL, NULL, NULL, NULL, dec_dds_close },

    { "pdn reader", KIND_IMAGE,
      { FMT_PDN, FMT_UNKNOWN },       LOADER_CAP_LAYERS,
      dec_pdn_open, dec_pdn_load, dec_pdn_first, NULL, NULL, NULL, NULL, dec_pdn_close }
};

const Loader* loader_find_format(MediaFormat fmt)
{
    if (fmt == FMT_UNKNOWN) return NULL;

    for (int i = 0; i < (int)countof(g_loaders); ++i) {
        const Loader* l = &g_loaders[i];
        for (int j = 0; j < LOADER_FORMATS_PER_HANDLER; ++j) {
            if (l->formats[j] == FMT_UNKNOWN) break;
            if (l->formats[j] == fmt) return l;
        }
    }
    return NULL;
}

bool loader_is_animated(const Loader* l) { return l && l->next; }

bool loader_is_text(const Loader* l) { return l && l->text; }

bool loader_has_layers(const Loader* l) { return l && (l->caps & LOADER_CAP_LAYERS) != 0; }

bool loader_decoder_ready(const Loader* l)
{
    return l && (l->text || (l->open && l->close && (l->first || l->raster)));
}

bool loader_hand_over_frame(Image* out, Image* frame0, bool last_call, bool streaming)
{
    app_assert(out != NULL);
    if (!image_is_valid(frame0)) return false;

    if (last_call || !streaming) {
        /* Frame 0 moves to the caller. */
        image_take(out, frame0);
        return true;
    }

    /* The context keeps frame 0 for the loop; the caller's buffer is refilled. */
    return image_copy(out, frame0);
}

void loader_layers_free(LayerState* layers, int count)
{
    if (!layers) return;
    for (int i = 0; i < count; ++i) free(layers[i].name);
    free(layers);
}
