#ifndef APP_TESTS_FIXTURES_AVIF_H
#define APP_TESTS_FIXTURES_AVIF_H

#include <stdbool.h>

/* --------------------------------------------------------------------------
   fixtures_avif.h - AVIF fixtures written by ffmpeg.exe (the AV1 encoder in the
    vendored FFmpeg). doc/media-fixtures.md.

    Every picture is made of flat 8x8 blocks so the lossy AV1 stream keeps them:
    a decoded sample never deviates from the value in the fixture by more than
    AVIF_TOLERANCE. A fixture file that already exists is left alone, so ffmpeg.exe
    runs only once per name.
   -------------------------------------------------------------------------- */

/* Largest deviation a decoded sample can have from the fixture's value. */
#define AVIF_TOLERANCE 2

typedef struct AvifSpec {
    const char* name;
    int         w, h;
    unsigned int seed;
    int         frames;    /* 1 for a still, >1 for an image sequence */
    int         fps;       /* frame rate of a sequence */
    bool        alpha;     /* carries a second, single-plane alpha stream */
    bool        gray;      /* the picture is monochrome */
    bool        chroma444; /* 4:4:4 chroma instead of 4:2:0 */
    int         depth;     /* bits per sample of the AV1 stream: 8 or 10 */
    int         loop;      /* extra passes an animation declares (-1 = default) */
    bool        blocky;    /* the colour varies per 8x8 block instead of being flat */
} AvifSpec;

extern const AvifSpec AVIF_RGB;
extern const AvifSpec AVIF_ALPHA;
extern const AvifSpec AVIF_GRAY;
extern const AvifSpec AVIF_444;
extern const AvifSpec AVIF_10BIT;
extern const AvifSpec AVIF_ANIM;
extern const AvifSpec AVIF_ANIM_LOOP;

/* The colour of pixel x,y of frame `frame` of `spec` as the file says it is. */
void fixture_avif_pixel(const AvifSpec* spec, int frame, int x, int y,
                        int* r, int* g, int* b, int* a);

/* Writes `spec` with ffmpeg.exe. true when the file is there afterwards. */
bool fixture_write_avif(const AvifSpec* spec);

void fixtures_prepare_avif(void);

#endif
