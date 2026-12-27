/*
 * video_decoder.h - the internals of the video component: the playback object and
 * the FFmpeg decoder that fills its buffers. Internal to the component: only
 * video.c and video_decoder.c include it. doc/video.md. */
#ifndef APP_VIDEO_DECODER_H
#define APP_VIDEO_DECODER_H

#include "definc.h"

#include <windows.h>
#include <stdbool.h>
#include <stddef.h>

#include "dynlib/ffmpeg.h"
#include "video.h"        /* the public video_* API and the Video typedef */
#include "video_audio.h"  /* AudioSink */
#include "util.h"         /* Buf */

/* A decoded frame, exactly as FFmpeg produced it: the UI thread turns it into
 * screen pixels. */
typedef struct VideoFrame {
    AVFrame*  frame;     /* [1..1] [owned] the decoded picture */
    int64_t   pts_ms;    /* display time inside the file */
} VideoFrame;

/* One stream's read head: its own handle on the container, hence its own file
 * position, its own queue of that stream's packets, and the decoder it feeds.
 * The two heads move independently: an audio track stored after hours of video
 * is reached by seeking the audio head without the video head moving. */
typedef struct ReadHead {
    AVFormatContext*  _fmt;      /* [1..1] [owned] the container this head reads */
    AVCodecContext*   _codec;    /* [0..1] [owned] the decoder this head feeds */
    int               _stream;   /* [1..1] [const] stream this head reads */
    AVPacket**        _pkts;     /* [owned] [0.._count] [owned] queued packets, oldest first */
    size_t            _count;    /* packets in _pkts */
    size_t            _space;    /* slots allocated in _pkts */
    int64_t           _to_ms;    /* file time of the last packet queued: -1 before the first */
    int64_t           _want_ms;  /* file time to resume reading at: -1 when no seek is pending */
    bool              _eof;      /* this head's container has no more packets */
} ReadHead;

/* Everything FFmpeg holds between the file and the buffers. Only the loader
 * thread that runs the decode touches it. */
typedef struct Decoder {
    Video*            _video;          /* [1..1] [const] the item this decoder belongs to */
    const LibFFmpeg*  _ff;             /* [1..1] [const] the bound FFmpeg singleton */
    AVFormatContext*  _fmt;            /* [0..1] [owned] the container the metadata comes from */
    ReadHead          _vhead;          /* [owned] the video stream's read head */
    ReadHead          _ahead;          /* [0..1] [owned] [valid_if(_astream >= 0)] the audio stream's head */
    int               _vstream;        /* [1..1] [const] index of the video stream */
    int               _astream;        /* [1..1] [const] index of the audio stream, -1 without one */
    enum AVPixelFormat _hw_format;     /* format the GPU hands over, NONE when the decoder works in software */
    GpuRenderer*      _gpu;            /* [0..1] the pane renderer whose device the
                                        * decoder shares; NULL when the picture is composed on the CPU.
                                        * The decoder holds a reference to it while it is set. */
    SwrContext*       _swr;            /* [0..1] [owned] decoder audio -> s16 stereo */
    short*            _pcm;            /* [0..1] [owned] resampled audio scratch */
    size_t            _pcm_space;      /* [valid_if(_pcm)] samples the scratch holds */
    AVFrame*          _frame;          /* [0..1] [owned] scratch frame for the audio decoder */
    int64_t           _base_ms;        /* [const] start time of the earliest stream */
    int64_t           _drop_before_pts;/* audio packets before this pts are not played */
    int               _frames_decoded; /* frames produced: fallback for a missing pts */
    int               _ring_frames;    /* most pictures the frame ring holds at once */
} Decoder;

struct Video {
    Window*       _owner_window;   /* [0..1] [lock(_lock)] the window this item is shown in;
                                    * NULL once its media was destroyed */
    Application*  _app;            /* [1..1] [const] the app whose settings this playback reads */
    LoaderThread* _loader;         /* [1..1] [const] the thread that runs the decoder */
    char*         _path;           /* [1..1] [const] [owned] the video file */
    LibFFmpeg*    _ffmpeg;         /* [1..1] [const] the bound FFmpeg singleton */
    int           _ahead_ms;       /* [1..1] [const] how much of the file is decoded ahead */

    SRWLOCK       _lock;           /* guards every field below it */

    Decoder       _decoder;        /* [owned] [lock(PRIVATE("loader thread"))] FFmpeg state */

    HANDLE        _frames_ready;   /* [1..1] [owned] manual reset: a frame was decoded */

    bool          _ready;          /* [lock(_lock)] container and decoders are up */
    bool          _failed;         /* [lock(_lock)] the decoder gave up */
    char*         _error;          /* [0..1] [owned] [lock(_lock)] why there is no playback */
    int           _width, _height; /* [lock(_lock)] [valid_if(_ready)] source frame size */
    int           _duration_ms;    /* [lock(_lock)] length of the file, 0 when unknown */
    int           _frame_delay_ms; /* [lock(_lock)] frame interval, rounded down */
    int           _frame_limit;    /* [lock(_lock)] most frames _frames holds at once:
                                    * the lookahead window, plus the frames outside it. At least 1 */
    bool          _has_audio;      /* [lock(_lock)] an audio stream is decoded */
    int           _audio_rate;     /* [lock(_lock)] [valid_if(_has_audio)] its sample rate */
    bool          _playing;        /* [lock(_lock)] the position advances with time */
    bool          _eof;            /* [lock(_lock)] both read heads are exhausted */
    int64_t       _play_ms;        /* [lock(_lock)] playback position inside the file */
    int64_t       _run_ms;         /* [lock(_lock)] display-time offset of the run being
                                    * read: 0 for the first pass, one duration per loop.
                                    * Stamps, the position and the audio clock all carry it;
                                    * the soft rewind takes it back to 0. */

    VideoFrame*   _frames;         /* [owned] [0.._frame_count] [owned] [lock(_lock)] frames
                                    * decoded ahead of the screen, oldest first */
    int           _frame_count;    /* [lock(_lock)] frames in _frames */
    int           _frame_space;    /* [lock(_lock)] slots allocated in _frames */
    AVFrame*      _shown;          /* [0..1] [owned] [lock(_lock)] the frame the screen
                                    * shows: taken out of _frames */
    int64_t       _shown_ms;       /* [lock(_lock)] display time of the frame on screen: -1
                                    * when that frame is not one the decoder produced (none
                                    * yet, or one left over from before a seek) */

    Buf           _pcm;            /* [lock(_lock)] [owned] decoded samples: packed s16 stereo */
    size_t        _pcm_taken;      /* [lock(_lock)] samples of _pcm handed to the sink:
                                    * at most _pcm.len / 2 */
    int64_t       _pcm_base_ms;    /* [lock(_lock)] display time of the first sample sitting in _pcm */

    int64_t       _audio_anchor_ms;/* [lock(_lock)] [valid_if(_audio_up)] file time of the
                                    * first sample the sink took in after its clock was reset */
    bool          _audio_new;      /* [lock(_lock)] the anchor is not settled yet */

    int64_t       _video_to_ms;    /* [lock(_lock)] display time of the last frame the video head
                                    * read: how far the frame buffer reaches */
    int64_t       _audio_to_ms;    /* [lock(_lock)] [valid_if(_has_audio)] display time of the
                                    * last audio frame the audio head read */
    int64_t       _audio_end_ms;   /* [lock(_lock)] [valid_if(_has_audio)] display time the
                                    * decoded audio runs up to: the end of that frame */

    int           _seek_ms;        /* [lock(_lock)] pending seek target, -1 while none */

    AudioSink     _audio;          /* [lock(_lock)] [owned] the PCM sink: live while _audio_up */
    bool          _audio_up;       /* [lock(_lock)] the sink is in place */
    int           _volume;         /* [lock(_lock)] 0..100 percent */
};

/* The buffers the decoder fills. Each of these is called with Video._lock held. */
void   frames_clear(Video* video);
void   pcm_clear(Video* video);
size_t pcm_waiting_samples(const Video* video);

/* FFmpeg access: the item's loader thread, and nobody else. decoder_needs_work
 * reads the guarded state, so it runs with Video._lock held. */
bool   decoder_open(Decoder* decoder, Video* video);
void   decoder_close(Decoder* decoder);
bool   decoder_needs_work(Video* video);
bool   decoder_step(Decoder* decoder);
void   decoder_seek(Decoder* decoder, int target_ms);

#endif /* APP_VIDEO_DECODER_H */
