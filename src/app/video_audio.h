#ifndef APP_VIDEO_AUDIO_H
#define APP_VIDEO_AUDIO_H

#include "definc.h"

#include <stdbool.h>
#include <windows.h>
#include <xaudio2.h>

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
 * video_audio.c - the PCM sink a video's audio goes to: an XAudio2 source voice
 * reached through LoadLibrary, or the self-test's counting sink. Only the UI
 * thread touches it. doc/video.md.
 * -------------------------------------------------------------------------- */

/* IXAudio2VoiceCallback in plain C: a COM object is a struct whose first member
 * is a pointer to its vtable. */
typedef struct SinkCallback {
    const IXAudio2VoiceCallbackVtbl* _vtbl;  // [1..1] [const] the vtable: has to be the first member
} SinkCallback;

/* The PCM sink of one video. Its members are private to video_audio.c. */
typedef struct AudioSink {
    HMODULE                   _xaudio2;      // [0..1] [owned] the module behind the engine
    bool                      _com_ready;    // COM was initialised for the engine
    IXAudio2*                 _engine;       // [0..1] [owned] [valid_if(_com_ready)] the audio engine
    IXAudio2MasteringVoice*   _master;       // [0..1] [owned] the output device
    IXAudio2SourceVoice*      _voice;        // [0..1] [owned] [valid_if(_open)] the PCM voice
    SinkCallback              _cb;           // [valid_if(_voice)] the voice's COM callback:
                                             // the vtable pointer must stay its first member
    int                       _sample_rate;  // [valid_if(_open)] rate of the PCM submitted
    bool                      _null_sink;    // [const] self-test mode: samples are counted, not played
    bool                      _open;         // a sink (real or null) is in place
    float                     _volume;       // 0.0 silent .. 1.0 full

    long long                 _played;       // interleaved s16 values of buffers whose playback
                                             // ended since the last flush: the sink's own clock,
                                             // raised by the XAudio2 callback, reset by a flush
    long long                 _running;      // interleaved s16 values of the buffer the voice is
                                             // processing now; 0 when none is
    long long                 _running_at;   // [valid_if(_running > 0)] QPC tick that buffer began at
    unsigned long long        _epoch;        // raised by a flush: blocks submitted before it are
                                             // not counted, the buffers it discarded included
    long long                 _stub_clock;   // [valid_if(_null_sink)] ms of PCM the self-test's
                                             // device has taken in since its last reset
} AudioSink;

/* Bring the sink up for PCM at `sample_rate`. false when XAudio2 cannot be
 * reached; the reason lands in the calling thread's last-error slot. In
 * self-test mode nothing is opened on the device. */
bool audio_sink_open(AudioSink* sink, int sample_rate);
void audio_sink_close(AudioSink* sink);

/* COM for the engine on the calling thread: true when the thread can run one.
 * `_com_ready` says whether this call opened the apartment, so only an opening
 * call releases it. */
bool audio_sink_com_open(AudioSink* sink);

bool audio_sink_active(const AudioSink* sink);

/* Buffers handed to the voice and not finished yet. A null sink reports 0, so
 * the producer never stalls on it. */
int  audio_sink_queued_buffers(const AudioSink* sink);

/* Interleaved s16 values the sink has taken in since its clock was last reset:
 * the audio clock the frames are held to. -1 when there is no sink. */
long long audio_sink_samples_played(const AudioSink* sink);

/* One packed s16 stereo block. The sink copies it; the caller keeps its buffer. */
bool audio_sink_submit(AudioSink* sink, const short* pcm, int sample_count);

void audio_sink_pause(AudioSink* sink);
void audio_sink_resume(AudioSink* sink);
void audio_sink_flush(AudioSink* sink);   /* the clock starts over with the next block */
void audio_sink_set_volume(AudioSink* sink, float volume);

#ifndef WITHOUT_TESTS
/* Self-test: the null sink plays nothing, so it runs no device clock of its own.
 * `test_audio_sink_stub_clock_ms` sets how much PCM it has taken in since its clock was
 * reset; `test_audio_sink_stub_advance` keeps that clock in step with playback. Both do
 * nothing on a real sink, whose clock the voice reports. */
void test_audio_sink_stub_clock_ms(AudioSink* sink, int ms);
void test_audio_sink_stub_advance(AudioSink* sink, int ms);
#endif // !WITHOUT_TESTS

#endif /* APP_VIDEO_AUDIO_H */
