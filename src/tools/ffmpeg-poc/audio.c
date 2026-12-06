/*
 * audio.c - FFmpeg audio stream -> XAudio2.
 *
 * PCM path: FFmpeg decodes the stream, libswresample converts it to packed
 * s16 stereo at the stream's sample rate, and each decoded frame is handed to
 * one XAudio2 source buffer. XAudio2 plays the queue in real time; the number
 * of queued buffers is the only throttle on how fast the file is read.
 */
#include "audio.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------ voice callbacks       */

static Audio *owner_of(IXAudio2VoiceCallback *self)
{
    return ((AudioCallback *)self)->audio;   /* same layout as the COM interface */
}

static void STDMETHODCALLTYPE cb_pass_start(IXAudio2VoiceCallback *self, UINT32 bytes_required)
{
    (void)self; (void)bytes_required;
}

static void STDMETHODCALLTYPE cb_pass_end(IXAudio2VoiceCallback *self)
{
    (void)self;
}

static void STDMETHODCALLTYPE cb_stream_end(IXAudio2VoiceCallback *self)
{
    (void)self;
}

static void STDMETHODCALLTYPE cb_buffer_start(IXAudio2VoiceCallback *self, void *context)
{
    (void)self; (void)context;
}

static void STDMETHODCALLTYPE cb_buffer_end(IXAudio2VoiceCallback *self, void *context)
{
    (void)self;
    free(context);   /* the PCM block submitted with the buffer is ours to free */
}

static void STDMETHODCALLTYPE cb_loop_end(IXAudio2VoiceCallback *self, void *context)
{
    (void)self; (void)context;
}

static void STDMETHODCALLTYPE cb_voice_error(IXAudio2VoiceCallback *self, void *context, HRESULT hr)
{
    (void)self; (void)context;
    printf("[error] XAudio2 voice error 0x%08lx\n", (unsigned long)hr);
}

/* Order MUST match IXAudio2VoiceCallback's vtable. */
static const IXAudio2VoiceCallbackVtbl g_voice_vtbl = {
    cb_pass_start, cb_pass_end, cb_stream_end,
    cb_buffer_start, cb_buffer_end, cb_loop_end, cb_voice_error
};

/* ------------------------------------------------------ engine creation       */

static bool create_engine(Audio *a)
{
    /* The mastering voice enumerates audio devices through COM. */
    HRESULT hr_init = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr_init)) {
        printf("[error] CoInitializeEx failed (0x%08lx)\n", (unsigned long)hr_init);
        return false;
    }
    a->com_ready = true;

    a->xaudio2 = LoadLibraryExA(XAUDIO2_DLL_A, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!a->xaudio2) {
        printf("[error] %s not available (Win32 error %lu)\n", XAUDIO2_DLL_A, GetLastError());
        return false;
    }

    typedef HRESULT (STDAPICALLTYPE *create_v29_t)(IXAudio2**, UINT32, XAUDIO2_PROCESSOR, DWORD);
    typedef HRESULT (STDAPICALLTYPE *create_t)(IXAudio2**, UINT32, XAUDIO2_PROCESSOR);

    create_v29_t create_v29 = (create_v29_t)(void *)GetProcAddress(a->xaudio2, "XAudio2CreateWithVersionInfo");
    create_t     create     = (create_t)(void *)GetProcAddress(a->xaudio2, "XAudio2Create");

    HRESULT hr;
    if (create_v29)
        hr = create_v29(&a->engine, 0, XAUDIO2_DEFAULT_PROCESSOR, NTDDI_VERSION);
    else if (create)
        hr = create(&a->engine, 0, XAUDIO2_DEFAULT_PROCESSOR);
    else {
        printf("[error] no XAudio2Create entry point in %s\n", XAUDIO2_DLL_A);
        return false;
    }
    if (FAILED(hr)) {
        printf("[error] XAudio2Create failed (0x%08lx)\n", (unsigned long)hr);
        return false;
    }
    printf("[info] loaded %s\n", XAUDIO2_DLL_A);
    return true;
}

bool audio_open(Audio *a, const Ffmpeg *ff, AVFormatContext *fmt, int stream,
                int64_t start_offset_ms, float volume)
{
    a->ff     = ff;
    a->stream = -1;
    a->volume = volume;
    a->drop_before_pts = AV_NOPTS_VALUE;
    if (stream < 0) { printf("[info] no audio stream\n"); return true; }

    const AVCodec *codec = ff->avcodec_find_decoder(fmt->streams[stream]->codecpar->codec_id);
    if (!codec) {
        printf("[error] no decoder for audio codec id %d\n", (int)fmt->streams[stream]->codecpar->codec_id);
        return false;
    }

    a->codec = ff->avcodec_alloc_context3(codec);
    if (!a->codec) { printf("[error] could not allocate the audio codec context\n"); return false; }
    if (ff->avcodec_parameters_to_context(a->codec, fmt->streams[stream]->codecpar) < 0) {
        printf("[error] could not initialize the audio codec context\n");
        return false;
    }
    if (ff->avcodec_open2(a->codec, codec, NULL) < 0) {
        printf("[error] could not open the audio decoder\n");
        return false;
    }
    a->raw = ff->av_frame_alloc();
    if (!a->raw) { printf("[error] out of memory\n"); return false; }

    a->sample_rate      = a->codec->sample_rate > 0 ? a->codec->sample_rate : 48000;
    a->channels         = 2;
    a->start_offset_ms  = start_offset_ms;
    printf("[info] audio stream %d: %s, %d Hz, %d channel(s), sample format %d\n",
           stream, codec->name, a->sample_rate, a->codec->ch_layout.nb_channels, a->codec->sample_fmt);

    a->cb.lpVtbl = &g_voice_vtbl;
    a->cb.audio  = a;

    if (!create_engine(a)) return false;

    HRESULT hr = IXAudio2_CreateMasteringVoice(a->engine, &a->master,
                                              XAUDIO2_DEFAULT_CHANNELS, XAUDIO2_DEFAULT_SAMPLERATE,
                                              0, NULL, NULL, AudioCategory_Media);
    if (FAILED(hr)) {
        printf("[error] could not create the mastering voice (0x%08lx)\n", (unsigned long)hr);
        return false;
    }

    WAVEFORMATEX wf;
    memset(&wf, 0, sizeof wf);
    wf.wFormatTag      = WAVE_FORMAT_PCM;
    wf.nChannels       = (WORD)a->channels;
    wf.nSamplesPerSec  = (DWORD)a->sample_rate;
    wf.nAvgBytesPerSec = wf.nSamplesPerSec * wf.nChannels * 2;
    wf.nBlockAlign     = (WORD)(wf.nChannels * 2);
    wf.wBitsPerSample  = 16;

    hr = IXAudio2_CreateSourceVoice(a->engine, &a->voice, &wf, 0,
                                    XAUDIO2_DEFAULT_FREQ_RATIO,
                                    (IXAudio2VoiceCallback *)&a->cb, NULL, NULL);
    if (FAILED(hr)) {
        printf("[error] could not create the source voice (0x%08lx)\n", (unsigned long)hr);
        return false;
    }

    XAUDIO2_VOICE_DETAILS details;
    IXAudio2Voice_GetVoiceDetails(a->master, &details);
    printf("[info] XAudio2 output: %d channel(s) at %d Hz, stream %d Hz stereo\n",
           details.InputChannels, details.InputSampleRate, a->sample_rate);

    IXAudio2_StartEngine(a->engine);
    IXAudio2SourceVoice_Start(a->voice, 0, XAUDIO2_COMMIT_NOW);
    audio_set_volume(a, volume);
    a->stream = stream;
    return true;
}

bool audio_active(const Audio *a)
{
    return a->voice != NULL;
}

bool audio_decode(Audio *a, AVPacket *pkt)
{
    const Ffmpeg *ff = a->ff;

    int r = ff->avcodec_send_packet(a->codec, pkt);
    if (r < 0 && r != AVERROR(EAGAIN)) { ff_error(ff, r); return false; }

    r = ff->avcodec_receive_frame(a->codec, a->raw);
    if (r == AVERROR(EAGAIN)) return true;      /* decoder needs more input */
    if (r < 0) { ff_error(ff, r); return false; }

    /* After a seek the decoder still has to see the packets from the keyframe
     * on, but the samples before the target are not played. */
    if (a->raw->pts != AV_NOPTS_VALUE && a->raw->pts < a->drop_before_pts) return true;

    if (!a->swr) {
        AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
        SwrContext *swr = NULL;
        if (ff->swr_alloc_set_opts2(&swr, &stereo, AV_SAMPLE_FMT_S16, a->sample_rate,
                                   &a->raw->ch_layout, (enum AVSampleFormat)a->raw->format,
                                   a->raw->sample_rate, 0, NULL) < 0) {
            printf("[error] could not set up the audio converter\n");
            return false;
        }
        if (ff->swr_init(swr) < 0) {
            ff->swr_free(&swr);
            printf("[error] could not initialize the audio converter\n");
            return false;
        }
        a->swr = swr;
        printf("[info] converting audio to s16 stereo at %d Hz\n", a->sample_rate);
    }

    int wanted = ff->swr_get_out_samples(a->swr, a->raw->nb_samples);
    if (wanted <= 0) return true;

    uint8_t *pcm = (uint8_t *)malloc((size_t)wanted * a->channels * 2);
    if (!pcm) { printf("[error] out of memory\n"); return false; }

    uint8_t *out_planes[1] = { pcm };
    int got = ff->swr_convert(a->swr, out_planes, wanted, a->raw->extended_data, a->raw->nb_samples);
    if (got < 0) { ff_error(ff, got); free(pcm); return false; }
    if (got == 0) { free(pcm); return true; }

    XAUDIO2_BUFFER buf;
    memset(&buf, 0, sizeof buf);
    buf.AudioBytes = (UINT32)((size_t)got * (size_t)a->channels * 2);
    buf.pAudioData = pcm;
    buf.pContext   = pcm;   /* freed by cb_buffer_end */

    HRESULT hr = IXAudio2SourceVoice_SubmitSourceBuffer(a->voice, &buf, NULL);
    if (FAILED(hr)) {
        printf("[error] SubmitSourceBuffer failed (0x%08lx)\n", (unsigned long)hr);
        free(pcm);
        return false;
    }
    return true;
}

int audio_queued_buffers(const Audio *a)
{
    if (!a->voice) return 0;
    XAUDIO2_VOICE_STATE state;
    IXAudio2SourceVoice_GetState(a->voice, &state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
    return (int)state.BuffersQueued;
}

uint64_t audio_samples_played(const Audio *a)
{
    if (!a->voice) return 0;
    XAUDIO2_VOICE_STATE state;
    IXAudio2SourceVoice_GetState(a->voice, &state, 0);
    return state.SamplesPlayed > a->samples_base ? state.SamplesPlayed - a->samples_base : 0;
}

void audio_pause(Audio *a)
{
    if (a->voice) IXAudio2SourceVoice_Stop(a->voice, 0, XAUDIO2_COMMIT_NOW);
}

void audio_resume(Audio *a)
{
    if (a->voice) IXAudio2SourceVoice_Start(a->voice, 0, XAUDIO2_COMMIT_NOW);
}

void audio_flush(Audio *a)
{
    if (!a->voice) return;
    IXAudio2SourceVoice_FlushSourceBuffers(a->voice);

    /* SamplesPlayed is not reset by flushing; re-baseline it so the playback
     * clock starts over with the restarted stream. */
    XAUDIO2_VOICE_STATE state;
    IXAudio2SourceVoice_GetState(a->voice, &state, 0);
    a->samples_base = state.SamplesPlayed;
}

void audio_set_volume(Audio *a, float volume)
{
    if (volume < 0.0f) volume = 0.0f;
    if (volume > 1.0f) volume = 1.0f;
    a->volume = volume;
    if (a->voice) IXAudio2SourceVoice_SetVolume(a->voice, volume, XAUDIO2_COMMIT_NOW);
}

void audio_close(Audio *a)
{
    if (a->swr)   a->ff->swr_free(&a->swr);
    if (a->raw)   a->ff->av_frame_free(&a->raw);
    if (a->codec) a->ff->avcodec_free_context(&a->codec);

    /* Stopping first makes FlushSourceBuffers drop every pending buffer, so
     * each PCM block reaches OnBufferEnd and is freed. */
    if (a->voice) {
        IXAudio2SourceVoice_Stop(a->voice, 0, XAUDIO2_COMMIT_NOW);
        audio_flush(a);
        IXAudio2Voice_DestroyVoice(a->voice);
    }
    if (a->master) IXAudio2Voice_DestroyVoice(a->master);
    if (a->engine) { IXAudio2_StopEngine(a->engine); IXAudio2_Release(a->engine); }
    if (a->xaudio2) FreeLibrary(a->xaudio2);
    if (a->com_ready) CoUninitialize();
    printf("[info] audio closed\n");
}
