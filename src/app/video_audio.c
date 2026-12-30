#include "definc.h"

#include "video_audio.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"
#include "stubs.h"

/* --------------------------------------------------------------------------
 * The PCM sink of one video. XAudio2 is loaded on first use, exactly like the
 * FFmpeg DLLs; in self-test mode the sink only counts what it is given.

 * The sink keeps its own clock: every buffer whose playback ended is added to
 * `_played`, and the buffer the voice is processing now counts by how far the
 * engine has gone through it, measured with the performance counter. That is what
 * the frames are synced against. A flush raises the epoch, so the buffers it
 * discarded never count towards it.
 * -------------------------------------------------------------------------- */

/* The block the voice plays, carried as the buffer's context. */
typedef struct PcmBlock {
    short*                data;    // [1..1] [owned] the samples the voice plays
    long long             samples; // interleaved s16 values in data
    AudioSink*            sink;    // [1..1] [const] the sink that submitted it
    unsigned long long    epoch;   // the sink's epoch at the time of submission
} PcmBlock;

static void STDMETHODCALLTYPE cb_pass_start(IXAudio2VoiceCallback* self, UINT32 bytes_required)
{
    (void)self; (void)bytes_required;
}

static void STDMETHODCALLTYPE cb_pass_end(IXAudio2VoiceCallback* self)
{
    (void)self;
}

static void STDMETHODCALLTYPE cb_stream_end(IXAudio2VoiceCallback* self)
{
    (void)self;
}

static void STDMETHODCALLTYPE cb_buffer_start(IXAudio2VoiceCallback* self, void* context)
{
    (void)self;
    PcmBlock* block = (PcmBlock*)context;
    if (!block) return;
    AudioSink* sink = block->sink;
    if (block->epoch == sink->_epoch) {
        LARGE_INTEGER start;
        if (QueryPerformanceCounter(&start)) {
            InterlockedExchange64((LONGLONG*)&sink->_running_at, start.QuadPart);
            InterlockedExchange64((LONGLONG*)&sink->_running, (LONGLONG)block->samples);
        }
    } else {
        InterlockedExchange64((LONGLONG*)&sink->_running, 0);
        DBG_memset(&sink->_running_at, sizeof sink->_running_at);
    }
}

/* The block submitted with the buffer is the sink's own copy. The voice is
 * stopped before it is destroyed, so this never runs on a closed sink. A
 * buffer a flush discarded carries an older epoch and does not count. */
static void STDMETHODCALLTYPE cb_buffer_end(IXAudio2VoiceCallback* self, void* context)
{
    (void)self;
    PcmBlock* block = (PcmBlock*)context;
    if (!block) return;
    if (block->epoch == block->sink->_epoch) {
        InterlockedAdd64((LONGLONG*)&block->sink->_played, (LONGLONG)block->samples);
        InterlockedExchange64((LONGLONG*)&block->sink->_running, 0);
        DBG_memset(&block->sink->_running_at, sizeof block->sink->_running_at);
    }
    free(block->data);
    free(block);
}

static void STDMETHODCALLTYPE cb_loop_end(IXAudio2VoiceCallback* self, void* context)
{
    (void)self; (void)context;
}

static void STDMETHODCALLTYPE cb_voice_error(IXAudio2VoiceCallback* self, void* context, HRESULT hr)
{
    (void)self; (void)context;
    util_set_error("the audio voice failed (0x%08lx)", (unsigned long)hr);
}

/* Order matches IXAudio2VoiceCallback's vtable. */
static const IXAudio2VoiceCallbackVtbl g_sink_vtbl = {
    cb_pass_start, cb_pass_end, cb_stream_end,
    cb_buffer_start, cb_buffer_end, cb_loop_end, cb_voice_error
};

/* COM for the engine, on the calling thread. The UI thread already has an
 * apartment once a text pane is on screen: Scintilla opens one for its window.
 * The multithreaded model is then refused - the engine runs in the apartment the
 * thread already has, and closing the sink leaves that apartment to whoever
 * opened it. false only when COM cannot be reached at all. */
bool audio_sink_com_open(AudioSink* sink)
{
    app_assert(sink != NULL);

    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (hr == RPC_E_CHANGED_MODE) {
        sink->_com_ready = false;   /* the apartment belongs to someone else */
        return true;
    }
    if (FAILED(hr)) {
        util_set_error("could not initialise COM for audio (0x%08lx)", (unsigned long)hr);
        return false;
    }
    sink->_com_ready = true;
    return true;
}

static bool create_engine(AudioSink* sink)
{
    /* The mastering voice enumerates audio devices through COM. */
    if (!audio_sink_com_open(sink)) return false;

    sink->_xaudio2 = LoadLibraryExA(XAUDIO2_DLL_A, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!sink->_xaudio2) {
        char* why = win_error_text(GetLastError());
        util_set_error("%s is not available (Win32 error %s)", XAUDIO2_DLL_A, why);
        free(why);
        return false;
    }

    typedef HRESULT (STDAPICALLTYPE *create_with_version_t)(IXAudio2**, UINT32, XAUDIO2_PROCESSOR, DWORD);
    typedef HRESULT (STDAPICALLTYPE *create_t)(IXAudio2**, UINT32, XAUDIO2_PROCESSOR);

    create_with_version_t create_v29 =
        (create_with_version_t)(void*)GetProcAddress(sink->_xaudio2, "XAudio2CreateWithVersionInfo");
    create_t create = (create_t)(void*)GetProcAddress(sink->_xaudio2, "XAudio2Create");

    HRESULT hr;
    if (create_v29)
        hr = create_v29(&sink->_engine, 0, XAUDIO2_DEFAULT_PROCESSOR, NTDDI_VERSION);
    else if (create)
        hr = create(&sink->_engine, 0, XAUDIO2_DEFAULT_PROCESSOR);
    else {
        util_set_error("%s has no XAudio2Create entry point", XAUDIO2_DLL_A);
        return false;
    }
    if (FAILED(hr)) {
        util_set_error("could not create the audio engine (0x%08lx)", (unsigned long)hr);
        return false;
    }
    return true;
}

bool audio_sink_open(AudioSink* sink, int sample_rate)
{
    app_assert(sink != NULL);
    app_assert(sample_rate > 0);

    memset(sink, 0, sizeof(*sink));
    sink->_volume = 1.0f;

    if (stubs_active()) {
        sink->_null_sink = true;
        sink->_open = true;
        sink->_sample_rate = sample_rate;
        sink->_stub_clock = 0;
        return true;
    }

    if (!create_engine(sink)) return false;

    HRESULT hr = IXAudio2_CreateMasteringVoice(sink->_engine, &sink->_master,
                                              XAUDIO2_DEFAULT_CHANNELS, XAUDIO2_DEFAULT_SAMPLERATE,
                                              0, NULL, NULL, AudioCategory_Media);
    if (FAILED(hr)) {
        util_set_error("could not create the audio output (0x%08lx)", (unsigned long)hr);
        return false;
    }

    WAVEFORMATEX wf;
    memset(&wf, 0, sizeof wf);
    wf.wFormatTag      = WAVE_FORMAT_PCM;
    wf.nChannels       = 2;
    wf.nSamplesPerSec  = (DWORD)sample_rate;
    wf.nAvgBytesPerSec = wf.nSamplesPerSec * 4;
    wf.nBlockAlign     = 4;
    wf.wBitsPerSample  = 16;

    sink->_cb._vtbl = &g_sink_vtbl;

    hr = IXAudio2_CreateSourceVoice(sink->_engine, &sink->_voice, &wf, 0,
                                    XAUDIO2_DEFAULT_FREQ_RATIO,
                                    (IXAudio2VoiceCallback*)&sink->_cb, NULL, NULL);
    if (FAILED(hr)) {
        util_set_error("could not create the audio voice (0x%08lx)", (unsigned long)hr);
        return false;
    }

    sink->_sample_rate = sample_rate;
    sink->_open = true;
    IXAudio2_StartEngine(sink->_engine);
    IXAudio2SourceVoice_Start(sink->_voice, 0, XAUDIO2_COMMIT_NOW);
    return true;
}

void audio_sink_close(AudioSink* sink)
{
    app_assert(sink != NULL);

    /* Stopping first makes the flush drop every pending buffer, so each PCM copy
     * reaches OnBufferEnd and is freed. */
    if (sink->_voice) {
        IXAudio2SourceVoice_Stop(sink->_voice, 0, XAUDIO2_COMMIT_NOW);
        IXAudio2SourceVoice_FlushSourceBuffers(sink->_voice);
        IXAudio2Voice_DestroyVoice(sink->_voice);
    }
    if (sink->_master) IXAudio2Voice_DestroyVoice(sink->_master);
    if (sink->_engine) { IXAudio2_StopEngine(sink->_engine); IXAudio2_Release(sink->_engine); }
    if (sink->_xaudio2) gle_warnif(!FreeLibrary(sink->_xaudio2));
    if (sink->_com_ready) CoUninitialize();

    DBG_memset(sink, sizeof(*sink));
}

bool audio_sink_active(const AudioSink* sink)
{
    app_assert(sink != NULL);
    return sink->_open;
}

static XAUDIO2_VOICE_STATE voice_state(const AudioSink* sink, DWORD flags)
{
    XAUDIO2_VOICE_STATE state;
    memset(&state, 0, sizeof state);
    if (sink->_voice) IXAudio2SourceVoice_GetState(sink->_voice, &state, flags);
    return state;
}

int audio_sink_queued_buffers(const AudioSink* sink)
{
    app_assert(sink != NULL);
    if (!sink->_voice) return 0;
    return (int)voice_state(sink, XAUDIO2_VOICE_NOSAMPLESPLAYED).BuffersQueued;
}

long long audio_sink_samples_played(const AudioSink* sink)
{
    app_assert(sink != NULL);
    if (!sink->_open) return -1;
    if (sink->_null_sink)
        return sink->_stub_clock * 2 * (long long)sink->_sample_rate / 1000;  // ms -> s16 values

    AudioSink* s = (AudioSink*)sink;   /* the atomic reads write the fields back */
    long long ended = (long long)InterlockedAdd64(&s->_played, 0);

    /* The buffer the engine is working through counts by the time it has been
     * playing: the clock never stands still for a whole buffer. */
    long long running = (long long)InterlockedAdd64(&s->_running, 0);
    if (running > 0) {
        LARGE_INTEGER now, freq;
        if (QueryPerformanceCounter(&now) && QueryPerformanceFrequency(&freq)) {
            long long gone = (now.QuadPart - InterlockedAdd64(&s->_running_at, 0))
                             * 2 * (long long)sink->_sample_rate / freq.QuadPart;
            if (gone < 0) gone = 0;
            if (gone > running) gone = running;
            ended += gone;
        }
    }
    return ended;
}

bool audio_sink_submit(AudioSink* sink, const short* pcm, int sample_count)
{
    app_assert(sink != NULL);
    app_assert(pcm != NULL);
    app_assert(sample_count > 0);
    if (!sink->_open) return false;

#ifndef WITHOUT_TESTS
    if (sink->_null_sink) {
        /* The stub sink records what the voice would have played: the samples at
         * the sink's volume. */
        if (sink->_volume == 1.0f) {
            test_audio_sink_write(pcm, sample_count);
        } else {
            short* scaled = (short*)malloc((size_t)sample_count * sizeof(short));
            if (!scaled) { util_set_error("out of memory for the audio block"); return false; }
            for (int i = 0; i < sample_count; ++i)
                scaled[i] = (short)((float)pcm[i] * sink->_volume);
            test_audio_sink_write(scaled, sample_count);
            free(scaled);
        }
        return true;
    }
#endif // !WITHOUT_TESTS

    PcmBlock* block = (PcmBlock*)malloc(sizeof *block);
    if (!block) { util_set_error("out of memory for the audio block"); return false; }

    block->data = (short*)malloc((size_t)sample_count * sizeof(short));
    if (!block->data) { free(block); util_set_error("out of memory for the audio block"); return false; }
    memcpy(block->data, pcm, (size_t)sample_count * sizeof(short));
    block->samples = sample_count;
    block->sink    = sink;
    block->epoch   = sink->_epoch;

    XAUDIO2_BUFFER buf;
    memset(&buf, 0, sizeof buf);
    buf.AudioBytes = (UINT32)((size_t)sample_count * sizeof(short));
    buf.pAudioData = (BYTE*)block->data;
    buf.pContext   = block;   /* freed by cb_buffer_end */

    HRESULT hr = IXAudio2SourceVoice_SubmitSourceBuffer(sink->_voice, &buf, NULL);
    if (FAILED(hr)) {
        util_set_error("could not submit an audio block (0x%08lx)", (unsigned long)hr);
        free(block->data);
        free(block);
        return false;
    }
    return true;
}

void audio_sink_pause(AudioSink* sink)
{
    app_assert(sink != NULL);
    if (sink->_voice) IXAudio2SourceVoice_Stop(sink->_voice, 0, XAUDIO2_COMMIT_NOW);
}

void audio_sink_resume(AudioSink* sink)
{
    app_assert(sink != NULL);
    if (sink->_voice) IXAudio2SourceVoice_Start(sink->_voice, 0, XAUDIO2_COMMIT_NOW);
}

void audio_sink_flush(AudioSink* sink)
{
    app_assert(sink != NULL);
    /* The clock starts over: nothing queued before here is played. */
    sink->_epoch++;
    sink->_played = 0;
    InterlockedExchange64((LONGLONG*)&sink->_running, 0);
#ifndef WITHOUT_TESTS
    if (sink->_null_sink) sink->_stub_clock = 0;
#endif // !WITHOUT_TESTS
    if (sink->_voice) IXAudio2SourceVoice_FlushSourceBuffers(sink->_voice);
}

void audio_sink_set_volume(AudioSink* sink, float volume)
{
    app_assert(sink != NULL);
    if (volume < 0.0f) volume = 0.0f;
    if (volume > 1.0f) volume = 1.0f;
    sink->_volume = volume;
    if (sink->_voice) IXAudio2SourceVoice_SetVolume(sink->_voice, volume, XAUDIO2_COMMIT_NOW);
}

#ifndef WITHOUT_TESTS
void test_audio_sink_stub_clock_ms(AudioSink* sink, int ms)
{
    app_assert(sink != NULL);
    app_assert(ms >= 0);
    if (!sink->_null_sink) return;
    sink->_stub_clock = ms;
}

void test_audio_sink_stub_advance(AudioSink* sink, int ms)
{
    app_assert(sink != NULL);
    app_assert(ms >= 0);
    if (!sink->_null_sink || !sink->_open) return;
    sink->_stub_clock += ms;
}
#endif // !WITHOUT_TESTS
