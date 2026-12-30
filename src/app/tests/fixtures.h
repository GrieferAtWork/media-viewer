#ifndef APP_TESTS_FIXTURES_H
#define APP_TESTS_FIXTURES_H

#include <stddef.h>
#include <stdbool.h>
#include <windows.h>
#include "../pixel.h"   /* pixel_bgra */
#include "fixtures_psd.h"

/* --------------------------------------------------------------------------
 * fixtures.c - deterministic media fixtures for the self-test suite.

 * Every fixture is derived from a seed, so the expected pixels are known
 * analytically: fixture_expected_pixel() is the single source of truth used
 * by both the writer and the assertions.

 * Files are written to build\selftest\media\ on the first call of their
 * require_fixture_<name>() function; a test calls the ones it uses.
 * -------------------------------------------------------------------------- */

/* One require function per fixture file. The implementation runs once, no
 * matter how many tests or threads ask for it; the time it takes - and the time
 * a thread waiting for it is parked - is not charged to the running test's
 * budget.

 * DEFINE_REQUIRE_FIXTURE(require_fixture_seed8_png)
 * {
 *     fixture_write_png("seed8.png", 8, 8, 1);
 * } */
void fixture_once(PINIT_ONCE once, void (*impl)(void));

#define DEFINE_REQUIRE_FIXTURE(name) \
    static void name##_impl(void); \
    void name(void) \
    { \
        static INIT_ONCE name##_once = INIT_ONCE_STATIC_INIT; \
        fixture_once(&name##_once, name##_impl); \
    } \
    static void name##_impl(void)

char* fixture_path(const char* name);   /* heap allocated; caller frees */

pixel_bgra fixture_expected_pixel(unsigned int seed, int x, int y);

bool fixture_write_png (const char* name, int w, int h, unsigned int seed);
bool fixture_write_bmp (const char* name, int w, int h, unsigned int seed);
bool fixture_write_jpg (const char* name, int w, int h, unsigned int seed, int quality);
bool fixture_write_ppm (const char* name, int w, int h, unsigned int seed);
bool fixture_write_pgm (const char* name, int w, int h, unsigned int seed);
bool fixture_write_tga (const char* name, int w, int h, unsigned int seed);

/* PNG shapes that libpng writes: 8-bit grayscale, 8-bit RGBA with a varying
 * alpha channel, 16-bit RGB, and an RGBA image whose alpha is zero everywhere
 * (only the media background shows through it). A raw uncompressed PSD is
 * written by hand. */
bool fixture_write_png_gray (const char* name, int w, int h, unsigned int seed);
bool fixture_write_png_alpha(const char* name, int w, int h, unsigned int seed);
bool fixture_write_png_16   (const char* name, int w, int h, unsigned int seed);
bool fixture_write_png_clear(const char* name, int w, int h);

/* A raw PSD. preview_seed 0 writes no preview block; any other value writes a
 * flattened preview (uncompressed, one plane per channel, same dimensions as
 * the image) built from that seed, so the preview and the image differ. */
bool fixture_write_psd      (const char* name, int w, int h, unsigned int seed,
                            unsigned int preview_seed);

/* JPEG made of flat 8x8 blocks, each block the seeded colour of its block
 * coordinate. Quality 100 means unit quantization tables and no chroma
 * subsampling, so a block survives the DCT whole; the YCbCr round trip and the
 * decoder's fixed-point IDCT still leave at most one unit per channel. */
bool fixture_write_jpg_blocks(const char* name, int w, int h, unsigned int seed, int quality);

/* A JPEG of flat 8x8 blocks that also carries an EXIF APP1 marker holding a
 * complete flat-block JPEG of itself as a single strip - the same shape a
 * camera writes. The thumbnail's own pixels are fixture_expected_pixel with
 * the thumbnail seed, block-quantised like the main image. */
bool fixture_write_jpg_preview(const char* name, int w, int h, unsigned int seed,
                              int quality, int tw, int th, unsigned int tseed);

/* JPEGs written by libjpeg: a one-channel grayscale file and a four-channel
 * CMYK file, both of flat 8x8 blocks. fixture_gray_at and fixture_cmyk_pixel
 * are the values the assertions read back; CMYK samples are ink complements
 * (0 is full coverage) and a primary is its sample scaled by the key sample. */
unsigned int fixture_gray_at(unsigned int seed, int x, int y);
bool fixture_write_jpg_gray_blocks(const char* name, int w, int h,
                                  unsigned int seed, int quality);
void fixture_cmyk_pixel(unsigned int seed, int x, int y,
                        int* r, int* g, int* b);
bool fixture_write_jpg_cmyk_blocks(const char* name, int w, int h,
                                  unsigned int seed, int quality);

/* The alpha channel fixture_write_png_alpha stores for (x,y). */
unsigned int fixture_alpha_at(unsigned int seed, int x, int y);

/* The 16-bit sample fixture_write_png_16 stores for (x,y,channel). Reading it
 * back rounds to (sample + 128) / 256, which is not sample >> 8. */
unsigned int fixture_png16_sample(unsigned int seed, int x, int y, int channel);

/* Exact bytes: used to build truncated headers, disguised extensions and
 * small text/SVG fixtures whose contents are asserted verbatim. */
bool fixture_write_raw (const char* name, const void* data, size_t len);
bool fixture_copy_prefix(const char* name, const char* source, size_t keep); /* first `keep` bytes of an existing fixture; 0 copies the whole file */
bool fixture_replace_open(const char* name, const void* data, size_t len); /* shares read access: usable while a decoder holds the file */
bool fixture_write_txt (const char* name, const char* utf8_text);

/* The same text in one of the encodings the text pane reads: UTF-16 and
 * UTF-32 in either endianness, and CP1252. */
bool fixture_write_txt_utf16 (const char* name, const wchar_t* wide, size_t count, bool big_endian);
bool fixture_write_txt_utf32 (const char* name, const wchar_t* wide, size_t count, bool big_endian);
bool fixture_write_txt_cp1252(const char* name, const wchar_t* wide, size_t count);
bool fixture_write_svg (const char* name, int w, int h);

/* Decode any fixture back to RGBA bytes (heap-allocated; caller frees). */
unsigned char* fixture_decode_rgba(const char* path, int* w, int* h);

/* ------------------------------------------------------ required fixtures ---
 * One function per fixture file; the writer runs on the first call.
 * -------------------------------------------------------------------------- */

/* seeded stills, text and type-probe stubs (fixtures_basic.c) */
void require_fixture_seed8_png(void);
void require_fixture_seed8_bmp(void);
void require_fixture_seed8_jpg(void);
void require_fixture_seed8_ppm(void);
void require_fixture_seed8_pgm(void);
void require_fixture_seed8_tga(void);
void require_fixture_seed64_png(void);
void require_fixture_blocks32_jpg(void);
void require_fixture_gray_blocks32_jpg(void);
void require_fixture_cmyk_blocks32_jpg(void);
void require_fixture_handover_jpg(void);
void require_fixture_seed256_jpg(void);
void require_fixture_gray8_png(void);
void require_fixture_alpha8_png(void);
void require_fixture_sample16_png(void);
void require_fixture_sample_psd(void);
void require_fixture_dot_png(void);
void require_fixture_exif_preview_4x_jpg(void);
void require_fixture_exif_preview_jpg(void);
void require_fixture_preview_psd(void);
void require_fixture_seed16_png(void);
void require_fixture_media100x50_ppm(void);
void require_fixture_media1200x600_ppm(void);
void require_fixture_clear8_png(void);
void require_fixture_clear200_png(void);
void require_fixture_header_only_ppm(void);
void require_fixture_truncated_png(void);
void require_fixture_truncated_jpg(void);
void require_fixture_header_only_jpg(void);
void require_fixture_square_svg(void);
void require_fixture_notes_txt(void);
void require_fixture_text_lf_txt(void);
void require_fixture_text_crlf_txt(void);
void require_fixture_text_cr_txt(void);
void require_fixture_text_utf16le_txt(void);
void require_fixture_text_utf16be_txt(void);
void require_fixture_text_utf32le_txt(void);
void require_fixture_text_utf32be_txt(void);
void require_fixture_text_cp1252_txt(void);
void require_fixture_text_utf8bom_txt(void);
void require_fixture_text_utf16le_nul_txt(void);
void require_fixture_text_utf8_nul_txt(void);
void require_fixture_mixed_utf8_txt(void);
void require_fixture_pair_png(void);
void require_fixture_pair_txt(void);
void require_fixture_paircaps_png(void);
void require_fixture_paircaps_txt(void);
void require_fixture_lonely_png(void);
void require_fixture_other_txt(void);
void require_fixture_video_av_txt(void);
void require_fixture_mdpair_png(void);
void require_fixture_mdpair_md(void);
void require_fixture_tallpair_png(void);
void require_fixture_tallpair_txt(void);
void require_fixture_widepair_png(void);
void require_fixture_widepair_txt(void);
void require_fixture_media1200x600_txt(void);
void require_fixture_wrappair_png(void);
void require_fixture_wrappair_txt(void);
void require_fixture_scrollpair_png(void);
void require_fixture_scrollpair_txt(void);
void require_fixture_png_named_as_txt_txt(void);
void require_fixture_clip_mp4(void);
void require_fixture_clip_mkv(void);
void require_fixture_clip_avi(void);
void require_fixture_clip_flv(void);
void require_fixture_extension_only_mov(void);
void require_fixture_empty_png(void);
void require_fixture_truncated_bmp_bmp(void);
void require_fixture_truncated_gif_gif(void);
void require_fixture_one_byte_ppm(void);
void require_fixture_mystery_dat(void);

/* camera raw (fixtures_raw.c) */
void require_fixture_raw_bands_dng(void);
void require_fixture_raw_plain_dng(void);
void require_fixture_raw_short_dng(void);

/* gif (fixtures_gif.c) */
void require_fixture_anim4_gif(void);
void require_fixture_zero_delay_gif(void);
void require_fixture_slow75_gif(void);
void require_fixture_anim_once_gif(void);
void require_fixture_delta_gif(void);
void require_fixture_anim_loop3_gif(void);
void require_fixture_interlaced_gif(void);
void require_fixture_dispose2_gif(void);
void require_fixture_dispose3_gif(void);
void require_fixture_transparent_gif(void);
void require_fixture_local_palette_gif(void);
void require_fixture_gif87a_gif(void);
void require_fixture_short_frame_gif(void);
void require_fixture_zero_frame_gif(void);
void require_fixture_no_palette_gif(void);
void require_fixture_noisy_gif(void);
void require_fixture_cut_frame_gif(void);

/* APNG (fixtures_apng.c) */
void require_fixture_apng4_png(void);
void require_fixture_apng_once_png(void);
void require_fixture_apng_loop3_png(void);
void require_fixture_apng_one_png(void);
void require_fixture_apng_partial_png(void);
void require_fixture_apng_dispose1_png(void);
void require_fixture_apng_dispose2_png(void);
void require_fixture_apng_blend_png(void);
void require_fixture_apng_hole_png(void);
void require_fixture_apng_interlaced_png(void);
void require_fixture_apng_hidden_png(void);
void require_fixture_apng_still_dispose_png(void);
void require_fixture_apng_cut_png(void);
void require_fixture_apng_bad_size_png(void);
void require_fixture_apng_bad_offset_png(void);
void require_fixture_apng_bad_dispose_png(void);
void require_fixture_apng_big_png(void);
void require_fixture_png_interlaced_png(void);

/* SVG (fixtures_svg.c) */
void require_fixture_shapes100_svg(void);
void require_fixture_viewbox64x32_svg(void);
void require_fixture_broken_svg(void);

/* icons and cursors (fixtures_ico.c) */
void require_fixture_icon3_ico(void);
void require_fixture_icon1_ico(void);
void require_fixture_iconpng_ico(void);
void require_fixture_icon256_ico(void);
void require_fixture_icon_type0_ico(void);
void require_fixture_icon_empty_ico(void);
void require_fixture_icon_dir_cut_ico(void);
void require_fixture_icon_rle_ico(void);
void require_fixture_icon_far_ico(void);
void require_fixture_icon_rows_ico(void);
void require_fixture_cursor_arrow_cur(void);
void require_fixture_cursor_png_cur(void);
void require_fixture_cursor_far_cur(void);
void require_fixture_cursor_mono_cur(void);
void require_fixture_cursor_empty_cur(void);
void require_fixture_cursor_ico(void);

/* animated cursors (fixtures_ani.c) */
void require_fixture_ani_spin_ani(void);
void require_fixture_ani_seq_ani(void);
void require_fixture_ani_rate_ani(void);
void require_fixture_ani_sizes_ani(void);
void require_fixture_ani_big_ani(void);
void require_fixture_ani_bad_head_ani(void);
void require_fixture_ani_no_frames_ani(void);
void require_fixture_ani_no_icon_ani(void);
void require_fixture_ani_bad_cur_ani(void);
void require_fixture_ani_bad_seq_ani(void);
void require_fixture_ani_bad_rate_ani(void);
void require_fixture_ani_zero_frames_ani(void);
void require_fixture_ani_zero_steps_ani(void);
void require_fixture_ani_no_flag_ani(void);
void require_fixture_ani_cut_frame_ani(void);
void require_fixture_ani_cut_head_ani(void);

/* video (fixtures_video.c) */
void require_fixture_video10_mkv(void);
void require_fixture_video_av_mkv(void);
void require_fixture_video_noaudio_mkv(void);
void require_fixture_video_24fps_mkv(void);
void require_fixture_audio_last_mkv(void);
void require_fixture_video_long_mkv(void);
void require_fixture_video_100s_mkv(void);
void require_fixture_video_h264_mkv(void);
void require_fixture_video_bands_mkv(void);
void require_fixture_video_tiles_h264_mkv(void);
void require_fixture_video_tiles_txt(void);
void require_fixture_container_webm(void);
void require_fixture_container_m4v(void);
void require_fixture_container_wmv(void);
void require_fixture_container_mpg(void);
void require_fixture_container_m2ts(void);
void require_fixture_container_ts(void);
void require_fixture_container_ogv(void);
void require_fixture_broken_mkv(void);

/* WebP (fixtures_webp.c) */
void require_fixture_webp_still_webp(void);
void require_fixture_webp_alpha_webp(void);
void require_fixture_webp_clear_webp(void);
void require_fixture_webp_spin_webp(void);
void require_fixture_webp_canvas_webp(void);
void require_fixture_webp_outside_webp(void);
void require_fixture_webp_cut_webp(void);

/* PCX (fixtures_pcx.c) */
void require_fixture_pcx_256_pcx(void);
void require_fixture_pcx_ega_pcx(void);
void require_fixture_pcx_mono_pcx(void);
void require_fixture_pcx_rgb_pcx(void);
void require_fixture_pcx_rgba_pcx(void);
void require_fixture_pcx_rgi_pcx(void);
void require_fixture_pcx_runs_pcx(void);
void require_fixture_pcx_two_pcx(void);
void require_fixture_pcx_pages_dcx(void);
void require_fixture_pcx_as_txt_txt(void);
void require_fixture_pcx_planes_pcx(void);
void require_fixture_pcx_no_rle_pcx(void);
void require_fixture_pcx_stride_pcx(void);
void require_fixture_pcx_index_dcx(void);
void require_fixture_pcx_cut_pcx(void);
void require_fixture_not_pcx_pcx(void);

/* TIFF (fixtures_tiff.c) */
void require_fixture_tiff_rgb_tif(void);
void require_fixture_tiff_gray_tif(void);
void require_fixture_tiff_mono_tif(void);
void require_fixture_tiff_cmap_tif(void);
void require_fixture_tiff_rgba_tif(void);
void require_fixture_tiff_packbits_tif(void);
void require_fixture_tiff_lzw_tif(void);
void require_fixture_tiff_jbig_tif(void);
void require_fixture_tiff_lzma_tif(void);
void require_fixture_tiff_zstd_tif(void);
void require_fixture_tiff_lerc_tif(void);
void require_fixture_tiff_strips_tif(void);
void require_fixture_tiff_tiles_tif(void);
void require_fixture_tiff_two_tif(void);
void require_fixture_tiff_as_txt_txt(void);
void require_fixture_tiff_big_tiff(void);
void require_fixture_tiff_be_tif(void);
void require_fixture_tiff_12bit_tif(void);
void require_fixture_tiff_dng_tif(void);
void require_fixture_tiff_cut_tif(void);
void require_fixture_tiff_no_dir_tif(void);
void require_fixture_not_tiff_tif(void);

/* JBIG (fixtures_jbig.c) */
void require_fixture_jbg_mono_jbg(void);
void require_fixture_jbg_wide_jbg(void);
void require_fixture_jbg_gray_jbg(void);
void require_fixture_jbg_gray8_jbg(void);
void require_fixture_jbg_layers_jbg(void);
void require_fixture_jbg_stripes_jbg(void);
void require_fixture_jbg_plain_jbg(void);
void require_fixture_jbg_as_txt_txt(void);
void require_fixture_jbg_cut_jbg(void);
void require_fixture_not_jbig_jbg(void);

/* Lerc (fixtures_lerc.c) */
void require_fixture_lerc_rgb_lerc2(void);
void require_fixture_lerc_gray_lerc2(void);
void require_fixture_lerc_planar_lerc2(void);
void require_fixture_lerc_rgba_lerc2(void);
void require_fixture_lerc_masked_lerc2(void);
void require_fixture_lerc_float_lerc2(void);
void require_fixture_lerc_old_lerc2(void);
void require_fixture_lerc1_world_lerc1(void);
void require_fixture_lerc1_cut_lerc1(void);
void require_fixture_lerc_as_txt_txt(void);
void require_fixture_lerc_cut_lerc2(void);
void require_fixture_not_lerc_lerc2(void);

/* JPEG 2000 (fixtures_j2k.c) */
void require_fixture_jp2_rgb_jp2(void);
void require_fixture_jp2_gray_jp2(void);
void require_fixture_jp2_rgba_jp2(void);
void require_fixture_jp2_tiles_jp2(void);
void require_fixture_j2k_raw_j2c(void);
void require_fixture_jp2_head_only_jp2(void);
void require_fixture_j2k_cut_j2c(void);
void require_fixture_not_jp2_jp2(void);
void require_fixture_jpm_wrapped_jpm(void);
void require_fixture_jpf_wrapped_jpf(void);
void require_fixture_jp2_as_txt_txt(void);

/* JPEG XL (fixtures_jxl.c) */
void require_fixture_jxl_rgb_jxl(void);
void require_fixture_jxl_gray_jxl(void);
void require_fixture_jxl_rgba_jxl(void);
void require_fixture_jxl_thumb_jxl(void);
void require_fixture_jxl_anim_jxl(void);
void require_fixture_jxl_anim_thumb_jxl(void);
void require_fixture_jxl_layers_jxl(void);
void require_fixture_jxl_layers_add_jxl(void);
void require_fixture_jxl_layers_anim_jxl(void);
void require_fixture_jxl_container_jxl(void);
void require_fixture_jxl_head_only_jxl(void);
void require_fixture_jxl_cut_jxl(void);
void require_fixture_not_jxl_jxl(void);
void require_fixture_jxl_as_txt_txt(void);

/* farbfeld (fixtures_ff.c) */
void require_fixture_ff_rgb_ff(void);
void require_fixture_ff_alpha_ff(void);
void require_fixture_ff_16bit_ff(void);
void require_fixture_ff_header_only_ff(void);
void require_fixture_ff_zero_size_ff(void);
void require_fixture_ff_cut_ff(void);
void require_fixture_not_ff_ff(void);
void require_fixture_ff_as_txt_txt(void);

/* JPEG XR (fixtures_jxr.c) */
void require_fixture_jxr_rgb_jxr(void);
void require_fixture_jxr_alpha_jxr(void);
void require_fixture_jxr_gray_jxr(void);
void require_fixture_jxr_16bit_jxr(void);
void require_fixture_jxr_gray16_jxr(void);
void require_fixture_jxr_rgba16_jxr(void);
void require_fixture_jxr_yuv422_jxr(void);
void require_fixture_jxr_yuv420_jxr(void);
void require_fixture_jxr_cmyk_jxr(void);
void require_fixture_jxr_head_only_jxr(void);
void require_fixture_jxr_cut_jxr(void);
void require_fixture_not_jxr_jxr(void);
void require_fixture_jxr_as_txt_txt(void);
void require_fixture_jxr_as_wdp_wdp(void);
void require_fixture_jxr_as_hdp_hdp(void);

/* AVIF (fixtures_avif.c) */
void require_fixture_avif_rgb_avif(void);
void require_fixture_avif_alpha_avif(void);
void require_fixture_avif_gray_avif(void);
void require_fixture_avif_444_avif(void);
void require_fixture_avif_10bit_avif(void);
void require_fixture_avif_anim_avif(void);
void require_fixture_avif_anim_loop_avif(void);
void require_fixture_avif_head_only_avif(void);
void require_fixture_avif_cut_avif(void);
void require_fixture_avif_avis_head_avif(void);
void require_fixture_not_avif_avif(void);
void require_fixture_avif_as_txt_txt(void);
void require_fixture_avif_as_avifs_avifs(void);

/* WBMP (fixtures_wbmp.c) */
void require_fixture_wbmp_plain_wbmp(void);
void require_fixture_wbmp_odd_wbmp(void);
void require_fixture_wbmp_big_wbmp(void);
void require_fixture_wbmp_ext_header_wbmp(void);
void require_fixture_wbmp_header_only_wbmp(void);
void require_fixture_wbmp_cut_wbmp(void);
void require_fixture_wbmp_zero_width_wbmp(void);
void require_fixture_wbmp_zero_width_bin(void);
void require_fixture_wbmp_six_septets_bin(void);
void require_fixture_not_wbmp_wbmp(void);
void require_fixture_wbmp_bad_type_wbmp(void);
void require_fixture_wbmp_odd_bin(void);
void require_fixture_wbmp_as_txt_txt(void);
void require_fixture_wbmp_as_ico_ico(void);
void require_fixture_icon_as_wbmp_wbmp(void);

/* Sun raster (fixtures_rast.c) */
void require_fixture_rast_mono_ras(void);
void require_fixture_rast_4bit_ras(void);
void require_fixture_rast_8bit_ras(void);
void require_fixture_rast_map_rgb_ras(void);
void require_fixture_rast_map_raw_ras(void);
void require_fixture_rast_map_1bit_ras(void);
void require_fixture_rast_map_long_ras(void);
void require_fixture_rast_rgb24_ras(void);
void require_fixture_rast_bgr24_ras(void);
void require_fixture_rast_rgba_ras(void);
void require_fixture_rast_bgra32_ras(void);
void require_fixture_rast_map24_ras(void);
void require_fixture_rast_rle8_ras(void);
void require_fixture_rast_rle1_ras(void);
void require_fixture_rast_rle4_ras(void);
void require_fixture_rast_rle24_ras(void);
void require_fixture_rast_rle32_ras(void);
void require_fixture_rast_rle_long_ras(void);
void require_fixture_rast_alpha0_ras(void);
void require_fixture_rast_alpha_diff_ras(void);
void require_fixture_rast_alpha_flat_ras(void);
void require_fixture_rast_wronglen_ras(void);
void require_fixture_rast_biglen_ras(void);
void require_fixture_rast_two_ras(void);
void require_fixture_rast_zero_w_ras(void);
void require_fixture_rast_zero_h_ras(void);
void require_fixture_rast_bad_depth_ras(void);
void require_fixture_rast_bad_type_ras(void);
void require_fixture_rast_bad_maplen_ras(void);
void require_fixture_rast_map_big_ras(void);
void require_fixture_rast_map_no_type_ras(void);
void require_fixture_rast_huge_field_ras(void);
void require_fixture_rast_type4_ras(void);
void require_fixture_rast_type5_ras(void);
void require_fixture_rast_type65535_ras(void);
void require_fixture_rast_le_ras(void);
void require_fixture_rast_truncated_ras(void);
void require_fixture_rast_cut_ras(void);
void require_fixture_rast_rle_cut_ras(void);
void require_fixture_rast_odd_bin(void);
void require_fixture_rast_as_txt_txt(void);
void require_fixture_png_as_rast_ras(void);
void require_fixture_not_rast_ras(void);

/* SGI (fixtures_sgi.c) */
void require_fixture_sgi_gray_sgi(void);
void require_fixture_sgi_rgb_sgi(void);
void require_fixture_sgi_rgba_sgi(void);
void require_fixture_sgi_rgb16_sgi(void);
void require_fixture_sgi_rgba16_sgi(void);
void require_fixture_sgi_rle_gray_sgi(void);
void require_fixture_sgi_rle_rgb_sgi(void);
void require_fixture_sgi_rle_rgba_sgi(void);
void require_fixture_sgi_rle_rgb16_sgi(void);
void require_fixture_sgi_rle_rgba16_sgi(void);
void require_fixture_sgi_dim1_sgi(void);
void require_fixture_sgi_dim2_sgi(void);
void require_fixture_sgi_rle_maxrun_sgi(void);
void require_fixture_sgi_rle_term8_sgi(void);
void require_fixture_sgi_rle_term16_sgi(void);
void require_fixture_sgi_rle_unsort_sgi(void);
void require_fixture_sgi_scale16_sgi(void);
void require_fixture_sgi_bad_storage_sgi(void);
void require_fixture_sgi_bad_bpc_sgi(void);
void require_fixture_sgi_bad_dim_sgi(void);
void require_fixture_sgi_cmap1_sgi(void);
void require_fixture_sgi_cmap2_sgi(void);
void require_fixture_sgi_cmap3_sgi(void);
void require_fixture_sgi_zsize2_sgi(void);
void require_fixture_sgi_zsize5_sgi(void);
void require_fixture_sgi_zsize_dim2_sgi(void);
void require_fixture_sgi_zero_width_sgi(void);
void require_fixture_sgi_zero_height_sgi(void);
void require_fixture_sgi_truncated_sgi(void);
void require_fixture_sgi_le_sgi(void);
void require_fixture_sgi_cut_sgi(void);
void require_fixture_sgi_rle_tables_sgi(void);
void require_fixture_sgi_rle_extra_sgi(void);
void require_fixture_sgi_rle_short_sgi(void);
void require_fixture_sgi_rle_over_sgi(void);
void require_fixture_sgi_rle_cut_sgi(void);
void require_fixture_sgi_rle_lowoffset_sgi(void);
void require_fixture_sgi_rle_pastend_sgi(void);
void require_fixture_sgi_rle_biglen_sgi(void);
void require_fixture_sgi_huge_sgi(void);
void require_fixture_sgi_odd_bin(void);
void require_fixture_sgi_as_txt_txt(void);
void require_fixture_png_as_sgi_sgi(void);

void require_fixture_dds_rgba(void);
void require_fixture_dds_bgra(void);
void require_fixture_dds_rgb24(void);
void require_fixture_dds_565(void);
void require_fixture_dds_4444(void);
void require_fixture_dds_lum8(void);
void require_fixture_dds_lum16(void);
void require_fixture_dds_a8(void);
void require_fixture_dds_r10a2(void);
void require_fixture_dds_bc1(void);
void require_fixture_dds_bc1_trans(void);
void require_fixture_dds_bc1_ramp(void);
void require_fixture_dds_bc1_opaque(void);
void require_fixture_dds_bc2(void);
void require_fixture_dds_bc3(void);
void require_fixture_dds_bc3_ramp(void);
void require_fixture_dds_dx10(void);
void require_fixture_dds_dx10_bc3(void);
void require_fixture_dds_bc1_odd(void);
void require_fixture_dds_mip(void);
void require_fixture_dds_bad_size(void);
void require_fixture_dds_bad_flags(void);
void require_fixture_dds_zero_size(void);
void require_fixture_dds_bad_pfsize(void);
void require_fixture_dds_bad_bits(void);
void require_fixture_dds_bad_masks(void);
void require_fixture_dds_bad_cc(void);
void require_fixture_dds_bad_dxgi(void);
void require_fixture_dds_bad_bc4(void);
void require_fixture_dds_cut(void);
void require_fixture_dds_short(void);
void require_fixture_dds_odd_bin(void);
void require_fixture_dds_as_txt_txt(void);
void require_fixture_png_as_dds(void);

void require_fixture_pdn_thumb_png(void);
void require_fixture_pdn_one(void);
void require_fixture_pdn_two(void);
void require_fixture_pdn_blend(void);
void require_fixture_pdn_blendname(void);
void require_fixture_pdn_alpha(void);
void require_fixture_pdn_invisible(void);
void require_fixture_pdn_opacity(void);
void require_fixture_pdn_raw(void);
void require_fixture_pdn_order(void);
void require_fixture_pdn_stride(void);
void require_fixture_pdn_clip(void);
void require_fixture_pdn_whole(void);
void require_fixture_pdn_names(void);
void require_fixture_pdn_no_thumb(void);
void require_fixture_pdn_bad_thumb(void);
void require_fixture_pdn_bad_magic(void);
void require_fixture_pdn_bad_xml(void);
void require_fixture_pdn_bad_format(void);
void require_fixture_pdn_bad_index(void);
void require_fixture_pdn_bad_stride(void);
void require_fixture_pdn_bad_length(void);
void require_fixture_pdn_bad_record(void);
void require_fixture_pdn_cut(void);
void require_fixture_pdn_odd_bin(void);
void require_fixture_pdn_as_txt_txt(void);
void require_fixture_not_pdn_pdn(void);
void require_fixture_png_as_pdn(void);

#endif
