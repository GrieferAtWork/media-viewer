#ifndef APP_VIDEO_H
#define APP_VIDEO_H

#include "definc.h"

#include <stdbool.h>
#include <windows.h>

#include "clock.h"
#include "image.h"
#include "mediatype.h"

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
   video.c - playback of one video file. A decoder thread reads the container,
   decodes frames and audio and keeps both buffers filled; the UI thread sends it
   commands (seek, pre-scale) and consumes the decoded packets: frames land on the
   screen through media.c, PCM goes to the audio sink. doc/video.md.
   -------------------------------------------------------------------------- */

typedef struct Video Video;

/* Playback for `path`, shown in `owner_window`. NULL when FFmpeg cannot be bound
   or the file has no video stream; the reason is in the calling thread's
   last-error slot. The caller owns the object; video_destroy stops the decoder
   thread and releases everything it holds. */
Video* video_create(Window* owner_window, const char* path);
void   video_destroy(Video* video);

/* The UI thread: apply whatever the decoder thread published since the last
   pass - frames for the screen, PCM for the sink. True when a new frame arrived. */
bool   video_harvest(Video* video);           // [lock]

/* The frame on screen. The pixels belong to the video object: the caller reads
   them and never frees them. NULL before the first frame. */
const Image* video_frame(Video* video);     // [lock]

bool         video_ready(const Video* video);      // [lock] the container and its decoders are up
bool         video_failed(const Video* video);     // [lock] the decoder gave up
const char*  video_error(const Video* video);      // [lock] why playback is not running, "" when there is no reason
int          video_width(const Video* video);      // [lock] source frame size
int          video_height(const Video* video);     // [lock] source frame size
int          video_duration_ms(const Video* video);  // [lock] length of the file, 0 when the container reports none
int          video_frame_delay_ms(const Video* video); // [lock] ms one frame is held for
bool         video_has_audio(const Video* video);  // [lock] an audio stream is being played
bool         video_playing(const Video* video);    // [lock] the clock is running
int          video_position_ms(const Video* video); // [lock] playback time inside the file
bool         video_eof(const Video* video);        // [lock] the container is exhausted

void         video_set_playing(Video* video, bool playing);  // [lock]
void         video_toggle(Video* video);                     // [lock]
void         video_seek(Video* video, int ms);               // [lock] command to the decoder thread
void         video_step_frame(Video* video, int direction);  // [lock] one frame backwards/forwards
void         video_set_prescale(Video* video, bool enable, int width, int height); // [lock] stub
Clock*       video_clock(Video* video);            // [lock] NULL while nothing plays

/* Volume in percent (0..100). */
void         video_set_volume(Video* video, int percent);    // [lock]
int          video_volume(const Video* video);               // [lock]

#ifndef WITHOUT_TESTS
/* Blocks until the decoder thread has published its state; false on timeout. */
bool test_video_wait_terminal(Video* video, int timeout_ms);
bool test_video_wait_frames(Video* video, int count, int timeout_ms); /* frames queued ahead of the screen */
bool test_video_wait_seek(Video* video, int target_ms, int timeout_ms); /* the decoder reached target_ms */
int  test_video_frames_ready(const Video* video);            // [lock] frames decoded ahead of the screen
int  test_video_decoded_ms(const Video* video);              // how far into the file the decoder has read
int  test_video_pcm_samples(const Video* video);             // [lock] audio samples waiting for the sink
int  test_video_decode_ahead_ms(const Video* video);         // the configured lookahead target
#endif // !WITHOUT_TESTS

#endif /* APP_VIDEO_H */
