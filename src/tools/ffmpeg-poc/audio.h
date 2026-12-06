/*
 * audio.h - FFmpeg audio stream -> XAudio2.
 *
 * XAudio2 (xaudio2_*.dll, part of Windows) is the output device: it mixes,
 * resamples and exposes per-voice volume (IXAudio2Voice_SetVolume). The DLL is
 * LoadLibrary'ed lazily, exactly like the FFmpeg ones.
 */
#ifndef FFMPEG_POC_AUDIO_H
#define FFMPEG_POC_AUDIO_H

#include <windows.h>
#include <xaudio2.h>
#include <stdbool.h>
#include <stdint.h>

#include "ffmpeg.h"

typedef struct Audio Audio;

/* IXAudio2VoiceCallback written in plain C: a COM object is a struct whose
 * first member is a pointer to its vtable. */
typedef struct AudioCallback {
    const IXAudio2VoiceCallbackVtbl *lpVtbl;  // [const] COM vtable, must be first
    Audio *audio;                             // [const] owner
} AudioCallback;

struct Audio {
    const Ffmpeg *ff;                    // [const]
    HMODULE xaudio2;                     // [0..1]
    bool com_ready;                      // [0..1] COM initialized for the device enumerator

    IXAudio2 *engine;                    // [0..1]
    IXAudio2MasteringVoice *master;      // [0..1]
    IXAudio2SourceVoice *voice;          // [0..1]
    AudioCallback cb;                    // [const]

    AVCodecContext *codec;               // [0..1] audio decoder
    AVFrame *raw;                        // [0..1] frame as produced by the decoder
    SwrContext *swr;                     // [0..1] decoder format -> s16 stereo

    int stream;                          // [const] stream index, -1 = no audio
    int channels;                        // [const] always 2: everything is downmixed to stereo
    int sample_rate;                     // [const] rate of the submitted PCM
    int64_t start_offset_ms;             // [const] time of the first audio sample
    int64_t drop_before_pts;             // [AV_NOPTS_VALUE..] decoded frames with a pts below this are not played
    uint64_t samples_base;               // [0..] SamplesPlayed value of the current playback pass
    float volume;                        // [0..1]
};

/* start_offset_ms: the audio stream's start time relative to the earliest
 * stream in the container. Returns false if no audio could be set up; the
 * caller then continues video-only. */
bool audio_open(Audio *a, const Ffmpeg *ff, AVFormatContext *fmt, int stream,
                int64_t start_offset_ms, float volume);
bool audio_active(const Audio *a);
bool audio_decode(Audio *a, AVPacket *pkt);
int  audio_queued_buffers(const Audio *a);
uint64_t audio_samples_played(const Audio *a);
void audio_pause(Audio *a);
void audio_resume(Audio *a);
void audio_flush(Audio *a);
void audio_set_volume(Audio *a, float volume);
void audio_close(Audio *a);

#endif /* FFMPEG_POC_AUDIO_H */
