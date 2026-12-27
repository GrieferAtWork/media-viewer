#include "../application_windows.h"
#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "test_phase7_controls.h"

#include "../window.h"
#include "../render.h"
#include "../media.h"
#include "../vieworder.h"
#include "../ui_bar.h"
#include "../ui_menu.h"
#include "../icons.h"
#include "../icon_ids.h"
#include "../input.h"
#include "../config.h"
#include "../util.h"
#include "../stubs.h"

#include <stdlib.h>
#include <string.h>

/* --------------------------------------------------------------------------
   Phase 7, the command glyphs: the icon resources embedded in the executable,
   how big a glyph a box allows, how the glyph is blended into the pixels
   underneath it, and how buttons and menu entries show it.

   Glyph pixels are checked against `test_icon_mask()` - the coverage the drawing
   code reads - so the assertions follow the resource itself.
   -------------------------------------------------------------------------- */

/* Luminance distance from the surface below that counts as ink. */
#define INK_LUM_DISTANCE 40

typedef struct Surface {
    HDC             dc;         /* [0..1] [owned] the surface to draw on */
    HBITMAP         dib;        /* [0..1] [owned] the bitmap it selects */
    unsigned char*  bits;       /* [0..w * h * 4] top-down B,G,R,A */
    int w, h;
} Surface;

static int lum(int r, int g, int b)
{
    return (r * 299 + g * 587 + b * 114) / 1000;
}

static void surface_pixel(const Surface* s, int x, int y, int* r, int* g, int* b)
{
    const unsigned char* p = s->bits + ((size_t)y * (size_t)s->w + (size_t)x) * 4;
    *r = p[2]; *g = p[1]; *b = p[0];
}

/* The surface bits are top-down BGRA, so they are a frame as it is. */
static Frame surface_view(const Surface* s)
{
    return test_frame_view((const pixel_bgra*)s->bits, s->w, s->h);
}

static void surface_fill(Surface* s, int r, int g, int b)
{
    for (int i = 0; i < s->w * s->h; ++i) {
        s->bits[i * 4 + 0] = (unsigned char)b;
        s->bits[i * 4 + 1] = (unsigned char)g;
        s->bits[i * 4 + 2] = (unsigned char)r;
        s->bits[i * 4 + 3] = 255;
    }
}

static bool surface_open(int w, int h, int r, int g, int b, Surface* s)
{
    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = w;
    bmi.bmiHeader.biHeight      = -h;
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = NULL;
    s->dib = CreateDIBSection(NULL, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!s->dib || !bits) { if (s->dib) gle_warnif(!DeleteObject(s->dib)); return false; }

    s->dc   = CreateCompatibleDC(NULL);
    gle_warnif(SelectObject(s->dc, s->dib) == HGDI_ERROR);
    s->bits = (unsigned char*)bits;
    s->w    = w;
    s->h    = h;
    surface_fill(s, r, g, b);
    return true;
}

static void surface_close(Surface* s)
{
    if (s->dc)  { gle_warnif(SelectObject(s->dc, NULL) == HGDI_ERROR); gle_warnif(!DeleteDC(s->dc)); }
    if (s->dib) gle_warnif(!DeleteObject(s->dib));
    s->dc = NULL; s->dib = NULL; s->bits = NULL;
}

/* Cell of a `size` x `size` mask holding the largest coverage. */
static int mask_max_cell(const unsigned char* mask, int size)
{
    int best = 0, at = 0;
    for (int i = 0; i < size * size; ++i)
        if (mask[i] > best) { best = mask[i]; at = i; }
    return at;
}

/* Command behind a control-bar slot. */
static Command bar_slot_command(BarSlot slot)
{
    switch (slot) {
        case SLOT_PREV:       return CMD_PREV;
        case SLOT_NEXT:       return CMD_NEXT;
        case SLOT_FULLSCREEN: return CMD_TOGGLE_FULLSCREEN;
        case SLOT_PLAYPAUSE:  return CMD_PLAY_PAUSE;
        case SLOT_ZOOMFIT:    return CMD_ZOOM_CYCLE;
        case SLOT_ZOOMIN:     return CMD_ZOOM_IN;
        default:              return CMD_ZOOM_OUT;
    }
}

/* Paint a band button into `s` the way WM_DRAWITEM does. */
static bool draw_bar_button(Window* win, BarSlot slot, Surface* s)
{
    int w = 0, h = 0;
    if (!test_ui_bar_control_geometry(window_bar(win), slot, NULL, NULL, &w, &h)) return false;

    DRAWITEMSTRUCT dis;
    memset(&dis, 0, sizeof(dis));
    dis.CtlType       = ODT_BUTTON;
    dis.CtlID         = (UINT)UI_BAR_CONTROL_ID(slot);
    dis.itemAction    = ODA_DRAWENTIRE;
    dis.hwndItem      = ui_bar_control(window_bar(win), slot);
    dis.hDC           = s->dc;
    dis.rcItem.right  = w;
    dis.rcItem.bottom = h;
    dis.itemState     = test_ui_bar_control_enabled(window_bar(win), slot) ? 0 : ODS_DISABLED;

    ui_bar_draw_item(window_bar(win), &dis);
    return true;
}

/* Paint menu entry `index` of the level under `parent` (-1 = top level) into
   `s` over its `w` x `h` rectangle, the way WM_DRAWITEM does. `state` is the
   DRAWITEMSTRUCT item state. */
static void draw_menu_item(Window* win, int parent, int index, Surface* s, int w, int h, unsigned state)
{
    DRAWITEMSTRUCT dis;
    memset(&dis, 0, sizeof(dis));
    dis.CtlType       = ODT_MENU;
    dis.itemID        = (UINT)test_ui_menu_item_id(window_menu(win), parent, index);
    dis.itemAction    = ODA_DRAWENTIRE;
    dis.hDC           = s->dc;
    dis.rcItem.right  = w;
    dis.rcItem.bottom = h;
    dis.itemState     = state;

    ui_menu_draw_item(window_menu(win), &dis);
}

/* Total luminance distance of every pixel from the entry's face colour. */
static long long ink_contrast(const Surface* s)
{
    int face_r, face_g, face_b;
    surface_pixel(s, 0, 0, &face_r, &face_g, &face_b);
    int face_lum = lum(face_r, face_g, face_b);

    long long total = 0;
    for (int y = 0; y < s->h; ++y) {
        for (int x = 0; x < s->w; ++x) {
            int r, g, b;
            surface_pixel(s, x, y, &r, &g, &b);
            int d = lum(r, g, b) - face_lum;
            if (d < 0) d = -d;
            total += d;
        }
    }
    return total;
}

/* Ink inside a glyph box: cells whose luminance stands away from the face.
   Reports the ink's bounding box and its centre of mass. */
static int ink_extent(const Surface* s, int gx, int gy, int gs,
                      int face_lum, int* x0, int* y0, int* x1, int* y1, int* cx, int* cy)
{
    int n = 0, sx = 0, sy = 0;
    *x0 = gs; *y0 = gs; *x1 = -1; *y1 = -1;
    for (int y = 0; y < gs; ++y) {
        for (int x = 0; x < gs; ++x) {
            int r, g, b;
            surface_pixel(s, gx + x, gy + y, &r, &g, &b);
            int d = lum(r, g, b) - face_lum;
            if (d < 0) d = -d;
            if (d >= INK_LUM_DISTANCE) {
                ++n; sx += x; sy += y;
                if (x < *x0) *x0 = x; if (x > *x1) *x1 = x;
                if (y < *y0) *y0 = y; if (y > *y1) *y1 = y;
            }
        }
    }
    if (n) { *cx = sx / n; *cy = sy / n; }
    return n;
}

/* Bounding box of the covered cells of a mask. */
static void mask_bbox(const unsigned char* mask, int size, int* x0, int* y0, int* x1, int* y1)
{
    *x0 = size; *y0 = size; *x1 = -1; *y1 = -1;
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
            if (mask[(size_t)y * size + x]) {
                if (x < *x0) *x0 = x; if (x > *x1) *x1 = x;
                if (y < *y0) *y0 = y; if (y > *y1) *y1 = y;
            }
}

/* --------------------------------------------------------------- T7.28 */

/* Commands with a control carry an embedded glyph; commands belonging to a
   dialog that is not on screen carry none. A glyph never touches the edge of
   its box, and its coverage stays the same fraction of the box from 16 px to
   96 px. */
static void t7_28_embedded_glyphs(Window* win)
{
    static unsigned char a[96 * 96], b[96 * 96];

    int items = test_ui_menu_item_count(window_menu(win));
    expect(items > 0, "the context menu has no entries");
    for (int i = 0; i < items; ++i) {
        if (test_ui_menu_item_spacer(window_menu(win), i)) continue;
        int icon = test_ui_menu_item_icon_at(window_menu(win), -1, i);
        expect(icon && test_icon_mask_id(icon, 32, a),
               "the menu entry \"%s\" has no glyph", test_ui_menu_item_text(window_menu(win), i));
    }

    static const Command no_glyph[] = { CMD_NONE, CMD_RENAME_CONFIRM,
                                        CMD_RENAME_CANCEL, CMD_SETTINGS_CLOSE,
                                        CMD_TIME_LABEL_MODE };
    for (size_t i = 0; i < countof(no_glyph); ++i)
        expect(!test_icon_mask(no_glyph[i], 32, a),
               "command %d has a glyph without having a control", (int)no_glyph[i]);

    int with_glyph[CMD_COUNT], n = 0;
    for (Command cmd = 1; cmd < CMD_COUNT; ++cmd) {
        if (!test_icon_mask(cmd, 32, a)) continue;
        with_glyph[n++] = cmd;

        int covered = 0;
        for (int y = 0; y < 32; ++y)
            for (int x = 0; x < 32; ++x)
                if (a[(size_t)y * 32 + x]) ++covered;
        expect(covered * 20 > 32 * 32 && covered * 20 < 19 * 32 * 32,
               "the glyph of command %d fills %d of 1024 cells at 32 px", cmd, covered);
        if (test_failure_count()) test_failure_mask(a, 32, 32, NULL, 0, 0);

        long long f16 = 0, f96 = 0;
        test_icon_mask(cmd, 16, a);
        for (int i = 0; i < 16 * 16; ++i) f16 += a[i];
        test_icon_mask(cmd, 96, b);
        for (int i = 0; i < 96 * 96; ++i) f96 += b[i];
        /* Average coverage per cell: f16/256 against f96/9216. */
        long long diff = f16 * 36 - f96;
        if (diff < 0) diff = -diff;
        expect(diff <= 6 * 9216,
               "command %d averages %lld/256 coverage at 16 px and %lld/9216 at 96 px",
               cmd, f16, f96);
        if (test_failure_count()) test_failure_mask(a, 16, 16, b, 96, 96);
    }

    expect(n > 15, "only %d commands have a glyph", n);

    /* No two commands share a glyph. */
    for (int i = 0; i < n; ++i) {
        test_icon_mask(with_glyph[i], 24, a);
        for (int j = i + 1; j < n; ++j) {
            test_icon_mask(with_glyph[j], 24, b);
            bool same = true;
            for (int k = 0; k < 24 * 24; ++k) if (a[k] != b[k]) { same = false; break; }
            expect(!same, "commands %d and %d are drawn with the same glyph",
                   (int)with_glyph[i], (int)with_glyph[j]);
            if (test_failure_count()) test_failure_mask(a, 24, 24, b, 24, 24);
        }
    }
}

/* --------------------------------------------------------------- T7.101 */

/* A glyph is the largest square that fits its box minus the margin on each
   side, scaled with the DPI; nothing is drawn when no square is left. */
static void t7_101_glyph_size_rules(void)
{
    expect(icon_square_size(36, 24, 2, 96)  == 20, "a 36x24 box at 100 DPI holds a %d px glyph",
           icon_square_size(36, 24, 2, 96));
    expect(icon_square_size(24, 36, 2, 96)  == 20, "the shorter side sets the glyph size");
    expect(icon_square_size(40, 40, 0, 96)  == 40, "with no margin the glyph fills the box");
    expect(icon_square_size(6,  6,  2, 96)  == 2,  "a 6 px box with 2 px margin holds %d px",
           icon_square_size(6, 6, 2, 96));
    expect(icon_square_size(4,  4,  2, 96)  == 0,  "a 4 px box with 2 px margin holds no glyph");
    expect(icon_square_size(0, 10,  2, 96)  == 0,  "an empty box holds no glyph");
    expect(icon_square_size(20, 20, 10, 96) == 0,  "a margin as wide as the box leaves nothing");
    expect(icon_square_size(72, 48, 2, 192) == 40, "a 48 px box at 200 DPI holds a %d px glyph",
           icon_square_size(72, 48, 2, 192));
    expect(icon_square_size(7,  7,  2, 150) == 1,  "a 7 px box with 2 logical margin px holds %d px",
           icon_square_size(7, 7, 2, 150));

    static unsigned char mask[128 * 128];
    expect(test_icon_mask(CMD_PREV, 1, mask),   "a glyph is unavailable at 1 px");
    expect(test_icon_mask(CMD_PREV, 20, mask),  "a glyph is unavailable at 20 px");
    expect(test_icon_mask(CMD_PREV, 128, mask), "a request bigger than the images draws a glyph");
    expect(!test_icon_mask(CMD_PREV, 0, mask),  "size 0 returns a glyph");
}

/* --------------------------------------------------------------- T7.30 */

/* icon_draw() blends the glyph into whatever is already on the target: each
   cell is the pixel beneath it moved toward the ink by its coverage. */
static void t7_30_blending_is_exact(void)
{
    const int S = 32, X = 8, Y = 8;
    Surface s;
    if (!surface_open(48, 48, 70, 130, 190, &s)) {
        expect(false, "the test surface could not be created");
        return;
    }

    unsigned char mask[32 * 32];
    expect(test_icon_mask(CMD_ZOOM_IN, S, mask), "no glyph for the zoom-in command at 32 px");
    expect(icon_draw(s.dc, CMD_ZOOM_IN, X, Y, S, color_bgr_of(0, 0, 255)), "icon_draw failed");

    pixel_bgra want[48 * 48];
    int full = 0, partial = 0;
    for (int y = 0; y < 48; ++y) {
        for (int x = 0; x < 48; ++x) {
            int er = 70, eg = 130, eb = 190;
            if (x >= X && x < X + S && y >= Y && y < Y + S) {
                int a = mask[(size_t)(y - Y) * S + (size_t)(x - X)];
                er = (70 * (255 - a) + 255 * a) / 255;
                eg = (130 * (255 - a) +   0 * a) / 255;
                eb = (190 * (255 - a) +   0 * a) / 255;
                if (a == 255) ++full;
                else if (a > 0) ++partial;
            }
            want[(size_t)y * 48 + (size_t)x] = pixel_bgra_of((unsigned char)eb,
                                                             (unsigned char)eg,
                                                             (unsigned char)er, 255);
        }
    }
    expect_pixels_like((const pixel_bgra*)s.bits, want, 48, 48, 0,
                       "the glyph blended into the surface");
    expect(full > 0, "the zoom-in glyph has no fully covered cell at 32 px");
    expect(partial > 0, "the zoom-in glyph has no anti-aliased cell at 32 px");
    if (test_failure_count()) test_failure_mask(mask, S, S, NULL, 0, 0);

    /* A command without a glyph draws nothing. */
    surface_fill(&s, 70, 130, 190);
    expect(!icon_draw(s.dc, CMD_SETTINGS_CLOSE, X, Y, S, color_bgr_of(0, 0, 0)),
           "icon_draw drew something for a command without a glyph");
    Frame face = surface_view(&s);
    expect_region_rgb_is(&face, 0, 0, 47, 47, pixel_bgra_of(190, 130, 70, 255), 0,
                         "drawing a glyph-less command changed the surface");

    surface_close(&s);
}

/* --------------------------------------------------------------- T7.31 */

/* icon_draw_contrast(cfg) picks the ink from the surface the glyph sits on: the
   configured UI colour when it reads against that surface, the opposite
   extreme when it is too close to it. With a dim, that ink is mixed towards
   the surface - what a disabled control uses. */
static void t7_31_contrast_ink(void)
{
    Config* cfg = app_config(test_app());
    const int S = 32;
    Surface s;
    if (!surface_open(S, S, 0, 0, 0, &s)) {
        expect(false, "the test surface could not be created");
        return;
    }

    unsigned char mask[32 * 32];
    expect(test_icon_mask(CMD_ZOOM_IN, S, mask), "no glyph for the zoom-in command at 32 px");
    int cell = mask_max_cell(mask, S);
    int cov  = mask[cell];
    int fx = cell % S, fy = cell / S;

    /* The check compares the fully-covered cell with the ink blended into the
       face, so it pins the ink down wherever coverage is at its maximum. */
    struct { int fr, fg, fb, ir, ig, ib; } cases[] = {
        { 230, 230, 230,   10,  10,  10 },   /* light face  -> display background */
        {  20,  20,  20,  250, 250, 250 },   /* dark face   -> text colour */
        { 230, 230, 230,  200, 200, 200 },   /* too close   -> black */
        { 100, 100, 100,   60,  60,  60 },   /* too close   -> white */
    };
    static const int expected_ink[4][3] = {
        {  10,  10,  10 }, { 250, 250, 250 }, { 0, 0, 0 }, { 255, 255, 255 }
    };

    for (int i = 0; i < 4; ++i) {
        test_config_set_colour(cfg, "display-background",
                               color_bgr_of(cases[i].ib, cases[i].ig, cases[i].ir));
        test_config_set_colour(cfg, "text-color",
                               color_bgr_of(cases[i].ib, cases[i].ig, cases[i].ir));
        surface_fill(&s, cases[i].fr, cases[i].fg, cases[i].fb);

        for (int dim = 0; dim <= DISABLED_INK_DIM; dim += DISABLED_INK_DIM) {
            surface_fill(&s, cases[i].fr, cases[i].fg, cases[i].fb);
            expect(icon_draw_contrast(cfg, s.dc, CMD_ZOOM_IN, 0, 0, S, dim),
                   "icon_draw_contrast failed");

            int ir = expected_ink[i][0], ig = expected_ink[i][1], ib = expected_ink[i][2];
            if (dim) {
                ir = (ir * (100 - dim) + cases[i].fr * dim) / 100;
                ig = (ig * (100 - dim) + cases[i].fg * dim) / 100;
                ib = (ib * (100 - dim) + cases[i].fb * dim) / 100;
            }

            int er = (cases[i].fr * (255 - cov) + ir * cov) / 255;
            int eg = (cases[i].fg * (255 - cov) + ig * cov) / 255;
            int eb = (cases[i].fb * (255 - cov) + ib * cov) / 255;

            int r, g, b;
            surface_pixel(&s, fx, fy, &r, &g, &b);
            expect(r == er && g == eg && b == eb,
                   "glyph ink of dim %d on a (%d,%d,%d) face is (%d,%d,%d), expected (%d,%d,%d)",
                   dim, cases[i].fr, cases[i].fg, cases[i].fb, r, g, b, er, eg, eb);
        }
    }

    surface_close(&s);
}

/* --------------------------------------------------------------- T7.32 */

/* Every control-bar button paints the glyph of the command it carries: the ink
   covers the cells the glyph fills, inside the box the layout gives it. */
static void t7_32_bar_button_glyphs(Window* win)
{
    require_fixture_media100x50_ppm();
    static const BarSlot slots[] = { SLOT_PREV, SLOT_NEXT, SLOT_FULLSCREEN,
                                     SLOT_ZOOMFIT, SLOT_ZOOMIN, SLOT_ZOOMOUT };
    static const char* names[] = { "Prev", "Next", "Fullscreen", "Zoom", "+", "-" };
    window_set_fullscreen(win, false);
    test_p7_bar_always();
    Frame* f = test_scene(win, "media100x50.ppm", 1200, 600);

    unsigned char mask[64 * 64];

    for (size_t i = 0; i < countof(slots); ++i) {
        BarSlot slot = slots[i];
        const char* name = names[i];
        int w = 0, h = 0;
        expect(test_ui_bar_control_geometry(window_bar(win), slot, NULL, NULL, &w, &h),
               "the \"%s\" button is not on the band", name);

        Surface s;
        expect(surface_open(w, h, 0, 0, 0, &s), "no surface for the \"%s\" button", name);
        draw_bar_button(win, slot, &s);

        int gx, gy, gs;
        expect(test_ui_bar_control_glyph(window_bar(win), slot, &gx, &gy, &gs), "the \"%s\" button has no glyph box", name);
        if (gs <= 0) { surface_close(&s); continue; }

        expect(gs == icon_square_size(w, h, 2, window_dpi(win)),
               "the \"%s\" glyph is %d px in a %dx%d box", name, gs, w, h);
        expect(gx == (w - gs) / 2 && gy == (h - gs) / 2,
               "the \"%s\" glyph is not centred in its %dx%d button", name, gx, gy, w, h);

        Command cmd = bar_slot_command(slot);
        /* The zoom button shows the glyph of the zoom rule it is in, not the
           command it carries. */
        bool has_mask = slot == SLOT_ZOOMFIT
                      ? test_icon_mask_id(icon_id_for_zoom_mode(
                            transform_mode(media_view(render_media(window_render(win))))), gs, mask)
                      : test_icon_mask(cmd, gs, mask);
        expect(has_mask, "no glyph is available for the \"%s\" button at %d px", name, gs);

        int fr, fg, fb;
        surface_pixel(&s, gx, gy, &fr, &fg, &fb);
        int face = lum(fr, fg, fb);
        pixel_bgra face_px = pixel_bgra_of((unsigned char)fb, (unsigned char)fg,
                                          (unsigned char)fr, 255);
        Frame view = surface_view(&s);

        /* Cells the glyph leaves empty keep the button's face. */
        int stray = 0, stray_x = -1, stray_y = -1;
        for (int y = 0; y < gs; ++y) {
            for (int x = 0; x < gs; ++x) {
                if (mask[(size_t)y * gs + x]) continue;
                int r, g, b;
                surface_pixel(&s, gx + x, gy + y, &r, &g, &b);
                int d = lum(r, g, b) - face;
                if (d < 0) d = -d;
                if (d >= INK_LUM_DISTANCE) {
                    ++stray;
                    if (stray_x < 0) { stray_x = gx + x; stray_y = gy + y; }
                }
            }
        }
        expect(stray == 0, "the \"%s\" button has %d ink cells where its glyph is empty", name, stray);
        if (test_failure_count())
            test_failure_image(&view, gx, gy, gx + gs - 1, gy + gs - 1, stray_x, stray_y);

        int mx0, my0, mx1, my1, ix0, iy0, ix1, iy1, cx, cy;
        mask_bbox(mask, gs, &mx0, &my0, &mx1, &my1);
        int ink = ink_extent(&s, gx, gy, gs, face, &ix0, &iy0, &ix1, &iy1, &cx, &cy);
        expect_region_ink(&view, gx, gy, gx + gs - 1, gy + gs - 1, face_px, 1,
                          "the button paints no glyph");
        expect(ix0 >= mx0 - 2 && ix1 <= mx1 + 2 && iy0 >= my0 - 2 && iy1 <= my1 + 2,
               "the \"%s\" glyph is inked from (%d,%d) to (%d,%d), its mask covers (%d,%d) to (%d,%d)",
               name, ix0, iy0, ix1, iy1, mx0, my0, mx1, my1);
        if (test_failure_count())
            test_failure_image(&view, gx, gy, gx + gs - 1, gy + gs - 1, -1, -1);

        surface_close(&s);
    }

    test_frame_free(f);
}

/* --------------------------------------------------------------- T7.82 */

/* The time label carries no glyph: its letters are inked on the face, within the
   text width the layout gave the control. */
static void t7_82_time_label_is_lettered(Window* win)
{
    require_fixture_video_long_mkv();
    window_set_fullscreen(win, false);
    test_p7_bar_always();
    Frame* f = test_scene(win, "video_long.mkv", 1200, 600);

    int w = 0, h = 0;
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_TIME, NULL, NULL, &w, &h),
           "the time label is not on the band");

    Surface s;
    expect(surface_open(w, h, 0, 0, 0, &s), "no surface for the time label");
    draw_bar_button(win, SLOT_TIME, &s);

    char*  text  = test_p7_control_text(win, SLOT_TIME);
    int    tw    = ui_bar_label_text_width(window_bar(win), text);
    expect(tw > 0, "the label \"%s\" measures %d px", text, tw);

    int x0 = (w - tw) / 2, x1 = (w + tw) / 2;
    int m  = 3;                         /* clear of the button's frame line */
    if (x0 < m) x0 = m;
    if (x1 > w - m) x1 = w - m;

    long long sum = 0;
    int cells = 0;
    for (int y = m; y < h - m; ++y)
        for (int x = x0; x < x1; ++x) {
            int r, g, b;
            surface_pixel(&s, x, y, &r, &g, &b);
            sum += lum(r, g, b);
            ++cells;
        }
    int face = cells ? (int)(sum / cells) : 128;

    int ink = 0, ix0 = x1, ix1 = x0, iy0 = h, iy1 = 0;
    for (int y = m; y < h - m; ++y) {
        for (int x = x0; x < x1; ++x) {
            int r, g, b;
            surface_pixel(&s, x, y, &r, &g, &b);
            int d = lum(r, g, b) - face;
            if (d < 0) d = -d;
            if (d < INK_LUM_DISTANCE) continue;
            ++ink;
            if (x < ix0) ix0 = x;
            if (x > ix1) ix1 = x;
            if (y < iy0) iy0 = y;
            if (y > iy1) iy1 = y;
        }
    }

    expect(ink > 0, "the label \"%s\" is not inked on its face (face %d)", text, face);
    expect(ix1 - ix0 + 1 <= tw, "the ink spans %d px inside a %d px text box", ix1 - ix0 + 1, tw);
    expect(iy1 - iy0 + 1 <= h - 2 * m, "the ink runs %d rows in a %d row face", iy1 - iy0 + 1, h);
    if (test_failure_count()) {
        Frame view = surface_view(&s);
        test_failure_image(&view, x0, m, x1 - 1, h - m - 1, ix0 <= ix1 ? ix0 : -1,
                           ix0 <= ix1 ? iy0 : -1);
    }

    free(text);
    surface_close(&s);
    test_frame_free(f);
}

/* --------------------------------------------------------------- T7.33 */

/* A disabled button is painted in the system's disabled state and shows its
   glyph dimmed towards that face, the way a greyed menu entry is. */
static void t7_33_disabled_button_keeps_its_glyph(Window* win)
{
    require_fixture_seed16_png();
    require_fixture_seed8_png();
    Config* cfg = window_config(win);
    window_set_fullscreen(win, false);
    test_p7_bar_always();
    Frame* f = test_scene(win, "seed8.png", 1200, 600);

    char* path1 = fixture_path("seed8.png");
    char* path2 = fixture_path("seed16.png");
    const char* order[2] = { path1, path2 };
    vo_seed(window_view_order(win), order, 2, path1);
    ui_invalidate(window_render(win));

    int w = 0, h = 0;
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_PREV, NULL, NULL, &w, &h), "Prev is not on the band");

    Surface on, off;
    expect(surface_open(w, h, 0, 0, 0, &on), "no surface for the enabled Prev button");
    draw_bar_button(win, SLOT_PREV, &on);
    expect(test_ui_bar_control_enabled(window_bar(win), SLOT_PREV), "Prev is disabled although looping is on");

    config_set(cfg, "loop-vieworder", "false");
    vo_set_index(window_view_order(win), 0);
    ui_invalidate(window_render(win));

    expect(surface_open(w, h, 0, 0, 0, &off), "no surface for the disabled Prev button");
    draw_bar_button(win, SLOT_PREV, &off);
    expect(!test_ui_bar_control_enabled(window_bar(win), SLOT_PREV), "Prev is enabled at the first item with looping off");

    int gx, gy, gs;
    expect(test_ui_bar_control_glyph(window_bar(win), SLOT_PREV, &gx, &gy, &gs), "the disabled Prev button has no glyph box");

    unsigned char mask[64 * 64];
    expect(test_icon_mask(CMD_PREV, gs, mask), "no glyph for the Prev button at %d px", gs);

    int r, g, b;
    surface_pixel(&on,  gx, gy, &r, &g, &b);
    int face_on = lum(r, g, b);
    surface_pixel(&off, gx, gy, &r, &g, &b);
    int face_off = lum(r, g, b);
    expect(face_on != face_off,
           "the disabled button is painted with the face of the enabled one (%d)", face_on);

    /* Strongest ink each button shows: the disabled one stands closer to its
       own face than the enabled one does to the face it is drawn on. */
    int ink_on = 0, ink_off = 0;
    for (int y = 0; y < gs; ++y) {
        for (int x = 0; x < gs; ++x) {
            if (!mask[(size_t)y * gs + x]) continue;
            int rr, gg, bb, d;
            surface_pixel(&on,  gx + x, gy + y, &rr, &gg, &bb);
            d = lum(rr, gg, bb) - face_on;
            if (d < 0) d = -d;
            if (d > ink_on) ink_on = d;

            surface_pixel(&off, gx + x, gy + y, &rr, &gg, &bb);
            d = lum(rr, gg, bb) - face_off;
            if (d < 0) d = -d;
            if (d > ink_off) ink_off = d;
        }
    }
    expect(ink_off > 0, "the disabled Prev button shows no glyph");
    expect(ink_off < ink_on, "the disabled glyph ink stands %d away from its face, the enabled one %d",
           ink_off, ink_on);

    int ix0, iy0, ix1, iy1, cx, cy;
    int ink = ink_extent(&off, gx, gy, gs, face_off, &ix0, &iy0, &ix1, &iy1, &cx, &cy);
    expect(ink > 0, "the disabled Prev button shows no glyph");
    if (test_failure_count()) {
        Frame view = surface_view(&off);
        test_failure_image(&view, gx, gy, gx + gs - 1, gy + gs - 1, -1, -1);
    }

    surface_close(&on);
    surface_close(&off);
    free(path1);
    free(path2);
    test_frame_free(f);
}

/* --------------------------------------------------------------- T7.34 */

/* A menu entry is measured and drawn around its glyph: the glyph sits in the
   left margin and the label starts after it. */
static void t7_34_menu_entries(Window* win)
{
    int dpi   = (int)window_dpi(win);
    int items = test_ui_menu_item_count(window_menu(win));
    expect(items > 0, "the context menu is empty");

    int widest_at = -1, narrowest_at = -1;
    int widest = 0, narrowest = 0;

    for (int i = 0; i < items; ++i) {
        if (test_ui_menu_item_spacer(window_menu(win), i)) continue;
        UINT_PTR item_id = test_ui_menu_item_id(window_menu(win), -1, i);
        int icon = test_ui_menu_item_icon_at(window_menu(win), -1, i);

        int gx, gy, gs;
        expect(test_ui_menu_item_glyph(window_menu(win), i, &gx, &gy, &gs), "menu entry %d has no glyph", i);
        expect(gs == dpi_scale(20, dpi), "entry %d's glyph is %d px, expected %d",
               i, gs, dpi_scale(20, dpi));
        expect(gx == dpi_scale(8, dpi), "the glyph of entry %d is not in the left margin", i);

        MEASUREITEMSTRUCT mis;
        memset(&mis, 0, sizeof(mis));
        mis.CtlType = ODT_MENU;
        mis.itemID  = (UINT)item_id;
        ui_menu_measure_item(window_menu(win), &mis);
        int w = (int)mis.itemWidth, h = (int)mis.itemHeight;

        expect(h == gs + 2 * dpi_scale(4, dpi), "entry %d is %d px tall, glyph plus padding", i, h);
        expect(gy == (h - gs) / 2, "the glyph of entry %d is not vertically centred", i);
        expect(w >= gx + gs + dpi_scale(8, dpi), "entry %d (%d px) leaves no room for its label", i, w);

        unsigned char mask[64 * 64];
        expect(test_icon_mask_id(icon, gs, mask), "no glyph is available for menu entry %d at %d px", i, gs);

        Surface s;
        expect(surface_open(w, h, 0, 0, 0, &s), "no surface for menu entry %d", i);
        draw_menu_item(win, -1, i, &s, w, h, 0);

        int br, bg, bb;
        surface_pixel(&s, 0, 0, &br, &bg, &bb);

        /* The face right outside the glyph box: the menu background, or the
           tinted square an active zoom rule carries behind its glyph. */
        int fr, fg, fb;
        surface_pixel(&s, gx - 1, gy - 1, &fr, &fg, &fb);

        int ink = 0, mismatch = 0, bad_x = -1, bad_y = -1;
        for (int y = 0; y < gs; ++y) {
            for (int x = 0; x < gs; ++x) {
                int r, g, b;
                surface_pixel(&s, gx + x, gy + y, &r, &g, &b);
                if (!mask[(size_t)y * gs + x]) {
                    if (r != fr || g != fg || b != fb) {
                        ++mismatch;
                        if (bad_x < 0) { bad_x = gx + x; bad_y = gy + y; }
                    }
                } else if (r != br || g != bg || b != bb) {
                    ++ink;
                }
            }
        }
        expect(mismatch == 0, "menu entry %d inks %d cells its glyph leaves empty", i, mismatch);
        expect(ink > 0, "menu entry %d shows no glyph", i);
        if (test_failure_count()) {
            Frame view = surface_view(&s);
            test_failure_image(&view, gx, gy, gx + gs - 1, gy + gs - 1, bad_x, bad_y);
        }

        bool label = false;
        for (int y = 0; y < h && !label; ++y)
            for (int x = gx + gs; x < w; ++x) {
                int r, g, b;
                surface_pixel(&s, x, y, &r, &g, &b);
                if (r != br || g != bg || b != bb) { label = true; break; }
            }
        expect(label, "menu entry %d (\"%s\") paints no label", i, test_ui_menu_item_text(window_menu(win), i));

        if (widest == 0 || w > widest)      { widest = w; widest_at = i; }
        if (narrowest == 0 || w < narrowest){ narrowest = w; narrowest_at = i; }
        surface_close(&s);
    }

    expect(widest > narrowest, "every menu entry is %d px wide", widest);
    expect(strlen(test_ui_menu_item_text(window_menu(win), widest_at)) >
           strlen(test_ui_menu_item_text(window_menu(win), narrowest_at)),
           "the widest entry (%d px) has a shorter label than the narrowest one (%d px)",
           widest, narrowest);
}

/* --------------------------------------------------------------- T7.35 */

/* The label of a menu entry is set in the configured UI font: a larger
   ui-font-size makes the entry wider, the glyph size stays the same. */
static void t7_35_menu_font_size(Window* win)
{
    Config* cfg = window_config(win);
    int index = test_p7_menu_index_of(win, CMD_SHOW_IN_EXPLORER);
    expect(index >= 0, "the menu has no \"Show in Explorer\" entry");

    MEASUREITEMSTRUCT mis;
    int narrow_px = 0, wide_px = 0, gs_narrow = 0, gs_wide = 0;

    config_set(cfg, "ui-font-size", "10");
    memset(&mis, 0, sizeof(mis));
    mis.CtlType = ODT_MENU;
    mis.itemID  = (UINT)(MENU_COMMAND_BASE + CMD_SHOW_IN_EXPLORER);
    ui_menu_measure_item(window_menu(win), &mis);
    narrow_px = (int)mis.itemWidth;
    expect(test_ui_menu_item_glyph(window_menu(win), index, NULL, NULL, &gs_narrow), "the entry has no glyph");

    config_set(cfg, "ui-font-size", "28");
    memset(&mis, 0, sizeof(mis));
    mis.CtlType = ODT_MENU;
    mis.itemID  = (UINT)(MENU_COMMAND_BASE + CMD_SHOW_IN_EXPLORER);
    ui_menu_measure_item(window_menu(win), &mis);
    wide_px = (int)mis.itemWidth;
    test_ui_menu_item_glyph(window_menu(win), index, NULL, NULL, &gs_wide);

    expect(wide_px > narrow_px, "ui-font-size 28 gives a %d px entry, ui-font-size 10 gives %d px",
           wide_px, narrow_px);
    expect(gs_narrow == gs_wide && gs_wide > 0,
          "the glyph changed size with the font: %d -> %d", gs_narrow, gs_wide);

}

/* --------------------------------------------------------------- T7.36 */

/* Glyph drawing reuses one scratch surface: rendering every button and menu
   entry over and over creates no GDI objects that stay behind. */
static const BarSlot k_glyph_slots[] = { SLOT_PREV, SLOT_NEXT, SLOT_FULLSCREEN,
                                        SLOT_ZOOMFIT, SLOT_ZOOMIN, SLOT_ZOOMOUT };

/* Every band button, menu entry and icon mask drawn once. */
static void draw_every_glyph(Window* win, int items, Surface* band, unsigned char* mask)
{
    for (size_t i = 0; i < countof(k_glyph_slots); ++i)
        draw_bar_button(win, k_glyph_slots[i], band);

    for (int i = 0; i < items; ++i) {
        MEASUREITEMSTRUCT mis;
        memset(&mis, 0, sizeof(mis));
        mis.CtlType = ODT_MENU;
        mis.itemID  = (UINT)test_ui_menu_item_id(window_menu(win), -1, i);
        ui_menu_measure_item(window_menu(win), &mis);

        Surface m;
        if (surface_open((int)mis.itemWidth, (int)mis.itemHeight, 0, 0, 0, &m)) {
            draw_menu_item(win, -1, i, &m, (int)mis.itemWidth, (int)mis.itemHeight, 0);
            surface_close(&m);
        }
    }

    for (Command cmd = 1; cmd < CMD_COUNT; ++cmd) test_icon_mask(cmd, 96, mask);
}

static void t7_36_glyph_drawing_leaks_nothing(Window* win)
{
    require_fixture_media100x50_ppm();
    window_set_fullscreen(win, false);
    test_p7_bar_always();
    Frame* f = test_scene(win, "media100x50.ppm", 1200, 600);
    int items = test_ui_menu_item_count(window_menu(win));

    int bw = 0, bh = 0;
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_PREV, NULL, NULL, &bw, &bh), "the band has no buttons");
    Surface s;
    expect(surface_open(bw, bh, 0, 0, 0, &s), "no surface for the band buttons");

    unsigned char mask[96 * 96];

    /* The first pass builds the surfaces the drawing keeps afterwards. */
    draw_every_glyph(win, items, &s, mask);

    size_t before = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    for (int pass = 0; pass < 5; ++pass) draw_every_glyph(win, items, &s, mask);
    surface_close(&s);
    size_t after = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);

    expect(after <= before, "drawing glyphs left %zu GDI objects behind", after - before);
    test_frame_free(f);
}

/* --------------------------------------------------------------- T7.46 */

/* A greyed entry is painted dimmed: the same entry drawn with ODS_DISABLED
   stands away from its face less than the enabled one, and is not blank. */
static void t7_46_greyed_menu_entries_are_dimmed(Window* win)
{
    require_fixture_seed8_png();
    window_set_fullscreen(win, false);
    Frame* f = test_scene(win, "seed8.png", 600, 400);

    char* a = fixture_path("seed8.png");
    const char* order[1] = { a };
    vo_seed(window_view_order(win), order, 1, a);

    int prev_at = test_p7_menu_index_of(win, CMD_PREV);
    expect(prev_at >= 0, "the menu has no Prev entry");
    expect(!test_ui_menu_item_enabled(window_menu(win), prev_at), "Prev is not greyed for a file with no neighbours");

    MEASUREITEMSTRUCT mis;
    memset(&mis, 0, sizeof(mis));
    mis.CtlType = ODT_MENU;
    mis.itemID  = (UINT)(MENU_COMMAND_BASE + CMD_PREV);
    ui_menu_measure_item(window_menu(win), &mis);
    int w = (int)mis.itemWidth, h = (int)mis.itemHeight;

    Surface s;
    expect(surface_open(w, h, 0, 0, 0, &s), "no surface for the menu entry");

    draw_menu_item(win, -1, prev_at, &s, w, h, 0);
    long long usable = ink_contrast(&s);
    surface_fill(&s, 0, 0, 0);

    draw_menu_item(win, -1, prev_at, &s, w, h, ODS_DISABLED);
    long long greyed = ink_contrast(&s);
    surface_close(&s);

    expect(greyed < usable, "the greyed entry contrasts %lld, the usable one %lld",
           greyed, usable);
    expect(greyed > 0, "the greyed entry paints nothing at all");

    free(a);
    test_frame_free(f);
}

/* --------------------------------------------------------------- T7.93 */

/* Ink inside the square drawn behind entry `index`'s glyph, outside the glyph
   mask itself: 0 when the entry carries no mark. A mark that disagrees with
   `active` is recorded with the drawn entry as the review image. */
static int menu_entry_mark_ink(Window* win, int parent, int index, bool active)
{
    MEASUREITEMSTRUCT mis;
    memset(&mis, 0, sizeof(mis));
    mis.CtlType = ODT_MENU;
    mis.itemID  = (UINT)test_ui_menu_item_id(window_menu(win), parent, index);
    ui_menu_measure_item(window_menu(win), &mis);
    int w = (int)mis.itemWidth, h = (int)mis.itemHeight;

    int gx, gy, gs;
    if (!test_ui_menu_item_glyph_at(window_menu(win), parent, index, &gx, &gy, &gs)) return 0;

    unsigned char mask[64 * 64];
    int icon = test_ui_menu_item_icon_at(window_menu(win), parent, index);
    if (!icon || !test_icon_mask_id(icon, gs, mask)) return 0;

    Surface s;
    if (!surface_open(w, h, 0, 0, 0, &s)) return 0;
    draw_menu_item(win, parent, index, &s, w, h, 0);

    int br, bg, bb;
    surface_pixel(&s, 0, 0, &br, &bg, &bb);

    int dpi = (int)window_dpi(win);
    int pad = dpi_scale(2, dpi);

    int ink = 0;
    for (int y = gy - pad; y < gy + gs + pad; ++y) {
        for (int x = gx - pad; x < gx + gs + pad; ++x) {
            if (mask[(size_t)(y - gy) * gs + (x - gx)]) continue;   /* glyph ink */
            int r, g, b;
            surface_pixel(&s, x, y, &r, &g, &b);
            if (r != br || g != bg || b != bb) ++ink;
        }
    }

    if (active != (ink > 0)) {
        expect(active == (ink > 0),
               "entry \"%s\" is %s but paints %d marked px",
               test_ui_menu_item_text_at(window_menu(win), parent, index),
               active ? "active" : "inactive", ink);
        Frame view = surface_view(&s);
        test_failure_image(&view, gx, gy, gx + gs - 1, gy + gs - 1, -1, -1);
    }

    surface_close(&s);
    return ink;
}

/* Only the zoom-rule entry whose rule the media is under paints a tinted square
   behind its glyph; the mark moves with the rule. */
static void t7_93_the_active_zoom_rule_is_marked(Window* win)
{
    require_fixture_media100x50_ppm();
    test_p7_bar_always();
    Frame* f = test_scene(win, "media100x50.ppm", 600, 400);

    static const Command rules[] = { CMD_ZOOM_AUTO, CMD_ZOOM_FIT, CMD_ZOOM_FILL, CMD_ZOOM_HUNDRED };
    const size_t n = countof(rules);

    for (size_t i = 0; i < n; ++i) {
        input_execute_command(win, rules[i]);

        int marked = 0;
        for (size_t j = 0; j < n; ++j) {
            int parent = 0, at = 0;
            expect(test_p7_menu_spot(win, rules[j], &parent, &at),
                   "the menu has no entry for command %d", (int)rules[j]);

            bool active = test_ui_menu_item_active_at(window_menu(win), parent, at);
            int ink = menu_entry_mark_ink(win, parent, at, active);
            if (ink > 0) ++marked;
        }
        expect(marked == 1, "%d zoom-rule entries are marked while rule %d is in effect",
               marked, (int)rules[i]);
    }

    test_frame_free(f);
}

/* --------------------------------------------------------------- T7.63 */

/* The width in pixels of an icon's colour image. */
static int icon_image_size(HICON icon)
{
    if (!icon) return 0;

    ICONINFO ii;
    if (!GetIconInfo(icon, &ii) || !ii.hbmColor) return 0;

    BITMAP bm;
    int size = 0;
    if (GetObject(ii.hbmColor, sizeof(bm), &bm) > 0) size = bm.bmWidth;

    gle_warnif(!DeleteObject(ii.hbmMask));
    gle_warnif(!DeleteObject(ii.hbmColor));
    return size;
}

/* The application icon is embedded in the executable and the window class
   registers it: drawn on a white surface its panel is dark, its rounded
   corners stay empty. */
static void t7_63_application_icon_is_registered(Window* win)
{
    HICON icon = app_icon_handle(32);
    expect(icon != NULL, "the executable carries no application icon");
    if (!icon) return;

    Surface s;
    expect(surface_open(32, 32, 255, 255, 255, &s), "no surface for the application icon");

    DrawIconEx(s.dc, 0, 0, icon, 32, 32, 0, NULL, DI_NORMAL);

    int r, g, b;
    surface_pixel(&s, 16, 16, &r, &g, &b);
    expect(lum(r, g, b) < 128, "the icon centre is not the dark panel: %d", lum(r, g, b));

    surface_pixel(&s, 0, 0, &r, &g, &b);
    expect(lum(r, g, b) == 255, "the rounded corner is not transparent: %d", lum(r, g, b));
    if (test_failure_count()) {
        Frame view = surface_view(&s);
        test_failure_image(&view, 0, 0, 31, 31, 16, 16);
    }

    surface_close(&s);

    wchar_t cls[64];
    if (app_GetClassNameW(test_app(), window_handle(win), cls, (int)countof(cls)) <= 0) {
        expect(false, "the window has no class name");
        return;
    }

    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    expect(GetClassInfoExW(GetModuleHandleW(NULL), cls, &wc) && wc.hIcon != NULL,
           "the window class is registered without an icon");

    /* The registered sizes are the ones the shell draws at, so the icon is
       never rescaled. */
    expect(icon_image_size(wc.hIcon) == GetSystemMetrics(SM_CXICON),
           "the class icon is %d px, not the system icon size %d",
           icon_image_size(wc.hIcon), GetSystemMetrics(SM_CXICON));
    expect(icon_image_size(wc.hIconSm) == GetSystemMetrics(SM_CXSMICON),
           "the class small icon is %d px, not the system small-icon size %d",
           icon_image_size(wc.hIconSm), GetSystemMetrics(SM_CXSMICON));
}

/* --------------------------------------------------------------- T7.64 */

/* A monitor change hands the window icons of the sizes the new monitor draws
   them at. */
static void t7_64_window_icons_follow_the_monitor_dpi(Window* win)
{
    RECT wr;
    expect(app_GetWindowRect(test_app(), window_handle(win), &wr), "the window has no rect");

    UINT dpi = 192;
    app_SendMessageW(test_app(), window_handle(win), WM_DPICHANGED, MAKELONG(96, dpi), (LPARAM)&wr);

    int want_small = GetSystemMetricsForDpi(SM_CXSMICON, dpi);
    int want_big   = GetSystemMetricsForDpi(SM_CXICON, dpi);

    HICON hsmall = (HICON)app_SendMessageW(test_app(), window_handle(win), WM_GETICON, ICON_SMALL, 0);
    HICON hbig   = (HICON)app_SendMessageW(test_app(), window_handle(win), WM_GETICON, ICON_BIG, 0);

    expect(icon_image_size(hsmall) == want_small,
           "after a DPI change the small icon is %d px, not %d",
           icon_image_size(hsmall), want_small);
    expect(icon_image_size(hbig) == want_big,
           "after a DPI change the big icon is %d px, not %d",
           icon_image_size(hbig), want_big);
}

/* --------------------------------------------------------------- T7.106 */

/* Ink of one column of a coverage mask. */
static int mask_column_ink(const unsigned char* mask, int size, int x)
{
    int sum = 0;
    for (int y = 0; y < size; ++y) sum += mask[(size_t)y * size + x];
    return sum;
}

/* The seek pair is one double arrow mirrored in the middle of the grid: the
   side the arrow points at ends in a point, the other in the base of a
   triangle. */
static void t7_106_seek_glyphs_point_the_right_way(void)
{
    static unsigned char back[32 * 32], fwd[32 * 32];
    const int S = 32;

    expect(test_icon_mask(CMD_SEEK_BACK,    S, back), "seek back has no glyph");
    expect(test_icon_mask(CMD_SEEK_FORWARD, S, fwd),  "seek forward has no glyph");

    int x0, y0, x1, y1;
    mask_bbox(back, S, &x0, &y0, &x1, &y1);
    expect(x0 >= 0 && x1 < S, "the seek-back glyph touches the edge of its box");
    int back_left  = mask_column_ink(back, S, x0);
    int back_right = mask_column_ink(back, S, x1);

    mask_bbox(fwd, S, &x0, &y0, &x1, &y1);
    int fwd_left  = mask_column_ink(fwd, S, x0);
    int fwd_right = mask_column_ink(fwd, S, x1);

    expect(back_left < back_right,
           "the seek-back glyph ends in a base on the left (%d) and a point on the right (%d)",
           back_left, back_right);
    expect(fwd_left > fwd_right,
           "the seek-forward glyph ends in a point on the left (%d) and a base on the right (%d)",
           fwd_left, fwd_right);
    expect(back_left < fwd_left && back_right > fwd_right,
           "the seek glyphs are not mirror images (left %d against %d, right %d against %d)",
           back_left, fwd_left, back_right, fwd_right);
}

/* --------------------------------------------------------------- T7.98 */

/* The glyph cache and the scratch surface are shared by every window, so
    windows painted on different threads take turns: each draw ends up exactly
    as it would have on its own, whatever size its glyph asks for. */
typedef struct GlyphThread {
    Surface              s;                    /* its own surface to paint on */
    Command              cmd;
    int                  size;
    color_bgr            ink;
    const unsigned char* mask;                 /* coverage taken before the run */
    int                  rounds;
    bool                 ok;
} GlyphThread;

static DWORD WINAPI glyph_thread(void* arg)
{
    TRACE_THREAD_CRASHES_BEGIN();
    GlyphThread* t = (GlyphThread*)arg;
    t->ok = true;

    for (int i = 0; i < t->rounds; ++i) {
        surface_fill(&t->s, 120, 160, 200);
        if (!icon_draw(t->s.dc, t->cmd, 0, 0, t->size, t->ink))
            t->ok = false;
    }
    TRACE_THREAD_CRASHES_END("glyph-draw test thread");
    return 0;
}

static void t7_98_glyphs_survive_concurrent_draws(void)
{
    static const Command cmds[4]   = { CMD_PREV, CMD_NEXT, CMD_ZOOM_IN, CMD_SETTINGS };
    static const int     sizes[4]  = { 32, 48, 64, 96 };
    static const color_bgr inks[4] = { color_bgr_of(0, 0, 255), color_bgr_of(0, 255, 0),
                                       color_bgr_of(255, 0, 0), color_bgr_of(0, 255, 255) };
    static unsigned char masks[4][96 * 96];
    GlyphThread threads[4];
    HANDLE      joined[4];

    for (int i = 0; i < 4; ++i) {
        expect(test_icon_mask(cmds[i], sizes[i], masks[i]),
               "no glyph for command %d at %d px", (int)cmds[i], sizes[i]);
        if (!surface_open(sizes[i], sizes[i], 120, 160, 200, &threads[i].s)) {
            expect(false, "the test surface could not be created");
            return;
        }
        threads[i].cmd   = cmds[i];
        threads[i].size  = sizes[i];
        threads[i].ink   = inks[i];
        threads[i].mask  = masks[i];
        threads[i].rounds = 20;
        threads[i].ok    = false;

        joined[i] = CreateThread(NULL, 0, glyph_thread, &threads[i], 0, NULL);
        expect(joined[i] != NULL, "the glyph thread could not be started");
    }

    for (int i = 0; i < 4; ++i) {
        DWORD waited = WaitForSingleObject(joined[i], 2000);
        expect(waited == WAIT_OBJECT_0, "glyph thread %d did not finish (%d)", i, (int)waited);
        gle_warnif(!CloseHandle(joined[i]));
    }

    for (int i = 0; i < 4; ++i) {
        expect(threads[i].ok, "thread %d reported a failed draw", i);

        int size = threads[i].size;
        pixel_bgra* want = (pixel_bgra*)malloc((size_t)size * (size_t)size * sizeof(pixel_bgra));
        expect(want != NULL, "out of memory for the expected glyph");
        if (want) {
            for (int y = 0; y < size; ++y) {
                for (int x = 0; x < size; ++x) {
                    int a = threads[i].mask[(size_t)y * (size_t)size + (size_t)x];
                    int er = (120 * (255 - a) + color_bgr_getr(threads[i].ink) * a) / 255;
                    int eg = (160 * (255 - a) + color_bgr_getg(threads[i].ink) * a) / 255;
                    int eb = (200 * (255 - a) + color_bgr_getb(threads[i].ink) * a) / 255;
                    want[(size_t)y * (size_t)size + (size_t)x] =
                        pixel_bgra_of((unsigned char)eb, (unsigned char)eg,
                                      (unsigned char)er, 255);
                }
            }
            expect_pixels_like((const pixel_bgra*)threads[i].s.bits, want, size, size, 0,
                               "the glyph thread %d drew");
            free(want);
        }
        surface_close(&threads[i].s);
    }

    /* The cache came out of the run unchanged: the masks read afterwards are
       the masks read before it. */
    for (int i = 0; i < 4; ++i) {
        unsigned char after[96 * 96];
        expect(test_icon_mask(cmds[i], sizes[i], after),
               "the glyph of command %d at %d px is gone after the run",
               (int)cmds[i], sizes[i]);
        int differs = 0;
        for (int i2 = 0; i2 < sizes[i] * sizes[i]; ++i2)
            if (after[i2] != masks[i][i2]) ++differs;
        expect(differs == 0, "the cache for command %d changed in %d cells", (int)cmds[i], differs);
        if (test_failure_count())
            test_failure_mask(after, sizes[i], sizes[i], masks[i], sizes[i], sizes[i]);
    }
}

/* --------------------------------------------------------------- T7.99 */

/* The play/pause button carries the glyph of the action a click takes: the pause
   mark while the media runs, the play mark when it is stopped. Its menu header
   keeps the combined glyph; the entry inside it carries the dedicated one. */
static void t7_99_play_pause_glyph_follows_the_run(Window* win)
{
    require_fixture_anim4_gif();
    test_p7_bar_always();
    Frame* f = test_scene(win, "anim4.gif", 800, 400);
    ui_invalidate(window_render(win));

    UIMenu* m = window_menu(win);
    int header = -1;
    expect(test_ui_menu_header_of(m, CMD_PLAY_PAUSE, &header), "the layout has no Play / pause header");
    expect(test_ui_menu_item_icon_at(m, -1, header) == CMD_ICON_PLAY_PAUSE,
           "the header's glyph is %d, expected the combined one",
           test_ui_menu_item_icon_at(m, -1, header));

    unsigned char mask[96 * 96];

    for (int pass = 0; pass < 2; ++pass) {
        bool running = pass == 1;
        Command want_cmd = running ? CMD_PAUSE : CMD_PLAY;
        int want_glyph   = running ? CMD_ICON_PAUSE : CMD_ICON_PLAY;

        ui_bar_set_playing(window_bar(win), running);
        expect(ui_bar_playing(window_bar(win)) == running,
               "the run is %s after setting it to %s",
               ui_bar_playing(window_bar(win)) ? "going" : "stopped",
               running ? "going" : "stopped");

        expect(ui_bar_play_pause_glyph(window_bar(win)) == want_glyph,
               "the play/pause button's glyph is %d, expected %d",
               ui_bar_play_pause_glyph(window_bar(win)), want_glyph);

        int w = 0, h = 0, gx = 0, gy = 0, gs = 0;
        expect(test_ui_bar_control_geometry(window_bar(win), SLOT_PLAYPAUSE, NULL, NULL, &w, &h),
               "the play/pause button is not on the band");
        expect(test_ui_bar_control_glyph(window_bar(win), SLOT_PLAYPAUSE, &gx, &gy, &gs),
               "the play/pause button has no glyph box");

        Surface s;
        expect(surface_open(w, h, 0, 0, 0, &s), "no surface for the play/pause button");
        draw_bar_button(win, SLOT_PLAYPAUSE, &s);

        expect(test_icon_mask_id(want_glyph, gs, mask), "glyph %d is unavailable at %d px",
               want_glyph, gs);

        int fr, fg, fb;
        surface_pixel(&s, gx, gy, &fr, &fg, &fb);
        int face = lum(fr, fg, fb);

        int stray = 0, bad_x = -1, bad_y = -1;
        for (int y = 0; y < gs; ++y) {
            for (int x = 0; x < gs; ++x) {
                if (mask[(size_t)y * gs + x]) continue;
                int r, g, b;
                surface_pixel(&s, gx + x, gy + y, &r, &g, &b);
                int d = lum(r, g, b) - face;
                if (d < 0) d = -d;
                if (d >= INK_LUM_DISTANCE) {
                    ++stray;
                    if (bad_x < 0) { bad_x = gx + x; bad_y = gy + y; }
                }
            }
        }
        expect(stray == 0, "the button inks %d cells glyph %d leaves empty", stray, want_glyph);
        if (test_failure_count()) {
            Frame view = surface_view(&s);
            test_failure_image(&view, gx, gy, gx + gs - 1, gy + gs - 1, bad_x, bad_y);
        }

        int mx0, my0, mx1, my1, ix0, iy0, ix1, iy1, cx, cy;
        mask_bbox(mask, gs, &mx0, &my0, &mx1, &my1);
        int ink = ink_extent(&s, gx, gy, gs, face, &ix0, &iy0, &ix1, &iy1, &cx, &cy);
        expect(ink > 0, "the button paints no glyph");
        if (test_failure_count()) {
            Frame view = surface_view(&s);
            test_failure_image(&view, gx, gy, gx + gs - 1, gy + gs - 1, -1, -1);
        }
        expect(ix0 >= mx0 - 2 && ix1 <= mx1 + 2 && iy0 >= my0 - 2 && iy1 <= my1 + 2,
               "the button's ink spans (%d,%d) to (%d,%d), glyph %d covers (%d,%d) to (%d,%d)",
               ix0, iy0, ix1, iy1, want_glyph, mx0, my0, mx1, my1);
        if (test_failure_count()) {
            Frame view = surface_view(&s);
            test_failure_image(&view, gx, gy, gx + gs - 1, gy + gs - 1, ix0, iy0);
        }
        surface_close(&s);

        /* The sub-menu holds the entry whose action the state calls for, with the
           dedicated glyph; the other one is gone. */
        int parent = 0, at = 0;
        expect(test_p7_menu_spot(win, want_cmd, &parent, &at),
              "the sub-menu has no %s entry", running ? "Pause" : "Play");
        expect(parent == header, "the %s entry sits under header %d, not %d",
             running ? "Pause" : "Play", parent, header);
        expect(test_ui_menu_item_icon_at(m, parent, at) == want_glyph,
              "the sub-menu entry's glyph is %d, expected %d",
              test_ui_menu_item_icon_at(m, parent, at), want_glyph);
        expect(!test_p7_menu_spot(win, running ? CMD_PLAY : CMD_PAUSE, &parent, &at),
              "the sub-menu lists %s although the media is %s",
              running ? "Play" : "Pause", running ? "running" : "stopped");
    }

    test_frame_free(f);
}

const Test phase7_icon_tests[] = {
    INTEGRATION_TEST("T7.28", "every command with a control carries an embedded glyph", t7_28_embedded_glyphs),
    UNIT_TEST("T7.101", "the glyph size comes from box, margin and DPI", t7_101_glyph_size_rules),
    UNIT_TEST("T7.30", "a glyph is alpha-blended into the pixels below it", t7_30_blending_is_exact),
    UNIT_TEST("T7.31", "the glyph ink contrasts with the surface it is drawn on", t7_31_contrast_ink),
    INTEGRATION_TEST("T7.32", "control-bar buttons paint their command's glyph", t7_32_bar_button_glyphs),
    INTEGRATION_TEST("T7.33", "a disabled button keeps its glyph on its own face", t7_33_disabled_button_keeps_its_glyph),
    INTEGRATION_TEST("T7.34", "menu entries are measured and drawn around the glyph", t7_34_menu_entries),
    INTEGRATION_TEST("T7.35", "a menu entry's width follows ui-font-size", t7_35_menu_font_size),
    SOLO_INTEGRATION_TEST("T7.36", "drawing glyphs leaves no GDI objects behind", t7_36_glyph_drawing_leaks_nothing),
    INTEGRATION_TEST("T7.82", "the time label is lettered inside its text width", t7_82_time_label_is_lettered),
    INTEGRATION_TEST("T7.46", "a greyed menu entry is painted dimmed", t7_46_greyed_menu_entries_are_dimmed),
    INTEGRATION_TEST("T7.93", "the zoom-rule entry in effect is painted with a tinted square behind its glyph", t7_93_the_active_zoom_rule_is_marked),
    INTEGRATION_TEST("T7.63", "the exe carries an application icon and the window class uses it", t7_63_application_icon_is_registered),
    INTEGRATION_TEST("T7.64", "the window icons match the icon sizes of the monitor DPI", t7_64_window_icons_follow_the_monitor_dpi),
    UNIT_TEST("T7.106", "the seek glyphs point the way the run jumps", t7_106_seek_glyphs_point_the_right_way),
    INTEGRATION_TEST("T7.99", "the play/pause button and its sub-menu entry show the action a click takes", t7_99_play_pause_glyph_follows_the_run),
    UNIT_TEST("T7.98", "glyphs drawn from several threads at once stay exact", t7_98_glyphs_survive_concurrent_draws),
    TEST_TABLE_END,
};
