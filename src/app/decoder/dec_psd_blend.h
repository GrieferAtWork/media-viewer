#ifndef APP_DECODER_DEC_PSD_BLEND_H
#define APP_DECODER_DEC_PSD_BLEND_H

#include "../definc.h"

#include "../pixel.h"

/* --------------------------------------------------------------------------
   dec_psd_blend.c - Photoshop's blend modes: the fourcc in a layer record
   names the mode, and every layer is put over the canvas with

       out   = a*(1-b)*canvas + b*(1-a)*layer   + a*b*F(canvas, layer)
       alpha = a + b - a*b

   with a and b the canvas and layer alphas (the layer's alpha times its
   opacity) and F the blend. Dissolve does not blend: it scatters the layer
   over the canvas, pixel by pixel. doc/decoders/psd.md.
   -------------------------------------------------------------------------- */

typedef enum psd_blend {
    PSD_BLEND_NORMAL       = 0,
    PSD_BLEND_DISSOLVE,
    PSD_BLEND_MULTIPLY,
    PSD_BLEND_SCREEN,
    PSD_BLEND_OVERLAY,
    PSD_BLEND_SOFT_LIGHT,
    PSD_BLEND_HARD_LIGHT,
    PSD_BLEND_DIFFERENCE,
    PSD_BLEND_COLOR,
    PSD_BLEND_HUE,
    PSD_BLEND_SATURATION,
    PSD_BLEND_LUMINOSITY,
    PSD_BLEND_COLOR_DODGE,
    PSD_BLEND_COLOR_BURN,
    PSD_BLEND_LINEAR_BURN,
    PSD_BLEND_LINEAR_DODGE,
    PSD_BLEND_LINEAR_LIGHT,
    PSD_BLEND_VIVID_LIGHT,
    PSD_BLEND_PIN_LIGHT,
    PSD_BLEND_HARD_MIX,
    PSD_BLEND_SUBTRACT,
    PSD_BLEND_COUNT
} psd_blend;

/* The fourcc of a layer record as the mode it names; an unknown key is normal. */
int psd_blend_from_key(uint32_t key);

/* The canvas pixel after `layer` (alpha `alpha`, 0..255, opacity included) is
   put over it with blend `mode`. `x` and `y` locate the pixel: dissolve needs
   them. */
pixel_bgra psd_composite_pixel(pixel_bgra canvas, pixel_bgra layer, int alpha,
                               int mode, int x, int y);

#endif
