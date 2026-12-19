#ifndef APP_PIXEL_H
#define APP_PIXEL_H

#include "definc.h"

#include <stdint.h>

/* --------------------------------------------------------------------------
    pixel.h - one 8-bit BGRA pixel as a single value.
    Memory layout is B8G8R8A8 (the order GDI reads a 32-bit DIB), so storing a
    `pixel_bgra` writes its blue channel to the lowest byte: on the little-endian
    x86/ARM targets this app builds for, the value is (a << 24) | (r << 16) |
    (g << 8) | b. Channels are always taken in B, G, R, A order. A colour comes from
    its components through pixel_bgra_of(), never from a packed value.

    `color_bgr` is the same value with the alpha byte kept at 0: a colour that
    carries no pixel. It has no alpha getter or setter; pixel_bgra_ascolor() and
    color_bgr_aspixel() are the only way between the two types.
    -------------------------------------------------------------------------- */

typedef uint8_t pixel_channel; /* one channel of a pixel, 0..255 */

#if defined(_DEBUG) && 0 /* XXX: Doesn't work because of stuff like comparison operators :(  (address later...) */
/* Compile as structs to cause compiler errors on invalid usage */
typedef struct { uint32_t _p_bgra_val_; } pixel_bgra; /* B in bits 0..7, G in 8..15, R in 16..23, A in 24..31 */
typedef struct { uint32_t _c_bgr_val_; } color_bgr;   /* Binary-compatible with pixel_bgra when alpha=0 */
#define _pixel_bgra_of(v) ((pixel_bgra){ v })
#define _color_bgr_of(v)  ((color_bgr){ v })

/* Each component is clamped to 8 bits, so any int fits. */
#define pixel_bgra_of(b, g, r, a)                     \
    _pixel_bgra_of((((uint32_t)(uint8_t)(b)) |        \
                   (((uint32_t)(uint8_t)(g)) << 8) |  \
                   (((uint32_t)(uint8_t)(r)) << 16) | \
                   (((uint32_t)(uint8_t)(a)) << 24)))

#define pixel_bgra_getb(px) (pixel_channel)(((px)._p_bgra_val_)        & 0xFFu)
#define pixel_bgra_getg(px) (pixel_channel)(((px)._p_bgra_val_ >> 8)   & 0xFFu)
#define pixel_bgra_getr(px) (pixel_channel)(((px)._p_bgra_val_ >> 16)  & 0xFFu)
#define pixel_bgra_geta(px) (pixel_channel)(((px)._p_bgra_val_ >> 24)  & 0xFFu)

#define pixel_bgra_withb(px, b) _pixel_bgra_of(((px)._p_bgra_val_ & ~0x000000FFu) | ((uint32_t)(uint8_t)(b)))
#define pixel_bgra_withg(px, g) _pixel_bgra_of(((px)._p_bgra_val_ & ~0x0000FF00u) | (((uint32_t)(uint8_t)(g)) << 8))
#define pixel_bgra_withr(px, r) _pixel_bgra_of(((px)._p_bgra_val_ & ~0x00FF0000u) | (((uint32_t)(uint8_t)(r)) << 16))
#define pixel_bgra_witha(px, a) _pixel_bgra_of(((px)._p_bgra_val_ & ~0xFF000000u) | (((uint32_t)(uint8_t)(a)) << 24))

#define color_bgr_of(b, g, r) \
    _color_bgr_of((((uint32_t)(uint8_t)(b)) | \
                  (((uint32_t)(uint8_t)(g)) << 8) | \
                  (((uint32_t)(uint8_t)(r)) << 16)))
#define color_bgr_getb(cl)       (pixel_channel)(((cl)._c_bgr_val_)        & 0xFFu)
#define color_bgr_getg(cl)       (pixel_channel)(((cl)._c_bgr_val_ >> 8)   & 0xFFu)
#define color_bgr_getr(cl)       (pixel_channel)(((cl)._c_bgr_val_ >> 16)  & 0xFFu)
#define color_bgr_withb(cl, b)   _color_bgr_of(((cl)._c_bgr_val_ & ~0x000000FFu) | ((uint32_t)(uint8_t)(b)))
#define color_bgr_withg(cl, g)   _color_bgr_of(((cl)._c_bgr_val_ & ~0x0000FF00u) | (((uint32_t)(uint8_t)(g)) << 8))
#define color_bgr_withr(cl, r)   _color_bgr_of(((cl)._c_bgr_val_ & ~0x00FF0000u) | (((uint32_t)(uint8_t)(r)) << 16))
#define pixel_bgra_ascolor(px)   _color_bgr_of((px)._p_bgra_val_ & ~0xFF000000u)
#define color_bgr_aspixel(cl, a) _pixel_bgra_of((cl)._c_bgr_val_ | (((uint32_t)(uint8_t)(a)) << 24))
#else /* _DEBUG */
typedef uint32_t pixel_bgra; /* B in bits 0..7, G in 8..15, R in 16..23, A in 24..31 */
typedef uint32_t color_bgr;  /* Binary-compatible with pixel_bgra when alpha=0 */

/* Each component is clamped to 8 bits, so any int fits. */
#define pixel_bgra_of(b, g, r, a)       \
    (((uint32_t)(uint8_t)(b))         | \
     (((uint32_t)(uint8_t)(g)) << 8)  | \
     (((uint32_t)(uint8_t)(r)) << 16) | \
     (((uint32_t)(uint8_t)(a)) << 24))

#define pixel_bgra_getb(px) (pixel_channel)(((px))        & 0xFFu)
#define pixel_bgra_getg(px) (pixel_channel)(((px) >> 8)   & 0xFFu)
#define pixel_bgra_getr(px) (pixel_channel)(((px) >> 16)  & 0xFFu)
#define pixel_bgra_geta(px) (pixel_channel)(((px) >> 24)  & 0xFFu)

#define pixel_bgra_withb(px, b) (((px) & ~0x000000FFu) | ((uint32_t)(uint8_t)(b)))
#define pixel_bgra_withg(px, g) (((px) & ~0x0000FF00u) | (((uint32_t)(uint8_t)(g)) << 8))
#define pixel_bgra_withr(px, r) (((px) & ~0x00FF0000u) | (((uint32_t)(uint8_t)(r)) << 16))
#define pixel_bgra_witha(px, a) (((px) & ~0xFF000000u) | (((uint32_t)(uint8_t)(a)) << 24))

#define color_bgr_of(b, g, r)           \
    (((uint32_t)(uint8_t)(b))         | \
     (((uint32_t)(uint8_t)(g)) << 8)  | \
     (((uint32_t)(uint8_t)(r)) << 16))
#define color_bgr_getb(cl)       (pixel_channel)(((cl))        & 0xFFu)
#define color_bgr_getg(cl)       (pixel_channel)(((cl) >> 8)   & 0xFFu)
#define color_bgr_getr(cl)       (pixel_channel)(((cl) >> 16)  & 0xFFu)
#define color_bgr_withb(cl, b)   (((cl) & ~0x000000FFu) | ((uint32_t)(uint8_t)(b)))
#define color_bgr_withg(cl, g)   (((cl) & ~0x0000FF00u) | (((uint32_t)(uint8_t)(g)) << 8))
#define color_bgr_withr(cl, r)   (((cl) & ~0x00FF0000u) | (((uint32_t)(uint8_t)(r)) << 16))
#define pixel_bgra_ascolor(px)   ((uint32_t)(px) & ~0xFF000000u)
#define color_bgr_aspixel(cl, a) ((uint32_t)(cl) | (((uint32_t)(uint8_t)(a)) << 24))
#endif /* !_DEBUG */

/* A pixel as the four bytes it occupies, so a raster can be read and written as
   whole pixels without copying bytes. The value member is not named `px`: it
   would collide with the `px` parameter of pixel_bgra_wr. */
typedef union pixel_bgra_cell {
    pixel_bgra     value;
    pixel_channel  bytes[4];
} pixel_bgra_cell;

/* The pixel at `src`, and the write of `px` at `dst`; both point into a BGRA
   raster. */
#define pixel_bgra_rd(src)     (((const pixel_bgra_cell*)(src))->value)
#define pixel_bgra_wr(dst, px) (((pixel_bgra_cell*)(dst))->value = (pixel_bgra)(px))

#endif /* APP_PIXEL_H */
