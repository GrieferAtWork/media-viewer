#include "../definc.h"
//

#include "test_core.h"
#include "test_phase0_harness.h"

#include "../pixel.h"
#include "../image.h"

/* --------------------------------------------------------------------------
    Phase 0, the pixel type (`src/app/pixel.h`): one 32-bit value holding an
    8-bit BGRA pixel. Both tests are headless - they only read bytes.
    -------------------------------------------------------------------------- */

/* -------------------------------------------------------------- T0.33 */

static void t0_33_pixel_bgra_byte_order(void)
{
    expect(sizeof(pixel_bgra) == 4, "pixel_bgra is %zu bytes, expected 4",
           sizeof(pixel_bgra));

    const int B = 0x12, G = 0x34, R = 0x56, A = 0x78;
    pixel_bgra px = pixel_bgra_of(B, G, R, A);

    /* Writing the pixel stores its channels in B, G, R, A address order: blue
       in the lowest byte, alpha in the highest. */
    union pixel_probe { pixel_bgra px; uint8_t bytes[4]; } probe;
    probe.px = px;
    expect(probe.bytes[0] == B && probe.bytes[1] == G &&
           probe.bytes[2] == R && probe.bytes[3] == A,
           "the stored bytes are %d,%d,%d,%d; expected %d,%d,%d,%d",
           probe.bytes[0], probe.bytes[1], probe.bytes[2], probe.bytes[3],
           B, G, R, A);

    /* Each getter reads back its own byte. */
    expect(pixel_bgra_getb(px) == B && pixel_bgra_getg(px) == G &&
           pixel_bgra_getr(px) == R && pixel_bgra_geta(px) == A,
           "the getters read %d,%d,%d,%d instead of %d,%d,%d,%d",
           pixel_bgra_getb(px), pixel_bgra_getg(px),
           pixel_bgra_getr(px), pixel_bgra_geta(px), B, G, R, A);

    /* A run of pixels is a B8G8R8A8 raster with no padding between them. */
    pixel_bgra row[3] = { pixel_bgra_of(1, 2, 3, 4),
                          pixel_bgra_of(5, 6, 7, 8),
                          pixel_bgra_of(9, 10, 11, 12) };
    const unsigned char* flat = (const unsigned char*)row;
    expect(sizeof(row) == 12, "three pixel_bgra values take %zu bytes", sizeof(row));
    for (int i = 0; i < 3; ++i) {
        const unsigned char* p = flat + i * 4;
        expect(p[0] == 1 + 4 * i && p[1] == 2 + 4 * i &&
               p[2] == 3 + 4 * i && p[3] == 4 + 4 * i,
               "row pixel %d is %d,%d,%d,%d", i, p[0], p[1], p[2], p[3]);
    }

    /* A pixel read out of a raster gives the same channels the raster holds. */
    pixel_bgra from_bytes = pixel_bgra_rd(flat);
    expect(pixel_bgra_getb(from_bytes) == 1 && pixel_bgra_getg(from_bytes) == 2 &&
           pixel_bgra_getr(from_bytes) == 3 && pixel_bgra_geta(from_bytes) == 4,
           "the first raster pixel reads as %d,%d,%d,%d",
           pixel_bgra_getb(from_bytes), pixel_bgra_getg(from_bytes),
           pixel_bgra_getr(from_bytes), pixel_bgra_geta(from_bytes));

    /* The layout matches what the decoders hand over: pixels_to_bgra() trades
       bytes 0 and 2 of an RGBA pixel, and the result packs into pixel_bgra. */
    unsigned char rgba[4] = { (unsigned char)R, (unsigned char)G,
                              (unsigned char)B, (unsigned char)A };
    pixels_to_bgra((pixel_bgra*)rgba, 1);
    pixel_bgra swapped = pixel_bgra_rd(rgba);
    expect(swapped == px, "the swapped RGBA pixel packs as 0x%08x, not 0x%08x",
           (unsigned)swapped, (unsigned)px);
}

/* -------------------------------------------------------------- T0.34 */

static void t0_34_pixel_bgra_helpers(void)
{
    const pixel_bgra base = pixel_bgra_of(0x11, 0x22, 0x33, 0x44);

    struct { int b, g, r, a; } probes[] = {
        { 0xEE, 0x22, 0x33, 0x44 },   /* one channel replaced */
        { 0x00, 0xFF, 0x00, 0xFF },   /* extremes */
        { 0x11, 0x22, 0x33, 0x44 },   /* unchanged */
    };
    for (size_t i = 0; i < countof(probes); ++i) {
        const int pb = probes[i].b, pg = probes[i].g, pr = probes[i].r, pa = probes[i].a;
        pixel_bgra edited = pixel_bgra_witha(pixel_bgra_withr(pixel_bgra_withg(
                                   pixel_bgra_withb(base, pb), pg), pr), pa);
        expect(pixel_bgra_getb(edited) == pb && pixel_bgra_getg(edited) == pg &&
               pixel_bgra_getr(edited) == pr && pixel_bgra_geta(edited) == pa,
               "the four with* edits give %d,%d,%d,%d instead of %d,%d,%d,%d",
               pixel_bgra_getb(edited), pixel_bgra_getg(edited),
               pixel_bgra_getr(edited), pixel_bgra_geta(edited), pb, pg, pr, pa);
        expect(edited == pixel_bgra_of(pb, pg, pr, pa),
               "chained edits give 0x%08x, pixel_bgra_of gives 0x%08x",
               (unsigned)edited, (unsigned)pixel_bgra_of(pb, pg, pr, pa));

        /* Each single edit touches only its own byte. */
        pixel_bgra one = pixel_bgra_withb(base, pb);
        expect(pixel_bgra_getg(one) == 0x22 && pixel_bgra_getr(one) == 0x33 &&
               pixel_bgra_geta(one) == 0x44,
               "pixel_bgra_withb() also changed %d,%d,%d",
               pixel_bgra_getg(one), pixel_bgra_getr(one), pixel_bgra_geta(one));
        one = pixel_bgra_withg(base, pg);
        expect(pixel_bgra_getb(one) == 0x11 && pixel_bgra_getr(one) == 0x33 &&
               pixel_bgra_geta(one) == 0x44,
               "pixel_bgra_withg() also changed %d,%d,%d",
               pixel_bgra_getb(one), pixel_bgra_getr(one), pixel_bgra_geta(one));
        one = pixel_bgra_withr(base, pr);
        expect(pixel_bgra_getb(one) == 0x11 && pixel_bgra_getg(one) == 0x22 &&
               pixel_bgra_geta(one) == 0x44,
               "pixel_bgra_withr() also changed %d,%d,%d",
               pixel_bgra_getb(one), pixel_bgra_getg(one), pixel_bgra_geta(one));
        one = pixel_bgra_witha(base, pa);
        expect(pixel_bgra_getb(one) == 0x11 && pixel_bgra_getg(one) == 0x22 &&
               pixel_bgra_getr(one) == 0x33,
               "pixel_bgra_witha() also changed %d,%d,%d",
               pixel_bgra_getb(one), pixel_bgra_getg(one), pixel_bgra_getr(one));

        /* A replacement lands in the right byte of the stored pixel. */
        pixel_bgra_cell stored;
        pixel_bgra_wr(stored.bytes, edited);
        expect(stored.bytes[0] == (pixel_channel)pb && stored.bytes[1] == (pixel_channel)pg &&
               stored.bytes[2] == (pixel_channel)pr && stored.bytes[3] == (pixel_channel)pa,
               "the edited pixel stores %d,%d,%d,%d",
               stored.bytes[0], stored.bytes[1], stored.bytes[2], stored.bytes[3]);
    }

    /* Out-of-range components keep to their 8 bits and never bleed sideways. */
    pixel_bgra clamped = pixel_bgra_of(256, -1, 300, 1024);
    expect(clamped == pixel_bgra_of(0, 255, 44, 0),
           "pixel_bgra_of(256,-1,300,1024) = 0x%08x, expected 0x%08x",
           (unsigned)clamped, (unsigned)pixel_bgra_of(0, 255, 44, 0));
    expect(pixel_bgra_withb(base, 300) == pixel_bgra_withb(base, 44) &&
           pixel_bgra_witha(base, -1)  == pixel_bgra_witha(base, 255),
           "a with* edit does not mask its component");

    /* Getters and pixel_bgra_of round-trip over every byte pattern. */
    for (unsigned v = 0; v < 256; ++v) {
        pixel_bgra p = pixel_bgra_of(v, 255 - v, v ^ 0x80, (v * 7) & 0xFF);
        expect(pixel_bgra_of(pixel_bgra_getb(p), pixel_bgra_getg(p),
                             pixel_bgra_getr(p), pixel_bgra_geta(p)) == p,
               "the round trip of 0x%08x gives 0x%08x",
               (unsigned)p,
               (unsigned)pixel_bgra_of(pixel_bgra_getb(p), pixel_bgra_getg(p),
                                       pixel_bgra_getr(p), pixel_bgra_geta(p)));
    }
}

const Test phase0_pixel_tests[] = {
    UNIT_TEST("T0.33", "pixel_bgra stores its channels B,G,R,A", t0_33_pixel_bgra_byte_order),
    UNIT_TEST("T0.34", "pixel_bgra_of/get*/with* round trip",    t0_34_pixel_bgra_helpers),
    TEST_TABLE_END,
};
