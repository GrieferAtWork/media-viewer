#ifndef APP_TESTS_FIXTURES_H
#define APP_TESTS_FIXTURES_H

#include <stddef.h>
#include <stdbool.h>

/* --------------------------------------------------------------------------
   fixtures.c - deterministic media fixtures for the self-test suite.

   Every fixture is derived from a seed, so the expected pixels are known
   analytically: fixture_expected_pixel() is the single source of truth used
   by both the writer and the assertions.

   Files are written to build\selftest\media\ before the first assertion runs.
   -------------------------------------------------------------------------- */

void fixtures_prepare(void);

char* fixture_path(const char* name);   /* heap allocated; caller frees */

void fixture_expected_pixel(unsigned int seed, int x, int y,
                            int* r, int* g, int* b, int* a);

bool fixture_write_png (const char* name, int w, int h, unsigned int seed);
bool fixture_write_bmp (const char* name, int w, int h, unsigned int seed);
bool fixture_write_jpg (const char* name, int w, int h, unsigned int seed, int quality);
bool fixture_write_ppm (const char* name, int w, int h, unsigned int seed);
bool fixture_write_pgm (const char* name, int w, int h, unsigned int seed);
bool fixture_write_tga (const char* name, int w, int h, unsigned int seed);

/* PNG shapes that libpng writes: 8-bit grayscale, 8-bit RGBA with a varying
   alpha channel, 16-bit RGB, and an RGBA image whose alpha is zero everywhere
   (only the media background shows through it). A raw uncompressed PSD is
   written by hand. */
bool fixture_write_png_gray (const char* name, int w, int h, unsigned int seed);
bool fixture_write_png_alpha(const char* name, int w, int h, unsigned int seed);
bool fixture_write_png_16   (const char* name, int w, int h, unsigned int seed);
bool fixture_write_png_clear(const char* name, int w, int h);

/* A raw PSD. preview_seed 0 writes no preview block; any other value writes a
   flattened preview (uncompressed, one plane per channel, same dimensions as
   the image) built from that seed, so the preview and the image differ. */
bool fixture_write_psd      (const char* name, int w, int h, unsigned int seed,
                            unsigned int preview_seed);

/* JPEG made of flat 8x8 blocks, each block the seeded colour of its block
   coordinate. Quality 100 means unit quantization tables and no chroma
   subsampling, so a block survives the DCT whole; the YCbCr round trip and the
   decoder's fixed-point IDCT still leave at most one unit per channel. */
bool fixture_write_jpg_blocks(const char* name, int w, int h, unsigned int seed, int quality);

/* A JPEG of flat 8x8 blocks that also carries an EXIF APP1 marker holding a
   complete flat-block JPEG of itself as a single strip - the same shape a
   camera writes. The thumbnail's own pixels are fixture_expected_pixel with
   the thumbnail seed, block-quantised like the main image. */
bool fixture_write_jpg_preview(const char* name, int w, int h, unsigned int seed,
                              int quality, int tw, int th, unsigned int tseed);

/* JPEGs written by libjpeg: a one-channel grayscale file and a four-channel
    CMYK file, both of flat 8x8 blocks. fixture_gray_at and fixture_cmyk_pixel
    are the values the assertions read back; CMYK samples are ink complements
    (0 is full coverage) and a primary is its sample scaled by the key sample. */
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
   back rounds to (sample + 128) / 256, which is not sample >> 8. */
unsigned int fixture_png16_sample(unsigned int seed, int x, int y, int channel);

/* Exact bytes: used to build truncated headers, disguised extensions and
   small text/SVG fixtures whose contents are asserted verbatim. */
bool fixture_write_raw (const char* name, const void* data, size_t len);
bool fixture_replace_open(const char* name, const void* data, size_t len); /* shares read access: usable while a decoder holds the file */
bool fixture_write_txt (const char* name, const char* utf8_text);

/* The same text in one of the encodings the text pane reads: UTF-16 and
   UTF-32 in either endianness, and CP1252. */
bool fixture_write_txt_utf16 (const char* name, const wchar_t* wide, size_t count, bool big_endian);
bool fixture_write_txt_utf32 (const char* name, const wchar_t* wide, size_t count, bool big_endian);
bool fixture_write_txt_cp1252(const char* name, const wchar_t* wide, size_t count);
bool fixture_write_svg (const char* name, int w, int h);

/* Decode any fixture back to RGBA (heap-allocated; caller frees). */
unsigned char* fixture_decode_rgba(const char* path, int* w, int* h);

#endif
