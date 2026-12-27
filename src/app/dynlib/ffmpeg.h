/*
 * ffmpeg.h - FFmpeg reached through LoadLibrary/GetProcAddress. Nothing links
 * against it: every entry point is a function pointer in the LibFFmpeg
 * singleton, which comes up the first time a video is opened and is unloaded by
 * ffmpeg_shutdown(). doc/ffmpeg.md. */
#ifndef APP_DYNLIB_FFMPEG_H
#define APP_DYNLIB_FFMPEG_H

#include "../definc.h"

#include <windows.h>
#include <stdbool.h>

/* The real FFmpeg headers first: the ones under include-dyn declare their
 * function-pointer typedefs and #error out without them. They are spelled out
 * as paths, so the pair of same-named headers cannot collide. */
#include "../../external/FFmpeg/include/libavcodec/avcodec.h"
#include "../../external/FFmpeg/include/libavcodec/codec.h"
#include "../../external/FFmpeg/include/libavcodec/codec_id.h"
#include "../../external/FFmpeg/include/libavcodec/packet.h"
#include "../../external/FFmpeg/include/libavformat/avformat.h"
#include "../../external/FFmpeg/include/libavutil/channel_layout.h"
#include "../../external/FFmpeg/include/libavutil/buffer.h"
#include "../../external/FFmpeg/include/libavutil/frame.h"
#include "../../external/FFmpeg/include/libavutil/hwcontext.h"
#include "../../external/FFmpeg/include/libavutil/pixdesc.h"
#include "../../external/FFmpeg/include/libavutil/rational.h"
#include "../../external/FFmpeg/include/libavutil/samplefmt.h"
#include "../../external/FFmpeg/include/libavutil/time.h"
#include "../../external/FFmpeg/include/libswresample/swresample.h"
#include "../../external/FFmpeg/include/libswscale/swscale.h"

#include "../../external/FFmpeg/include-dyn/libavcodec/codec.h"
#include "../../external/FFmpeg/include-dyn/libavcodec/packet.h"
#include "../../external/FFmpeg/include-dyn/libavcodec/avcodec.h"
#include "../../external/FFmpeg/include-dyn/libavformat/avformat.h"
#include "../../external/FFmpeg/include-dyn/libavutil/error.h"
#include "../../external/FFmpeg/include-dyn/libavutil/buffer.h"
#include "../../external/FFmpeg/include-dyn/libavutil/frame.h"
#include "../../external/FFmpeg/include-dyn/libavutil/hwcontext.h"
#include "../../external/FFmpeg/include-dyn/libavutil/log.h"
#include "../../external/FFmpeg/include-dyn/libavutil/pixdesc.h"
#include "../../external/FFmpeg/include-dyn/libswresample/swresample.h"
#include "../../external/FFmpeg/include-dyn/libswscale/swscale.h"

/* Every FFmpeg function the app calls. The handles and the pointers are set
 * together by ffmpeg_require() and released together by ffmpeg_shutdown(). */
typedef struct LibFFmpeg {
    HMODULE avutil;        // [1..1] [owned] [const] the five modules
    HMODULE swresample;    // [1..1] [owned] [const]
    HMODULE swscale;       // [1..1] [owned] [const]
    HMODULE avcodec;       // [1..1] [owned] [const]
    HMODULE avformat;      // [1..1] [owned] [const]

    ffmpeg_av_log_set_level              av_log_set_level;              // [1..1] [const]
    ffmpeg_av_log_set_callback           av_log_set_callback;           // [1..1] [const]
    ffmpeg_av_log_default_callback       av_log_default_callback;       // [1..1] [const]
    ffmpeg_av_strerror                   av_strerror;                   // [1..1] [const]
    ffmpeg_av_frame_alloc                av_frame_alloc;                // [1..1] [const]
    ffmpeg_av_frame_free                 av_frame_free;                 // [1..1] [const]
    ffmpeg_av_frame_copy_props           av_frame_copy_props;           // [1..1] [const]
    ffmpeg_av_pix_fmt_desc_get           av_pix_fmt_desc_get;           // [1..1] [const]
    ffmpeg_av_buffer_unref               av_buffer_unref;               // [1..1] [const]
    ffmpeg_av_hwdevice_ctx_alloc         av_hwdevice_ctx_alloc;         // [1..1] [const]
    ffmpeg_av_hwdevice_ctx_init          av_hwdevice_ctx_init;          // [1..1] [const]
    ffmpeg_av_hwdevice_ctx_create        av_hwdevice_ctx_create;        // [1..1] [const]
    ffmpeg_av_hwframe_transfer_data      av_hwframe_transfer_data;      // [1..1] [const]
    ffmpeg_avcodec_find_decoder          avcodec_find_decoder;          // [1..1] [const]
    ffmpeg_avcodec_find_decoder_by_name  avcodec_find_decoder_by_name;  // [1..1] [const]
    ffmpeg_avcodec_get_hw_config         avcodec_get_hw_config;         // [1..1] [const]
    ffmpeg_avcodec_alloc_context3        avcodec_alloc_context3;        // [1..1] [const]
    ffmpeg_avcodec_parameters_to_context avcodec_parameters_to_context; // [1..1] [const]
    ffmpeg_avcodec_open2                 avcodec_open2;                 // [1..1] [const]
    ffmpeg_avcodec_free_context          avcodec_free_context;          // [1..1] [const]
    ffmpeg_avcodec_send_packet           avcodec_send_packet;           // [1..1] [const]
    ffmpeg_avcodec_receive_frame         avcodec_receive_frame;         // [1..1] [const]
    ffmpeg_avcodec_flush_buffers         avcodec_flush_buffers;         // [1..1] [const]
    ffmpeg_av_packet_alloc               av_packet_alloc;               // [1..1] [const]
    ffmpeg_av_packet_ref                 av_packet_ref;                 // [1..1] [const]
    ffmpeg_av_packet_unref               av_packet_unref;               // [1..1] [const]
    ffmpeg_av_packet_free                av_packet_free;                // [1..1] [const]
    ffmpeg_avformat_open_input           avformat_open_input;           // [1..1] [const]
    ffmpeg_avformat_find_stream_info     avformat_find_stream_info;     // [1..1] [const]
    ffmpeg_av_find_best_stream           av_find_best_stream;           // [1..1] [const]
    ffmpeg_av_read_frame                 av_read_frame;                 // [1..1] [const]
    ffmpeg_avformat_seek_file            avformat_seek_file;            // [1..1] [const]
    ffmpeg_avformat_close_input          avformat_close_input;          // [1..1] [const]
    ffmpeg_av_guess_frame_rate           av_guess_frame_rate;           // [1..1] [const]
    ffmpeg_swr_alloc_set_opts2           swr_alloc_set_opts2;           // [1..1] [const]
    ffmpeg_swr_init                      swr_init;                      // [1..1] [const]
    ffmpeg_swr_get_out_samples           swr_get_out_samples;           // [1..1] [const]
    ffmpeg_swr_convert                   swr_convert;                   // [1..1] [const]
    ffmpeg_swr_free                      swr_free;                      // [1..1] [const]
    ffmpeg_sws_getContext                sws_getContext;                // [1..1] [const]
    ffmpeg_sws_scale                     sws_scale;                     // [1..1] [const]
    ffmpeg_sws_freeContext               sws_freeContext;               // [1..1] [const]
} LibFFmpeg;

/* The singleton, brought up on the first call: the DLLs are located next to the
 * executable and bound there. NULL when that fails; the reason is in the calling
 * thread's last-error slot. Subsequent calls return the same object without
 * loading anything again. */
LibFFmpeg* ffmpeg_require(void);   // [lock]

/* FFmpeg's message for a return code, as a heap string (NULL when the code has
 * no text). */
char*     ffmpeg_error_text(const LibFFmpeg* ff, int code);

/* Decoder context for `stream` of `fmt`, opened with `codec` (NULL: the decoder
 * FFmpeg picks for that stream). NULL on failure, with the reason in the calling
 * thread's last-error slot. */
AVCodecContext* ffmpeg_open_decoder(const LibFFmpeg* ff, const AVFormatContext* fmt,
                                    int stream, const AVCodec* codec);

#ifndef WITHOUT_TESTS
/* FFmpeg's own messages: with capture on they are collected instead of printed.
 * test_ffmpeg_log_text() returns everything collected since the capture started
 * (heap string, collector emptied). Tests that expect an FFmpeg error capture;
 * everything else keeps the default stderr output. */
void      test_ffmpeg_capture_logs(bool on);
char*     test_ffmpeg_log_text(void);
#endif // !WITHOUT_TESTS

#endif /* APP_DYNLIB_FFMPEG_H */
