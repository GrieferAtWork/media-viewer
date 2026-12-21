#include "../definc.h"

#include "dec_psd_blend.h"

#include <math.h>
#include <stdint.h>

/* --------------------------------------------------------------------------
   Photoshop's blend modes. A layer record names its mode by a fourcc read big
   endian; an unknown key composites as normal. The hue, saturation, colour and
   luminosity modes work in hue/saturation/brightness. doc/decoders/psd.md.
   -------------------------------------------------------------------------- */

static float clamp01(float v)
{
    if (v < 0.0f) return 0.0f;
    if (v > 1.0f) return 1.0f;
    return v;
}

static pixel_channel to_channel(float v)
{
    int i = (int)lroundf(clamp01(v) * 255.0f);
    if (i < 0)   i = 0;
    if (i > 255) i = 255;
    return (pixel_channel)i;
}

static float chan(pixel_bgra px, int which)   /* 0 blue, 1 green, 2 red */
{
    return (float)(which == 0 ? pixel_bgra_getb(px)
                              : (which == 1 ? pixel_bgra_getg(px)
                                            : pixel_bgra_getr(px))) / 255.0f;
}

static int fourcc_char(uint32_t key, int index)
{
    return (int)((key >> (24 - index * 8)) & 0xFFu);
}

static bool fourcc_is(uint32_t key, const char* name)
{
    return fourcc_char(key, 0) == (uint32_t)name[0] &&
           fourcc_char(key, 1) == (uint32_t)name[1] &&
           fourcc_char(key, 2) == (uint32_t)name[2] &&
           fourcc_char(key, 3) == (uint32_t)name[3];
}

int psd_blend_from_key(uint32_t key)
{
    static const struct { const char* key; int mode; } g_modes[] = {
        { "norm", PSD_BLEND_NORMAL       },
        { "diss", PSD_BLEND_DISSOLVE     },
        { "mul ", PSD_BLEND_MULTIPLY     },
        { "scrn", PSD_BLEND_SCREEN       },
        { "over", PSD_BLEND_OVERLAY      },
        { "sLit", PSD_BLEND_SOFT_LIGHT   },
        { "hLit", PSD_BLEND_HARD_LIGHT   },
        { "diff", PSD_BLEND_DIFFERENCE   },
        { "difn", PSD_BLEND_DIFFERENCE   },
        { "colr", PSD_BLEND_COLOR        },
        { "hue ", PSD_BLEND_HUE          },
        { "sat ", PSD_BLEND_SATURATION   },
        { "lum ", PSD_BLEND_LUMINOSITY   },
        { "div ", PSD_BLEND_COLOR_DODGE  },
        { "idiv", PSD_BLEND_COLOR_BURN   },
        { "lbrn", PSD_BLEND_LINEAR_BURN  },
        { "lddg", PSD_BLEND_LINEAR_DODGE },
        { "lLit", PSD_BLEND_LINEAR_LIGHT },
        { "vLit", PSD_BLEND_VIVID_LIGHT  },
        { "pLit", PSD_BLEND_PIN_LIGHT    },
        { "hMix", PSD_BLEND_HARD_MIX     },
        { "smud", PSD_BLEND_SUBTRACT     }
    };

    for (int i = 0; i < (int)(sizeof g_modes / sizeof g_modes[0]); ++i)
        if (fourcc_is(key, g_modes[i].key)) return g_modes[i].mode;

    return PSD_BLEND_NORMAL;
}

/* --------------------------------------------------------- hue/sat/brightness */

static void hsb_of(pixel_bgra px, float* h, float* s, float* b)
{
    float r = chan(px, 2), g = chan(px, 1), l = chan(px, 0);
    float mx = r > g ? (r > l ? r : l) : (g > l ? g : l);
    float mn = r < g ? (r < l ? r : l) : (g < l ? g : l);
    float delta = mx - mn;

    *b = mx;
    *s = (delta > 0.0f) ? delta / mx : 0.0f;

    if (delta <= 0.0f) { *h = 0.0f; return; }

    float hue;
    if (mx == r)      hue = (g - l) / delta;
    else if (mx == g) hue = 2.0f + (l - r) / delta;
    else              hue = 4.0f + (r - g) / delta;

    hue /= 6.0f;
    *h = (hue < 0.0f) ? hue + 1.0f : hue;
}

static pixel_bgra rgb_of_hsb(float h, float s, float b)
{
    h = fmodf(h, 1.0f);
    if (h < 0.0f) h += 1.0f;

    float hh = h * 6.0f;
    int   sector = (int)hh;
    if (sector > 5) sector = 5;
    float f = hh - (float)sector;

    float p = b * (1.0f - s);
    float q = b * (1.0f - s * f);
    float t = b * (1.0f - s * (1.0f - f));

    float r, g, l;
    switch (sector) {
        case 0: r = b; g = t; l = p; break;
        case 1: r = q; g = b; l = p; break;
        case 2: r = p; g = b; l = t; break;
        case 3: r = p; g = q; l = b; break;
        case 4: r = t; g = p; l = b; break;
        default: r = b; g = p; l = q; break;
    }

    return pixel_bgra_of(to_channel(l), to_channel(g), to_channel(r), 255);
}

/* --------------------------------------------------------- channel-wise blends */

static float f_multiply   (float c, float l) { return c * l; }
static float f_screen     (float c, float l) { return 1.0f - (1.0f - c) * (1.0f - l); }
static float f_difference (float c, float l) { return fabsf(c - l); }
static float f_subtract   (float c, float l) { return c - l; }
static float f_linear_burn(float c, float l) { return c + l - 1.0f; }
static float f_linear_dodge(float c, float l){ return c + l; }
static float f_linear_light(float c, float l){ return c + 2.0f * l - 1.0f; }

static float f_overlay(float c, float l)
{
    return (l < 0.5f) ? 2.0f * c * l : 1.0f - 2.0f * (1.0f - c) * (1.0f - l);
}

static float f_hard_light(float c, float l)
{
    return (c < 0.5f) ? 2.0f * c * l : 1.0f - 2.0f * (1.0f - c) * (1.0f - l);
}

static float f_soft_light(float c, float l)
{
    if (l <= 0.5f) return c - (1.0f - 2.0f * l) * c * (1.0f - c);

    float d = (c <= 0.25f) ? (((16.0f * c - 12.0f) * c + 4.0f) * c) : sqrtf(c);
    return c + (2.0f * l - 1.0f) * d;
}

static float f_color_dodge(float c, float l)
{
    if (l >= 1.0f) return 1.0f;
    return c / (1.0f - l);
}

static float f_color_burn(float c, float l)
{
    if (l <= 0.0f) return c;
    return 1.0f - (1.0f - c) / l;
}

static float f_vivid_light(float c, float l)
{
    return (l <= 0.5f) ? c - (1.0f - 2.0f * l) * (1.0f - c)
                       : c + (2.0f * l - 1.0f) * c;
}

static float f_pin_light(float c, float l)
{
    if (l > 0.5f) return c > (2.0f * l - 1.0f) ? c : (2.0f * l - 1.0f);
    return c < 2.0f * l ? c : 2.0f * l;
}

static float f_hard_mix(float c, float l)
{
    return (l > 1.0f - c) ? 1.0f : 0.0f;
}

static pixel_bgra blend_channels(pixel_bgra canvas, pixel_bgra layer, float (*f)(float, float))
{
    return pixel_bgra_of(to_channel(f(chan(canvas, 0), chan(layer, 0))),
                         to_channel(f(chan(canvas, 1), chan(layer, 1))),
                         to_channel(f(chan(canvas, 2), chan(layer, 2))),
                         255);
}

/* The colour the layer shows where it meets the canvas. */
static pixel_bgra blend_pixel(int mode, pixel_bgra canvas, pixel_bgra layer)
{
    float ch, cs, cb, lh, ls, lb;

    switch (mode) {
        case PSD_BLEND_MULTIPLY:     return blend_channels(canvas, layer, f_multiply);
        case PSD_BLEND_SCREEN:       return blend_channels(canvas, layer, f_screen);
        case PSD_BLEND_OVERLAY:      return blend_channels(canvas, layer, f_overlay);
        case PSD_BLEND_SOFT_LIGHT:   return blend_channels(canvas, layer, f_soft_light);
        case PSD_BLEND_HARD_LIGHT:   return blend_channels(canvas, layer, f_hard_light);
        case PSD_BLEND_DIFFERENCE:   return blend_channels(canvas, layer, f_difference);
        case PSD_BLEND_COLOR_DODGE:  return blend_channels(canvas, layer, f_color_dodge);
        case PSD_BLEND_COLOR_BURN:   return blend_channels(canvas, layer, f_color_burn);
        case PSD_BLEND_LINEAR_BURN:  return blend_channels(canvas, layer, f_linear_burn);
        case PSD_BLEND_LINEAR_DODGE: return blend_channels(canvas, layer, f_linear_dodge);
        case PSD_BLEND_LINEAR_LIGHT: return blend_channels(canvas, layer, f_linear_light);
        case PSD_BLEND_VIVID_LIGHT:  return blend_channels(canvas, layer, f_vivid_light);
        case PSD_BLEND_PIN_LIGHT:    return blend_channels(canvas, layer, f_pin_light);
        case PSD_BLEND_HARD_MIX:     return blend_channels(canvas, layer, f_hard_mix);
        case PSD_BLEND_SUBTRACT:     return blend_channels(canvas, layer, f_subtract);

        case PSD_BLEND_COLOR:
            hsb_of(canvas, &ch, &cs, &cb);
            hsb_of(layer,  &lh, &ls, &lb);
            return rgb_of_hsb(lh, ls, cb);

        case PSD_BLEND_HUE:
            hsb_of(canvas, &ch, &cs, &cb);
            hsb_of(layer,  &lh, &ls, &lb);
            return rgb_of_hsb(lh, cs, cb);

        case PSD_BLEND_SATURATION:
            hsb_of(canvas, &ch, &cs, &cb);
            hsb_of(layer,  &lh, &ls, &lb);
            return rgb_of_hsb(ch, ls, cb);

        case PSD_BLEND_LUMINOSITY:
            hsb_of(canvas, &ch, &cs, &cb);
            hsb_of(layer,  &lh, &ls, &lb);
            return rgb_of_hsb(ch, cs, lb);

        default:
            return layer;   /* normal, and dissolve: the layer's own colour */
    }
}

/* Dissolve scatters the layer: at each pixel the layer either lands or does
   not, decided by a fixed pattern over the pixel position. */
static bool dissolve_keeps(int x, int y, int alpha)
{
    if (alpha >= 255) return true;
    if (alpha <= 0)   return false;

    uint32_t h = (uint32_t)x * 2246822519u + (uint32_t)y * 3266489917u;
    h ^= h >> 13;
    h *= 1274126177u;
    h ^= h >> 16;

    return (int)(h & 0xFFu) < alpha;
}

pixel_bgra psd_composite_pixel(pixel_bgra canvas, pixel_bgra layer, int alpha,
                               int mode, int x, int y)
{
    app_assert(alpha >= 0 && alpha <= 255);

    int a = alpha;
    if (mode == PSD_BLEND_DISSOLVE && !dissolve_keeps(x, y, a)) return canvas;
    if (a <= 0) return canvas;

    float b  = (float)a / 255.0f;
    float ca = (float)pixel_bgra_geta(canvas) / 255.0f;

    pixel_bgra f = blend_pixel(mode, canvas, layer);

    float k = 1.0f - b;
    pixel_channel r = to_channel(ca * k * chan(canvas, 2) + b * (1.0f - ca) * chan(layer, 2)
                                 + ca * b * chan(f, 2));
    pixel_channel g = to_channel(ca * k * chan(canvas, 1) + b * (1.0f - ca) * chan(layer, 1)
                                 + ca * b * chan(f, 1));
    pixel_channel bl = to_channel(ca * k * chan(canvas, 0) + b * (1.0f - ca) * chan(layer, 0)
                                  + ca * b * chan(f, 0));
    pixel_channel al = to_channel(ca + b - ca * b);

    return pixel_bgra_of(bl, g, r, al);
}
