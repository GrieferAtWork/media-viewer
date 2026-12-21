#ifndef APP_TESTS_TEST_PHASE13_VIDEO_H
#define APP_TESTS_TEST_PHASE13_VIDEO_H

#include "test_core.h"

#include "../window.h"
#include "../video.h"

/* --------------------------------------------------------------------------
   Phase 13: video decoded by FFmpeg on its own decoder thread.
   -------------------------------------------------------------------------- */

extern const Test phase13_video_tests[];      /* T13.1 - T13.13, T13.22 - T13.23 */
extern const Test phase13_controls_tests[];   /* T13.14 - T13.21 */
extern const Test phase13_position_tests[];   /* T13.30 - T13.37 */

/* The video fixtures: ten flat 32x24 frames 100 ms apart, the first of them
   carrying one second of pcm_s16le audio at 48000 Hz. */
enum { kVideoW = 32, kVideoH = 24, kVideoFrames = 10, kFrameMs = 100, kVideoMs = 10 * 100,
       kAudioRate = 48000, kAudioBlockMs = 50 };

/* Shared by both tables. */
void   test_video_settle(Window* win);                        /* poll, composite, repaint */
Video* test_video_scene_dry(Window* win, const char* fixture); /* loaded, decoder at rest */
Video* test_video_scene(Window* win, const char* fixture);     /* ... and frame 0 on screen */
void   test_expect_flat_frame(Window* win, int frame, const char* what);

#endif
