#ifndef APP_VIDEO_H
#define APP_VIDEO_H

#include "definc.h"

#include <stdbool.h>
#include <windows.h>

#include "dynlib/ffmpeg.h"
#include "image.h"
#include "mediatype.h"
#include "loaderthread.h"

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
 * video.c - playback of one video file. The media item's loader thread is the
 * decoder: it reads the container, fills a frame queue and a PCM buffer to the
 * configured lookahead, and waits for the UI thread to wake it. The UI thread
 * sends commands (seek, play/pause, volume) and consumes what the decoder
 * produced: the frames go to media.c, which scales them for the screen, and PCM
 * goes to the audio sink. doc/video.md.
 * -------------------------------------------------------------------------- */

#ifndef APP_VIDEO_FWD
#define APP_VIDEO_FWD
typedef struct Video Video;
#endif /* APP_VIDEO_FWD */

/* Playback for `path`, shown in `owner_window` and driven by `loader`, the item's
 * loader thread: the object is created and destroyed by that thread. NULL when
 * FFmpeg cannot be bound; the reason is then in the calling thread's last-error
 * slot. */
Video* video_create(Window* owner_window, LoaderThread* loader, const char* path);
void   video_destroy(Video* video);

/* Drop the window this playback is shown in: the app keeps serving its settings.
 * Called by the media owning the item while that window is still alive. */
void   video_detach_window(Video* video);   // [lock]

/* The loader thread: open the container and its decoders. false when the file has
 * no picture, with the reason in video_error. */
bool   video_open(Video* video);

/* The loader thread: one round of decoding - a pending seek, then both buffers
 * filled up to the lookahead horizon. Does nothing when the file is exhausted or
 * the buffers are already full. */
void   video_work(Video* video);

/* The UI thread: apply whatever the decoder produced since the last pass - frames
 * for the screen, PCM for the sink. True when a new frame arrived. */
bool   video_harvest(Video* video);           // [lock]

/* The frame on screen, as FFmpeg decoded it. It belongs to the video object:
 * the caller reads it and never frees it. NULL before the first frame. */
const AVFrame* video_frame(Video* video);   // [lock]

bool         video_ready(const Video* video);      // [lock] the container and its decoders are up
bool         video_failed(const Video* video);     // [lock] the decoder gave up
const char*  video_error(const Video* video);      // [lock] why playback is not running, "" when there is no reason
int          video_width(const Video* video);      // [lock] source frame size
int          video_height(const Video* video);     // [lock] source frame size
int          video_duration_ms(const Video* video);  // [lock] length of the file, 0 when the container reports none
int          video_frame_delay_ms(const Video* video); // [lock] frame interval, rounded down
int          video_next_frame_ms(const Video* video);  // [lock] display time of the oldest queued frame, -1 when none
bool         video_has_audio(const Video* video);  // [lock] an audio stream is being played
bool         video_playing(const Video* video);    // [lock] frames advance with time
int          video_position_ms(const Video* video); // [lock] playback time inside the file

/* The UI thread's frame step: feed `delta_ms` of elapsed time to the playback,
 * which moves the position and wakes the decoder. */
void         video_tick(Video* video, int delta_ms);   // [lock]

void         video_set_playing(Video* video, bool playing);  // [lock]
void         video_toggle(Video* video);                     // [lock]
void         video_seek(Video* video, int ms);               // [lock] command to the decoder
void         video_step_frame(Video* video, int direction);  // [lock] one frame backwards/forwards

/* Volume in percent (0..100). */
void         video_set_volume(Video* video, int percent);    // [lock]

#ifndef WITHOUT_TESTS
bool         test_video_eof(const Video* video);             // [lock] the container is exhausted
int          test_video_volume(const Video* video);          // [lock] volume in percent (0..100)
/* Blocks until the decode came to rest (ready or failed); false on timeout. */
bool test_video_wait_terminal(Video* video, int timeout_ms);             // [lock]
bool test_video_wait_lookahead(Video* video, int timeout_ms);           // [lock] the lookahead is full
bool test_video_wait_frames(Video* video, int count, int timeout_ms);    // [lock] frames queued ahead of the screen
bool test_video_wait_seek(Video* video, int target_ms, int timeout_ms);  // [lock] the decoder reached target_ms
bool test_video_wait_pcm(Video* video, int timeout_ms);                 // [lock] PCM is queued for the sink
int  test_video_frames_ready(const Video* video);            // [lock] frames decoded ahead of the screen
int  test_video_decoded_ms(const Video* video);              // [lock] how far into the file the decoder has read
int  test_video_pcm_samples(const Video* video);             // [lock] audio samples waiting for the sink
int  test_video_decode_ahead_ms(const Video* video);         // the configured lookahead target
int  test_video_run_ms(const Video* video);                  // [lock] display-time offset of the run being read: 0 inside the first pass, one duration per loop

/* The sink's own audio clock: where inside the file the sound reaching the device
 * is, -1 while there is no sink. The stub sink plays nothing, so a test drives its
 * clock with test_video_audio_clock_ms. */
int  test_video_audio_position_ms(const Video* video);       // [lock]
void test_video_audio_clock_ms(Video* video, int ms);        // [lock] sets the stub sink's clock
#endif // !WITHOUT_TESTS

#endif /* APP_VIDEO_H */
