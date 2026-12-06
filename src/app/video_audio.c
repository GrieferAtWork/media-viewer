#include "definc.h"

#include "video_audio.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"
#include "stubs.h"

/* --------------------------------------------------------------------------
   The PCM sink of one video. XAudio2 is loaded on first use, exactly like the
   FFmpeg DLLs; in self-test mode the sink only counts what it is given.
   -------------------------------------------------------------------------- */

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
    (void)self; (void)context;
}

/* The block submitted with the buffer is the sink's own copy. */
static void STDMETHODCALLTYPE cb_buffer_end(IXAudio2VoiceCallback* self, void* context)
{
    (void)self;
    free(context);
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

static bool create_engine(AudioSink* sink)
{
    /* The mastering voice enumerates audio devices through COM. */
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr)) {
        util_set_error("could not initialise COM for audio (0x%08lx)", (unsigned long)hr);
        return false;
    }
    sink->_com_ready = true;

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
       reaches OnBufferEnd and is freed. */
    if (sink->_voice) {
        IXAudio2SourceVoice_Stop(sink->_voice, 0, XAUDIO2_COMMIT_NOW);
        IXAudio2SourceVoice_FlushSourceBuffers(sink->_voice);
        IXAudio2Voice_DestroyVoice(sink->_voice);
    }
    if (sink->_master) IXAudio2Voice_DestroyVoice(sink->_master);
    if (sink->_engine) { IXAudio2_StopEngine(sink->_engine); IXAudio2_Release(sink->_engine); }
    if (sink->_xaudio2) FreeLibrary(sink->_xaudio2);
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

bool audio_sink_submit(AudioSink* sink, const short* pcm, int sample_count)
{
    app_assert(sink != NULL);
    app_assert(pcm != NULL);
    app_assert(sample_count > 0);
    if (!sink->_open) return false;

#ifndef WITHOUT_TESTS
    if (sink->_null_sink) {
        /* The stub sink records what the voice would have played: the samples at
           the sink's volume. */
        if (sink->_volume == 1.0f) {
            test_audio_sink_write(pcm, sample_count);
        } else {
            short* scaled = (short*)heap_alloc((size_t)sample_count * sizeof(short));
            if (!scaled) { util_set_error("out of memory for the audio block"); return false; }
            for (int i = 0; i < sample_count; ++i)
                scaled[i] = (short)((float)pcm[i] * sink->_volume);
            test_audio_sink_write(scaled, sample_count);
            free(scaled);
        }
        return true;
    }
#endif // !WITHOUT_TESTS

    short* copy = (short*)heap_alloc((size_t)sample_count * sizeof(short));
    if (!copy) { util_set_error("out of memory for the audio block"); return false; }
    memcpy(copy, pcm, (size_t)sample_count * sizeof(short));

    XAUDIO2_BUFFER buf;
    memset(&buf, 0, sizeof buf);
    buf.AudioBytes = (UINT32)((size_t)sample_count * sizeof(short));
    buf.pAudioData = (BYTE*)copy;
    buf.pContext   = copy;   /* freed by cb_buffer_end */

    HRESULT hr = IXAudio2SourceVoice_SubmitSourceBuffer(sink->_voice, &buf, NULL);
    if (FAILED(hr)) {
        util_set_error("could not submit an audio block (0x%08lx)", (unsigned long)hr);
        free(copy);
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
