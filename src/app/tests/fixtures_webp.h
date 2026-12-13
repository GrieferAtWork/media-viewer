#ifndef APP_TESTS_FIXTURES_WEBP_H
#define APP_TESTS_FIXTURES_WEBP_H

#include <stddef.h>
#include <stdbool.h>

/* --------------------------------------------------------------------------
   fixtures_webp.h - WebP fixtures for the libwebp decoder.

   FFmpeg encodes a seeded RGBA picture losslessly, so the decoded pixels are
   fixture_expected_pixel values. Animations are assembled by hand from those
   frame bitstreams: the ANMF header carries the frame's place on the canvas,
   its duration and its disposal/blend flags. doc/media-fixtures.md.
   -------------------------------------------------------------------------- */

void fixtures_prepare_webp(void);

/* How a still fixture carries alpha: no alpha channel, the fixture_alpha_at
   channel, or alpha 0 in every pixel. */
enum WebpFixtureAlpha {
    WEBP_ALPHA_NONE,
    WEBP_ALPHA_VARIED,
    WEBP_ALPHA_CLEAR
};

/* Alpha of a WEBP_ALPHA_VARIED fixture pixel: fixture_alpha_at lifted into
   [128..255], so no fixture pixel is fully transparent. */
unsigned int fixture_webp_alpha_at(unsigned int seed, int x, int y);

bool fixture_write_webp_still(const char* name, int w, int h, unsigned int seed,
                              int alpha);

/* One frame of an assembled animation. Pixels are fixture_expected_pixel of
   `seed` at the frame-local coordinate; the frame sits at (x, y) on the
   canvas and is held for `duration_ms`. dispose: 0 keeps the frame on the
   canvas, 1 clears its rectangle before the next frame. blend: 0 composites
   the frame over the canvas, 1 writes it straight onto it. */
typedef struct WebpFrame {
    int          x, y, w, h;
    int          duration_ms;
    int          dispose;
    int          blend;
    unsigned int seed;
} WebpFrame;

/* A WebP whose canvas is canvas_w x canvas_h, repeats `loops` times (0 =
   forever) and carries `frames`. bgcolor is the VP8X background colour. */
bool fixture_write_webp_anim(const char* name, int canvas_w, int canvas_h,
                             unsigned int bgcolor, int loops,
                             const WebpFrame* frames, int count);

/* The first `keep_bytes` of a still WebP: a container cut short. */
bool fixture_write_webp_truncated(const char* name, size_t keep_bytes);

#endif
