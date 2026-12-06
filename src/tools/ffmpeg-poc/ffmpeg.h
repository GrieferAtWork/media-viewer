/*
 * ffmpeg.h - runtime binding table for the bundled FFmpeg DLLs, reached through
 * LoadLibrary/GetProcAddress. The pointer types are the generated typedefs under
 * src\external\FFmpeg\include-dyn, which need the matching original header first.
 */
#ifndef FFMPEG_POC_FFMPEG_H
#define FFMPEG_POC_FFMPEG_H

#include <windows.h>
#include <stdbool.h>

#include "../../external/FFmpeg/include/libavcodec/avcodec.h"
#include "../../external/FFmpeg/include/libavformat/avformat.h"
#include "../../external/FFmpeg/include/libswscale/swscale.h"
#include "../../external/FFmpeg/include/libswresample/swresample.h"
#include "../../external/FFmpeg/include/libavutil/channel_layout.h"
#include "../../external/FFmpeg/include/libavutil/samplefmt.h"

#include "../../external/FFmpeg/include-dyn/libavcodec/codec.h"
#include "../../external/FFmpeg/include-dyn/libavcodec/packet.h"
#include "../../external/FFmpeg/include-dyn/libavcodec/avcodec.h"
#include "../../external/FFmpeg/include-dyn/libavformat/avformat.h"
#include "../../external/FFmpeg/include-dyn/libavutil/error.h"
#include "../../external/FFmpeg/include-dyn/libavutil/frame.h"
#include "../../external/FFmpeg/include-dyn/libavutil/log.h"
#include "../../external/FFmpeg/include-dyn/libswresample/swresample.h"
#include "../../external/FFmpeg/include-dyn/libswscale/swscale.h"

typedef struct Ffmpeg {
    HMODULE avutil;      // [0..1]
    HMODULE swresample;  // [0..1]
    HMODULE swscale;     // [0..1]
    HMODULE avcodec;     // [0..1]
    HMODULE avformat;    // [0..1]

    ffmpeg_av_log_set_level              av_log_set_level;              // [1..1] once bound
    ffmpeg_av_strerror                   av_strerror;                   // [1..1] once bound
    ffmpeg_av_frame_alloc                av_frame_alloc;                // [1..1] once bound
    ffmpeg_av_frame_free                 av_frame_free;                 // [1..1] once bound
    ffmpeg_avcodec_find_decoder          avcodec_find_decoder;          // [1..1] once bound
    ffmpeg_avcodec_alloc_context3        avcodec_alloc_context3;        // [1..1] once bound
    ffmpeg_avcodec_parameters_to_context avcodec_parameters_to_context; // [1..1] once bound
    ffmpeg_avcodec_open2                 avcodec_open2;                 // [1..1] once bound
    ffmpeg_avcodec_free_context          avcodec_free_context;          // [1..1] once bound
    ffmpeg_avcodec_send_packet           avcodec_send_packet;           // [1..1] once bound
    ffmpeg_avcodec_receive_frame         avcodec_receive_frame;         // [1..1] once bound
    ffmpeg_avcodec_flush_buffers         avcodec_flush_buffers;         // [1..1] once bound
    ffmpeg_av_packet_alloc               av_packet_alloc;               // [1..1] once bound
    ffmpeg_av_packet_ref                 av_packet_ref;                 // [1..1] once bound
    ffmpeg_av_packet_unref               av_packet_unref;               // [1..1] once bound
    ffmpeg_av_packet_free                av_packet_free;                // [1..1] once bound
    ffmpeg_avformat_open_input           avformat_open_input;           // [1..1] once bound
    ffmpeg_avformat_find_stream_info     avformat_find_stream_info;     // [1..1] once bound
    ffmpeg_av_read_frame                 av_read_frame;                 // [1..1] once bound
    ffmpeg_avformat_seek_file            avformat_seek_file;            // [1..1] once bound
    ffmpeg_avformat_close_input          avformat_close_input;          // [1..1] once bound
    ffmpeg_swr_alloc_set_opts2           swr_alloc_set_opts2;           // [1..1] once bound
    ffmpeg_swr_init                      swr_init;                      // [1..1] once bound
    ffmpeg_swr_get_out_samples           swr_get_out_samples;           // [1..1] once bound
    ffmpeg_swr_convert                   swr_convert;                   // [1..1] once bound
    ffmpeg_swr_free                      swr_free;                      // [1..1] once bound
    ffmpeg_sws_getContext                sws_getContext;                // [1..1] once bound
    ffmpeg_sws_scale                     sws_scale;                     // [1..1] once bound
    ffmpeg_sws_freeContext               sws_freeContext;               // [1..1] once bound
} Ffmpeg;

/* First directory containing avcodec-*.dll: --ffmpeg-bin, the exe's directory,
 * ..\..\src\external\FFmpeg\bin relative to the exe, or src\external\FFmpeg\bin
 * relative to the current directory. */
bool locate_ffmpeg_bin(wchar_t *out, size_t out_cap, const wchar_t *override);
bool load_ffmpeg(Ffmpeg *ff, const wchar_t *bindir);

/* Decoder context opened for `stream` of `fmt`; NULL on failure. */
AVCodecContext *open_decoder(const Ffmpeg *ff, const AVFormatContext *fmt, int stream);

void ff_error(const Ffmpeg *ff, int code);

#endif /* FFMPEG_POC_FFMPEG_H */
