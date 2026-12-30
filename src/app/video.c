#include "definc.h"

#include "video.h"
#include "video_decoder.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"
#include "application.h"
#include "posstore.h"
#include "util.h"
#include "window.h"
#include "render.h"
#include "ui_bar.h"

/* --------------------------------------------------------------------------
 * One video's playback. The media item's loader thread is the only reader of the
 * file: it fills a frame buffer and a PCM buffer, each kept at the configured
 * lookahead. The UI thread sends it commands (seek, pre-scale) and consumes what
 * it produced: frames through video_harvest, PCM into the audio sink. The FFmpeg
 * decode itself lives in video_decoder.c. doc/video.md.

 * Every field below _lock is guarded by it: the entry points in video.h take the
 * lock themselves, the helpers here run while the caller holds it.
 * -------------------------------------------------------------------------- */

#define AUDIO_MAX_QUEUED       8      /* XAudio2 buffers in flight before the sink stalls */
#define AUDIO_CHUNK_SAMPLES    2048   /* one submitted block: 1024 stereo frames */

static int clamp_to_duration(const Video* v, int ms)   /* caller holds _lock */
{
    if (ms < 0) return 0;
    if (v->_duration_ms > 0 && ms > v->_duration_ms) return v->_duration_ms;
    return ms;
}

/* The ceiling of the current timeline: the run being read starts at `_run_ms`,
 * so a looped run ends one duration later. No ceiling when the file reports no
 * length. */
static int64_t timeline_end_ms(const Video* v)   /* caller holds _lock */
{
    return v->_duration_ms > 0 ? v->_run_ms + v->_duration_ms : 0;
}

static int64_t clamp_to_timeline(const Video* v, int64_t ms)   /* caller holds _lock */
{
    int64_t end = timeline_end_ms(v);
    if (ms < 0) return 0;
    if (end > 0 && ms > end) return end;
    return ms;
}

static void wake_decoder(Video* v)
{
    app_assert(v != NULL);
    loader_wake(v->_loader);
}

/* ------------------------------------------------------- the audio clock */

/* Where the sound reaching the device is inside the file: the position the sink's
 * clock was reset at, plus everything it has taken in since. -1 when there is no
 * sink at all. */
static int64_t audio_position_ms(const Video* v)   /* caller holds _lock */
{
    if (!v->_audio_up) return -1;
    long long played = audio_sink_samples_played(&v->_audio);
    if (played < 0) return -1;
    /* `played` counts interleaved s16 values: two per frame. */
    return v->_audio_anchor_ms + played * 1000 / (2 * (int64_t)v->_audio_rate);
}

/* The frames are held to the sound: whenever the position drifts more than half a
 * frame away from the sink's clock, it is moved back to it. Half a frame keeps the
 * picture on screen the same, so the correction is invisible; the audio is never
 * touched. */
static bool sync_frames_to_audio(Video* v)   /* caller holds _lock */
{
    int64_t audio_ms = audio_position_ms(v);
    if (audio_ms < 0) return false;
    /* Nothing to sync against once the sink has taken in all the audio there is. */
    if (audio_ms >= v->_audio_end_ms) return false;

    int tolerance = v->_frame_delay_ms / 2;
    if (tolerance < 4) tolerance = 4;

    int64_t drift = v->_play_ms - audio_ms;
    if (drift > tolerance || drift < -tolerance) {
        v->_play_ms = clamp_to_timeline(v, audio_ms);
        return true;
    }
    return false;
}

/* ------------------------------------------------------- the frame position */

/* The UI thread's step: the position advances by the time that really passed,
 * and the decoder is woken so the frames that position reaches are in the ring
 * when the UI harvests them. */
void video_tick(Video* video, int delta_ms)   // [lock]
{
    Video* v = video;
    app_assert(v != NULL);
    if (delta_ms <= 0) return;

    AcquireSRWLockExclusive(&v->_lock);
    /* Nothing counts before the container is up: the position starts at 0 with
     * the first harvest, not with the creation of the object. */
    if (!v->_playing || !v->_ready) { ReleaseSRWLockExclusive(&v->_lock); return; }
    v->_play_ms += delta_ms;
    v->_play_ms = clamp_to_timeline(v, v->_play_ms);
#ifndef WITHOUT_TESTS
    /* The stub sink plays nothing, so it has no voice to count samples: its clock
     * follows the playback time the UI feeds. */
    if (v->_audio_up) test_audio_sink_stub_advance(&v->_audio, delta_ms);
#endif // !WITHOUT_TESTS
    ReleaseSRWLockExclusive(&v->_lock);

    loader_wake(v->_loader);
}

/* -------------------------------------------------------- create / destroy */

Video* video_create(Window* owner_window, LoaderThread* loader, const char* path)
{
    app_assert(owner_window != NULL);
    app_assert(loader != NULL);
    app_assert(path != NULL);
    app_assert(path[0] != '\0');

    Config* cfg = window_config(owner_window);

    LibFFmpeg* ff = ffmpeg_require();
    if (!ff) return NULL;

    Video* v = (Video*)malloc(sizeof(Video));
    if (!v) { util_set_error("out of memory for the video object"); return NULL; }
    memset(v, 0, sizeof(*v));

    InitializeSRWLock(&v->_lock);
    buf_init(&v->_pcm);
    v->_owner_window = owner_window;
    v->_app          = window_app(owner_window);
    v->_loader       = loader;
    v->_ffmpeg       = ff;
    v->_path         = heap_strdup(path);

    config_rlock(cfg);
    v->_ahead_ms     = cfg->video_decode_ahead_ms;
    config_runlock(cfg);

    v->_volume       = 100;
    v->_seek_ms      = -1;
    v->_shown_ms     = -1;
    v->_audio_new    = true;   /* the sink's clock anchor is settled with its first block */

    v->_frames_ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!v->_frames_ready) {
        char* why = win_error_text(GetLastError());
        util_set_error("could not create the decoder events (error %s)", why);
        free(why);
        video_destroy(v);
        return NULL;
    }

    config_rlock(cfg);
    bool autoplay = cfg->autoplay;
    config_runlock(cfg);
    if (autoplay) video_set_playing(v, true);
    return v;
}

/* The window this playback was shown in is closing: the app stays. The media that
 * owns the item calls this before its window goes. */
void video_detach_window(Video* video)
{
    app_assert(video != NULL);

    AcquireSRWLockExclusive(&video->_lock);
    video->_owner_window = NULL;
    ReleaseSRWLockExclusive(&video->_lock);
}

void video_destroy(Video* video)
{
    Video* v = video;
    app_assert(v != NULL);

    /* Teardown: the object is no longer reachable from any thread, so nothing here
     * needs the lock beyond the helper that expects it. */
    audio_sink_close(&v->_audio);
    decoder_close(&v->_decoder);

    AcquireSRWLockExclusive(&v->_lock);
    frames_clear(v);
    ReleaseSRWLockExclusive(&v->_lock);
    v->_ffmpeg->av_frame_free(&v->_shown);
    free(v->_frames);
    buf_free(&v->_pcm);
    error_clear(&v->_error);
    free(v->_path);

    if (v->_frames_ready) gle_warnif(!CloseHandle(v->_frames_ready));

    DBG_memset(v, sizeof(*v));
    free(v);
}

/* ------------------------------------------------------- the loader thread */

/* Open the container and its decoders; publish what the file reports. The owning
 * window is read only while _lock is held: video_detach_window clears
 * `_owner_window` before that window is destroyed, so a window seen under the lock
 * is still there, and an open with no window has nothing to attach to. */
bool video_open(Video* video)
{
    Video* v = video;
    app_assert(v != NULL);

    Decoder* d = &v->_decoder;   /* the loader thread's own state */
    memset(d, 0, sizeof(*d));
    d->_video = v;
    d->_ff    = v->_ffmpeg;
    d->_hw_format = AV_PIX_FMT_NONE;

    AcquireSRWLockExclusive(&v->_lock);
    Window* win = v->_owner_window;
    if (!win) { ReleaseSRWLockExclusive(&v->_lock); return false; }
    d->_gpu = (config_gpu_rendering(window_config(win), KIND_VIDEO, true) != GPU_RENDER_NONE)
            ? render_gpu_hold(window_render(win)) : NULL;

    /* A file watched before starts where it left off. The seek lands before the
     * first frame is handed to the screen. */
    PosStore* store = window_posstore(win);
    PlayPos saved;
    bool resumed = store && posstore_load_play(store, v->_path, &saved);
    ReleaseSRWLockExclusive(&v->_lock);

    if (!decoder_open(d, v)) return false;
    if (resumed) video_seek(v, saved.position_ms);

    return true;
}

/* One round of decoding: a pending seek first, then both relevant buffers up to
 * the lookahead horizon. Returns when there is nothing left to read, or when the
 * decode was abandoned. The item's loader thread runs it, and nobody else. */
void video_work(Video* video)
{
    Video* v = video;
    app_assert(v != NULL);
    Decoder* d = &v->_decoder;

    while (!loader_decode_cancel(v->_loader)) {
        AcquireSRWLockExclusive(&v->_lock);
        int target = v->_seek_ms;
        if (target >= 0) v->_seek_ms = -1;
        bool need = decoder_needs_work(v);
        ReleaseSRWLockExclusive(&v->_lock);

        if (target >= 0)            decoder_seek(d, target);
        else if (!need)             break;
        else if (!decoder_step(d))  break;
    }
}

/* --------------------------------------------------------- UI thread */

/* The decoder is already reading the looped run and the position has reached its
 * start: take the timeline back to file time. The clock, the sink's anchor and the
 * stamps of everything decoded so far move by one duration; the frames themselves
 * stay in the ring, so the loop plays on without waiting for a decode. Caller
 * holds _lock. */
static void soft_rewind(Video* v)   /* caller holds _lock */
{
    int64_t off = v->_run_ms;
    if (off <= 0) return;

    v->_play_ms        -= off;
    v->_run_ms          = 0;
    v->_video_to_ms    -= off;
    v->_pcm_base_ms    -= off;
    if (v->_has_audio) { v->_audio_to_ms -= off; v->_audio_end_ms -= off; }
    if (v->_audio_up)  v->_audio_anchor_ms -= off;   /* the sink keeps playing: its clock
                                                      * moves with the timeline */
    for (int i = 0; i < v->_frame_count; ++i) v->_frames[i].pts_ms -= off;
    v->_shown_ms = -1;   /* the picture on screen belongs to the run that ended */
}

bool video_harvest(Video* video)   // [lock]
{
    Video* v = video;
    app_assert(v != NULL);

    AcquireSRWLockExclusive(&v->_lock);

    if (!v->_ready) { ReleaseSRWLockExclusive(&v->_lock); return false; }

    /* The position ran into the run the decoder started ahead of it. */
    if (v->_playing && v->_play_ms >= v->_run_ms) soft_rewind(v);

    if (v->_has_audio && !v->_audio_up) {
        if (audio_sink_open(&v->_audio, v->_audio_rate)) {
            v->_audio_up = true;
            v->_audio_anchor_ms = v->_play_ms;
            v->_audio_new = true;
            audio_sink_set_volume(&v->_audio, (float)v->_volume / 100.0f);
            if (!v->_playing) audio_sink_pause(&v->_audio);
        } else {
            /* No device: the video plays silently. The PCM the decoder queued for
             * the sink can never be handed on, so it is dropped: kept, it would
             * stop the run from ever coming to an end. */
            v->_has_audio = false;
            pcm_clear(v);
        }
    }

    /* The anchor is the display time of the first sample the sink is handed. */
    if (v->_audio_up && v->_audio_new && pcm_waiting_samples(v) > 0) {
        v->_audio_anchor_ms = v->_pcm_base_ms;
        v->_audio_new = false;
    }

    bool synced = sync_frames_to_audio(v);

    bool new_frame = false;
    while (v->_frame_count > 0 && v->_frames[0].pts_ms <= v->_play_ms) {
        /* The queued frame becomes the one on screen; the ring gives it up so it
         * is not freed a second time. */
        v->_ffmpeg->av_frame_free(&v->_shown);
        v->_shown = v->_frames[0].frame;
        v->_shown_ms = v->_frames[0].pts_ms;
        v->_frames[0].frame = NULL;
        v->_frame_count--;
        memmove(&v->_frames[0], &v->_frames[1], (size_t)v->_frame_count * sizeof(VideoFrame));
        memset(&v->_frames[v->_frame_count], 0, sizeof(VideoFrame));  /* the slot the shift duplicated */
        new_frame = true;
    }
    if (v->_frame_count == 0) gle_warnif(!ResetEvent(v->_frames_ready));

    if (v->_audio_up) {
        while (audio_sink_queued_buffers(&v->_audio) < AUDIO_MAX_QUEUED) {
            size_t waiting = pcm_waiting_samples(v);
            if (waiting == 0) break;
            size_t n = waiting > AUDIO_CHUNK_SAMPLES ? AUDIO_CHUNK_SAMPLES : waiting;
            if (!audio_sink_submit(&v->_audio, (const short*)(v->_pcm.data + v->_pcm_taken * 2),
                                   (int)n)) break;
            v->_pcm_taken += n;
        }
    }

    /* Every packet of the file is decoded and handed on, and the position has
     * run out of the file: the run is over. */
    bool drained = v->_eof && v->_frame_count == 0 &&
                   pcm_waiting_samples(v) == 0 &&
                   (!v->_audio_up || audio_sink_queued_buffers(&v->_audio) == 0) &&
                   v->_play_ms >= v->_duration_ms;
    bool restart = false;
    if (v->_playing && drained) {
        if (app_config(v->_app)->loop_videos) {
            v->_play_ms = 0;
            pcm_clear(v);
            if (v->_audio_up) {
                audio_sink_flush(&v->_audio);
                v->_audio_anchor_ms = 0;
                v->_audio_new = true;
            }
            v->_seek_ms = 0;
            v->_shown_ms = -1;   /* the frame on screen belongs to the run that ended */
            restart = true;   /* the decoder restarts the run */
        } else {
            v->_playing = false;
            if (v->_audio_up) audio_sink_pause(&v->_audio);
        }
    }

    if (v->_ready) {
        UIBar* bar = v->_owner_window ? window_bar(v->_owner_window) : NULL;
        if (bar) {
            ui_bar_set_seek_range(bar, 0, v->_duration_ms);
            ui_bar_set_seek(bar, (int)v->_play_ms);
        }
    }

    ReleaseSRWLockExclusive(&v->_lock);
    if (new_frame || restart || synced) wake_decoder(v);
    return new_frame;
}

/* The frame the screen shows, as FFmpeg produced it. NULL until a frame arrives. */
const AVFrame* video_frame(Video* video)   // [lock]
{
    Video* v = video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    const AVFrame* frame = v->_shown;
    ReleaseSRWLockShared(&v->_lock);
    return frame;
}

static bool video_ready_q(Video* v)
{
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    bool ready = v->_ready;
    ReleaseSRWLockShared(&v->_lock);
    return ready;
}

static bool video_failed_q(Video* v)
{
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    bool failed = v->_failed;
    ReleaseSRWLockShared(&v->_lock);
    return failed;
}

bool        video_ready(const Video* video)   // [lock]
{ return video_ready_q((Video*)video); }

bool        video_failed(const Video* video)  // [lock]
{ return video_failed_q((Video*)video); }

const char* video_error(const Video* video)   // [lock]
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    const char* text = error_get(v->_error);
    ReleaseSRWLockShared(&v->_lock);
    return text;
}

int video_width(const Video* video)   // [lock]
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    int w = v->_width;
    ReleaseSRWLockShared(&v->_lock);
    return w;
}

int video_height(const Video* video)   // [lock]
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    int h = v->_height;
    ReleaseSRWLockShared(&v->_lock);
    return h;
}

int video_duration_ms(const Video* video)   // [lock]
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    int d = v->_duration_ms;
    ReleaseSRWLockShared(&v->_lock);
    return d;
}

int video_next_frame_ms(const Video* video)   // [lock]
{
    Video* v = (Video*)video;
    app_assert(v != NULL);

    AcquireSRWLockShared(&v->_lock);
    int ms = v->_frame_count > 0 ? (int)v->_frames[0].pts_ms : -1;
    ReleaseSRWLockShared(&v->_lock);
    return ms;
}

int video_frame_delay_ms(const Video* video)   // [lock]
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    int d = v->_frame_delay_ms;
    ReleaseSRWLockShared(&v->_lock);
    return d;
}

bool video_has_audio(const Video* video)   // [lock]
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    bool has = v->_has_audio;
    ReleaseSRWLockShared(&v->_lock);
    return has;
}

bool video_playing(const Video* video)   // [lock]
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    bool playing = v->_playing;
    ReleaseSRWLockShared(&v->_lock);
    return playing;
}

int video_position_ms(const Video* video)   // [lock]
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    int ms = (int)v->_play_ms;
    ReleaseSRWLockShared(&v->_lock);
    return ms;
}

void video_set_playing(Video* video, bool playing)   // [lock]
{
    Video* v = video;
    app_assert(v != NULL);

    AcquireSRWLockExclusive(&v->_lock);
    if (v->_playing == playing) { ReleaseSRWLockExclusive(&v->_lock); return; }
    v->_playing = playing;
    if (playing) {
        if (v->_audio_up) audio_sink_resume(&v->_audio);
    } else {
        if (v->_audio_up) audio_sink_pause(&v->_audio);
    }
    ReleaseSRWLockExclusive(&v->_lock);
    wake_decoder(v);
}

void video_toggle(Video* video)   // [lock]
{
    Video* v = video;
    app_assert(v != NULL);

    AcquireSRWLockShared(&v->_lock);
    bool playing = !v->_playing;
    ReleaseSRWLockShared(&v->_lock);
    video_set_playing(v, playing);
}

void video_seek(Video* video, int ms)   // [lock]
{
    Video* v = video;
    app_assert(v != NULL);

    AcquireSRWLockExclusive(&v->_lock);
    int target = clamp_to_duration(v, ms);
    v->_seek_ms = target;
    v->_play_ms = target;
    v->_run_ms  = 0;        /* the target is a position in the file */
    v->_eof = false;        /* reading resumes from the seek position */
    frames_clear(v);        /* the frames decoded before the seek are gone */
    pcm_clear(v);
    gle_warnif(!ResetEvent(v->_frames_ready));
    if (v->_audio_up) {
        audio_sink_flush(&v->_audio);       /* the sink's clock starts over at the target */
        v->_audio_anchor_ms = target;
        v->_audio_new = true;
    }
    ReleaseSRWLockExclusive(&v->_lock);
    wake_decoder(v);
}

void video_step_frame(Video* video, int direction)   // [lock]
{
    Video* v = video;
    app_assert(v != NULL);

    AcquireSRWLockShared(&v->_lock);
    int step = v->_frame_delay_ms > 0 ? v->_frame_delay_ms : 40;
    int pos = (int)v->_play_ms;
    ReleaseSRWLockShared(&v->_lock);

    /* A step is a manual move: playback stops first, so the frame it asked for
     * is the one that stays on screen and the decoder posts its nudge. */
    video_set_playing(v, false);
    video_seek(v, pos + direction * step);
}

void video_set_volume(Video* video, int percent)   // [lock]
{
    Video* v = video;
    app_assert(v != NULL);
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;

    AcquireSRWLockExclusive(&v->_lock);
    v->_volume = percent;
    if (v->_audio_up) audio_sink_set_volume(&v->_audio, (float)percent / 100.0f);
    ReleaseSRWLockExclusive(&v->_lock);
}

#ifndef WITHOUT_TESTS
bool test_video_eof(const Video* video)   // [lock]
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    bool eof = v->_eof;
    ReleaseSRWLockShared(&v->_lock);
    return eof;
}

int test_video_volume(const Video* video)   // [lock]
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    int percent = v->_volume;
    ReleaseSRWLockShared(&v->_lock);
    return percent;
}

/* Blocks until the decode came to rest (ready or failed); false on timeout. */
bool test_video_wait_terminal(Video* video, int timeout_ms)   // [lock]
{
    Video* v = video;
    app_assert(v != NULL);
    return test_loader_wait_idle(v->_loader, timeout_ms);
}

/* Blocks until the decoder has filled the lookahead around the current position
 * - or run out of file. false when the timeout passes first. */
bool test_video_wait_lookahead(Video* video, int timeout_ms)   // [lock]
{
    Video* v = video;
    app_assert(v != NULL);
    app_assert(timeout_ms >= 0);

    unsigned long long start = GetTickCount64();
    while (true) {
        AcquireSRWLockShared(&v->_lock);
        int64_t horizon = v->_play_ms + v->_ahead_ms;
        bool filled = v->_eof ||
                      (v->_video_to_ms >= horizon &&
                       (!v->_has_audio || v->_audio_to_ms >= horizon));
        ReleaseSRWLockShared(&v->_lock);
        if (filled) return true;

        if (GetTickCount64() - start > (unsigned long long)timeout_ms) return false;
        gle_warnif(!ResetEvent(v->_frames_ready));
        wake_decoder(v);
        gle_warnif(WaitForSingleObject(v->_frames_ready, 200) == WAIT_FAILED);
    }
}

/* Blocks until `count` decoded frames are queued. False when the file runs out
 * or the timeout passes first. */
bool test_video_wait_frames(Video* video, int count, int timeout_ms)   // [lock]
{
    Video* v = video;
    app_assert(v != NULL);
    app_assert(count >= 0);

    unsigned long long start = GetTickCount64();
    while (test_video_frames_ready(v) < count) {
        if (test_video_eof(v)) break;
        gle_warnif(!ResetEvent(v->_frames_ready));
        wake_decoder(v);
        if (WaitForSingleObject(v->_frames_ready, (DWORD)timeout_ms) == WAIT_TIMEOUT) break;
        if (GetTickCount64() - start > (unsigned long long)timeout_ms) break;
    }
    return test_video_frames_ready(v) >= count;
}

/* Blocks until the decoder has a picture whose display time reaches `target_ms`
 * in hand: queued in the ring, or already taken onto the screen. */
bool test_video_wait_seek(Video* video, int target_ms, int timeout_ms)   // [lock]
{
    Video* v = video;
    app_assert(v != NULL);

    unsigned long long start = GetTickCount64();
    while (true) {
        AcquireSRWLockShared(&v->_lock);
        bool in_hand = (v->_frame_count > 0 && v->_frames[0].pts_ms >= target_ms) ||
                       v->_shown_ms >= target_ms;
        ReleaseSRWLockShared(&v->_lock);
        if (in_hand) break;

        if (GetTickCount64() - start > (unsigned long long)timeout_ms) break;
        gle_warnif(!ResetEvent(v->_frames_ready));
        wake_decoder(v);
        /* A frame not queued yet is not a give-up: the round is re-woken and the
         * wait runs to its timeout. */
        gle_warnif(WaitForSingleObject(v->_frames_ready, 200) == WAIT_FAILED);
    }

    AcquireSRWLockShared(&v->_lock);
    bool reached = (v->_frame_count > 0 && v->_frames[0].pts_ms >= target_ms) ||
                   v->_shown_ms >= target_ms;
    ReleaseSRWLockShared(&v->_lock);
    return reached;
}

/* Blocks until the decoder has PCM the sink can take; false when the timeout
 * passes first. A file with no audio reaches it at once. */
bool test_video_wait_pcm(Video* video, int timeout_ms)   // [lock]
{
    Video* v = video;
    app_assert(v != NULL);
    app_assert(timeout_ms >= 0);

    unsigned long long start = GetTickCount64();
    while (true) {
        AcquireSRWLockShared(&v->_lock);
        bool have = !v->_has_audio || pcm_waiting_samples(v) > 0;
        ReleaseSRWLockShared(&v->_lock);
        if (have) return true;

        if (GetTickCount64() - start > (unsigned long long)timeout_ms) return false;
        gle_warnif(!ResetEvent(v->_frames_ready));
        wake_decoder(v);
        gle_warnif(WaitForSingleObject(v->_frames_ready, 200) == WAIT_FAILED);
    }
}

int test_video_frames_ready(const Video* video)   // [lock]
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    int count = v->_frame_count;
    ReleaseSRWLockShared(&v->_lock);
    return count;
}

/* How far the decoder has read into the file, in display milliseconds. */
int test_video_decoded_ms(const Video* video)   // [lock]
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    int64_t to = v->_video_to_ms;
    ReleaseSRWLockShared(&v->_lock);
    return (int)to;
}

int test_video_pcm_samples(const Video* video)   // [lock]
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    size_t waiting = pcm_waiting_samples(v);
    ReleaseSRWLockShared(&v->_lock);
    return (int)waiting;
}

int test_video_decode_ahead_ms(const Video* video)
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    return v->_ahead_ms;
}

int test_video_run_ms(const Video* video)   // [lock]
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    int64_t off = v->_run_ms;
    ReleaseSRWLockShared(&v->_lock);
    return (int)off;
}

int test_video_audio_position_ms(const Video* video)   // [lock]
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    int64_t ms = audio_position_ms(v);
    ReleaseSRWLockShared(&v->_lock);
    return (int)ms;
}

void test_video_audio_clock_ms(Video* video, int ms)   // [lock]
{
    Video* v = video;
    app_assert(v != NULL);
    app_assert(ms >= 0);
    AcquireSRWLockExclusive(&v->_lock);
    test_audio_sink_stub_clock_ms(&v->_audio, ms);
    ReleaseSRWLockExclusive(&v->_lock);
}
#endif // !WITHOUT_TESTS
