#include "../application_windows.h"
#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "test_phase12_watchreload.h"

#include "../window.h"
#include "../render.h"
#include "../media.h"
#include "../media_overlay.h"
#include "../split.h"
#include "../vieworder.h"
#include "../ui_menu.h"
#include "../icons.h"
#include "../loaderthread.h"
#include "../input.h"
#include "../config.h"
#include "../util.h"

#include <string.h>

/* --------------------------------------------------------------------------
 * Phase 12d: "Reload" - the unit on screen read from the start again.

 * - a file that failed to decode shows "Retry" beside "Open Externally";
 * - the context menu carries "Reload" for every unit on screen;
 * - f5 and ctrl+r run the same command;
 * - the command also works on media that decoded, so a file that changed on
 *     disk is picked up by reading it again.
 * -------------------------------------------------------------------------- */

static int reload_menu_index(Window* win)
{
    UIMenu* m = window_menu(win);
    int n = test_ui_menu_item_count(m);
    for (int i = 0; i < n; ++i)
        if (test_ui_menu_item_command(m, i) == CMD_RELOAD) return i;
    return -1;
}

static bool reload_key_bound(Command cmd, int vk, int mods)
{
    Config* cfg = app_config(test_app());
    int n = test_config_binding_count(cfg, cmd);
    for (int i = 0; i < n; ++i) {
        const Binding* b = test_config_binding(cfg, cmd, i);
        if (b && b->kind == TRIG_KEY && b->code == vk && b->mods == mods) return true;
    }
    return false;
}

/* Put `paths` in the view order and show `initial` on the pipeline. */
static void show_order(Window* win, const char** paths, int count, const char* initial)
{
    vo_seed(window_view_order(win), paths, count, initial);
    render_show(window_render(win), initial);
    test_render_wait_idle(window_render(win), 2000);
    ui_invalidate(window_render(win));
}

/* -------------------------------------------------------------- T12.22 */

/* A failed load shows both controls on one row, sized by the config button
 * dimensions, "Retry" to the right of "Open Externally". */
static void t12_22_retry_beside_open_externally(Window* win)
{
    require_fixture_truncated_png();
    const Config* cfg = window_config(win);
    Frame* f = test_scene(win, "truncated.png", 600, 400);

    Media* item = render_media(window_render(win));
    expect(item != NULL, "no media item on screen");
    expect(media_error_text(item)[0], "the broken fixture produced no error view");

    MediaOverlay* ov = media_overlay(item);
    HWND open  = test_media_open_button(ov);
    HWND retry = test_media_retry_button(ov);
    expect(open && app_IsWindow(test_app(), open), "the error view has no Open Externally control");
    expect(retry && app_IsWindow(test_app(), retry), "the error view has no Retry control");
    expect(test_ui_control_is_shown(retry), "the Retry control is hidden on an error view");

    int dpi = app_GetDpiForWindow(test_app(), window_handle(win));
    int bw = dpi_scale(cfg->button_w, dpi);
    int bh = dpi_scale(cfg->button_h, dpi);

    RECT ro, rr;
    expect(app_GetWindowRect(test_app(), open,  &ro), "the Open Externally control has no rect");
    expect(app_GetWindowRect(test_app(), retry, &rr), "the Retry control has no rect");

    expect(rr.right - rr.left == bw, "the Retry control is %d px wide, the button width is %d",
           rr.right - rr.left, bw);
    expect(rr.bottom - rr.top == bh, "the Retry control is %d px tall, the button height is %d",
           rr.bottom - rr.top, bh);
    expect(rr.top == ro.top && rr.bottom == ro.bottom, "the two controls are not on one row");
    expect(rr.left > ro.right, "the Retry control is not to the right of the other control");
    expect(rr.left - ro.right >= dpi_scale(1, dpi), "the two controls touch");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T12.23 */

/* Clicking Retry re-reads the file that failed: the item is rebuilt and the
 * error view - with its own controls - comes back. */
static void t12_23_retry_click_reloads_the_failed_file(Window* win)
{
    require_fixture_truncated_png();
    Frame* f = test_scene(win, "truncated.png", 600, 400);

    Media* before = render_media(window_render(win));
    HWND retry = test_media_retry_button(media_overlay(before));
    expect(retry && app_IsWindow(test_app(), retry), "the error view has no Retry control");

    int ran = test_input_command_exec_count(win, CMD_RELOAD);
    expect(test_ui_click_button(win, retry), "the Retry control could not be clicked");
    expect(test_input_command_exec_count(win, CMD_RELOAD) == ran + 1,
           "clicking Retry ran %d commands", test_input_command_exec_count(win, CMD_RELOAD) - ran);

    /* The retired item keeps painting the pane until the rebuilt one has
     * something to show. */
    test_split_wait_loaded(render_split(window_render(win)));
    ui_invalidate(window_render(win));

    Media* after = render_media(window_render(win));
    expect(after != NULL, "the reload dropped the item");
    expect(after != before, "the reload kept the item instead of rebuilding it");
    expect(media_error_text(after)[0], "the re-read file shows no error view");

    HWND retry2 = test_media_retry_button(media_overlay(after));
    expect(retry2 && app_IsWindow(test_app(), retry2), "the reloaded error view has no Retry control");
    expect(retry2 != retry, "the reload kept the retired item's control");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T12.24 */

/* Reload runs on media that decoded: no error view, no controls, the same
 * pixels afterwards. */
static void t12_24_reload_of_media_that_decoded(Window* win)
{
    require_fixture_seed64_png();
    Frame* f = test_scene(win, "seed64.png", 600, 400);

    Media* item = render_media(window_render(win));
    expect(item != NULL, "no media item on screen");
    expect(media_error_text(item)[0] == 0, "the fixture failed to decode: %s",
           media_error_text(item));
    expect(test_media_retry_button(media_overlay(item)) == NULL,
           "media that decoded carries a Retry control");

    int before = test_input_command_exec_count(win, CMD_RELOAD);
    test_press(win, CMD_RELOAD, 1);
    expect(test_input_command_exec_count(win, CMD_RELOAD) == before + 1,
           "Reload ran %d commands", test_input_command_exec_count(win, CMD_RELOAD) - before);

    test_split_wait_loaded(render_split(window_render(win)));
    ui_invalidate(window_render(win));

    Media* reloaded = render_media(window_render(win));
    expect(reloaded != NULL, "the reload dropped the item");
    expect(reloaded != item, "the reload kept the item instead of rebuilding it");

    int w = 0, h = 0;
    test_media_image_size(reloaded, &w, &h);
    expect(w == 64 && h == 64, "the reloaded fixture is %dx%d, expected 64x64", w, h);
    expect(test_media_retry_button(media_overlay(reloaded)) == NULL,
           "the reloaded media carries a Retry control");
    expect(media_error_text(reloaded)[0] == 0, "the reloaded file shows an error view: %s",
           media_error_text(reloaded));

    MediaRect shown = test_display_rect(win);
    expect(shown.x1 > shown.x0 && shown.y1 > shown.y0, "the reload left nothing displayed");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T12.25 */

/* The file behind a failed load is replaced with a decodable one; Reload reads
 * it again and the media appears. */
static void t12_25_reload_picks_up_a_replaced_file(Window* win)
{
    char* name = test_private_name("reload8.png");
    char* path = fixture_path(name);
    expect(fixture_write_raw(name, "not a png at all", 16), "the broken fixture could not be written");

    Frame* f = test_open_scene(win, 600, 400);
    const char* order[1] = { path };
    show_order(win, order, 1, path);

    Media* item = render_media(window_render(win));
    expect(item != NULL, "no media item on screen");
    expect(media_error_text(item)[0], "the broken file produced no error view");

    expect(fixture_write_png(name, 8, 8, 11), "the fixture could not be rewritten");

    test_press(win, CMD_RELOAD, 1);
    test_split_wait_loaded(render_split(window_render(win)));
    ui_invalidate(window_render(win));

    Media* item2 = render_media(window_render(win));
    expect(item2 != NULL, "the reload dropped the item");
    expect(item2 != item, "the reload kept the item instead of rebuilding it");

    int w = 0, h = 0;
    test_media_image_size(item2, &w, &h);
    expect(w == 8 && h == 8, "the reloaded file decodes to %dx%d, expected 8x8", w, h);
    expect(media_error_text(item2)[0] == 0, "the replaced file still shows an error view: %s",
           media_error_text(item2));
    expect(test_media_retry_button(media_overlay(item2)) == NULL,
           "the fixed file keeps its Retry control");

    free(path);
    free(name);
    test_frame_free(f);
}

/* -------------------------------------------------------------- T12.26 */

/* The menu entry, its glyph, and what greys it. */
static void t12_26_reload_menu_entry_and_glyph(Window* win)
{
    require_fixture_seed8_png();
    Frame* f = test_scene(win, "seed8.png", 400, 300);

    int at = reload_menu_index(win);
    expect(at >= 0, "the context menu has no \"Reload\" entry");

    if (at >= 0) {
        expect(strcmp(test_ui_menu_item_text(window_menu(win), at), "Reload") == 0,
               "the entry reads \"%s\"", test_ui_menu_item_text(window_menu(win), at));
        expect(test_ui_menu_item_enabled(window_menu(win), at),
               "the entry is greyed although media is on screen");

        int ran = test_input_command_exec_count(win, CMD_RELOAD);
        expect(test_ui_menu_invoke(window_menu(win), at), "the Reload entry could not be invoked");
        expect(test_input_command_exec_count(win, CMD_RELOAD) == ran + 1,
               "the Reload entry ran %d commands", test_input_command_exec_count(win, CMD_RELOAD) - ran);
    }

    static unsigned char a[32 * 32], b[32 * 32];
    expect(test_icon_mask(CMD_RELOAD, 32, a), "the Reload command has no glyph");
    expect(test_icon_mask(CMD_OPEN_EXTERNALLY, 32, b), "the Open Externally command has no glyph");
    bool same = true;
    for (int i = 0; i < 32 * 32; ++i) if (a[i] != b[i]) { same = false; break; }
    expect(!same, "Reload is drawn with the Open Externally glyph");

    /* Nothing on screen: the pipeline is emptied, backdrop included. */
    render_clear_display(window_render(win));
    ui_invalidate(window_render(win));

    at = reload_menu_index(win);
    expect(at >= 0, "the menu lost the Reload entry with nothing on screen");
    expect(!test_ui_menu_item_enabled(window_menu(win), at),
           "the Reload entry is live with no media on screen");

    int ran = test_input_command_exec_count(win, CMD_RELOAD);
    expect(!test_ui_menu_invoke(window_menu(win), at), "the greyed Reload entry was invoked");
    expect(test_input_command_exec_count(win, CMD_RELOAD) == ran,
           "the greyed Reload entry ran %d commands",
           test_input_command_exec_count(win, CMD_RELOAD) - ran);

    test_frame_free(f);
}

/* -------------------------------------------------------------- T12.27 */

/* f5 and ctrl+r run it. A Reload with no trigger stays on the menu and still
 * works. */
static void t12_27_reload_key(Window* win)
{
    require_fixture_seed64_png();
    Config* cfg = window_config(win);
    Frame* f = test_scene(win, "seed64.png", 600, 400);

    expect(test_config_binding_count(cfg, CMD_RELOAD) == 2,
           "Reload has %d default triggers", test_config_binding_count(cfg, CMD_RELOAD));
    expect(reload_key_bound(CMD_RELOAD, VK_F5, 0),           "f5 is not bound to Reload");
    expect(reload_key_bound(CMD_RELOAD, 'R', KEY_MOD_CTRL),  "ctrl+r is not bound to Reload");

    int ran = test_input_command_exec_count(win, CMD_RELOAD);
    test_ui_send_key(win, VK_F5);
    expect(test_input_command_exec_count(win, CMD_RELOAD) == ran + 1,
           "f5 ran %d reload commands", test_input_command_exec_count(win, CMD_RELOAD) - ran);

    /* The same command from the other trigger; plain r answers nothing. */
    test_ui_send_key_combo(win, 'R', KEY_MOD_CTRL);
    expect(test_input_command_exec_count(win, CMD_RELOAD) == ran + 2,
           "ctrl+r ran %d reload commands", test_input_command_exec_count(win, CMD_RELOAD) - ran - 1);
    test_ui_send_key(win, 'R');
    expect(test_input_command_exec_count(win, CMD_RELOAD) == ran + 2,
           "plain r ran %d reload commands", test_input_command_exec_count(win, CMD_RELOAD) - ran - 2);

    /* The reload is only on screen once its stages have been applied: waiting for
     * the decodes to come to rest is not enough. */
    test_split_wait_loaded(render_split(window_render(win)));
    ui_invalidate(window_render(win));
    int w = 0, h = 0;
    test_media_image_size(render_media(window_render(win)), &w, &h);
    expect(w == 64 && h == 64, "f5 left the media at %dx%d", w, h);

    config_set(cfg, "bind-reload", "none");
    expect(test_config_binding_count(cfg, CMD_RELOAD) == 0,
           "bind-reload still reports %d triggers", test_config_binding_count(cfg, CMD_RELOAD));

    int at = reload_menu_index(win);
    expect(at >= 0, "an unbound Reload left the menu");
    ran = test_input_command_exec_count(win, CMD_RELOAD);
    expect(test_ui_menu_invoke(window_menu(win), at), "the unbound Reload entry could not be invoked");
    expect(test_input_command_exec_count(win, CMD_RELOAD) == ran + 1,
           "the unbound Reload entry ran %d commands",
           test_input_command_exec_count(win, CMD_RELOAD) - ran);

    test_frame_free(f);
}

/* -------------------------------------------------------------- T12.28 */

/* A split unit reloads as a whole: both sides are read again and the pair stays
 * a pair. */
static void t12_28_reload_keeps_a_split_unit(Window* win)
{
    require_fixture_pair_png();
    require_fixture_pair_txt();
    char* media = fixture_path("pair.png");
    char* text  = fixture_path("pair.txt");
    const char* order[2] = { media, text };

    Frame* f = test_open_scene(win, 800, 400);
    show_order(win, order, 2, media);

    expect(split_active(render_split(window_render(win))), "the pair is not shown side by side");

    int ran = test_input_command_exec_count(win, CMD_RELOAD);
    test_press(win, CMD_RELOAD, 1);
    expect(test_input_command_exec_count(win, CMD_RELOAD) == ran + 1,
           "Reload ran %d commands", test_input_command_exec_count(win, CMD_RELOAD) - ran);

    test_split_wait_loaded(render_split(window_render(win)));
    ui_invalidate(window_render(win));

    Media* item = render_media(window_render(win));
    expect(item != NULL, "the reload dropped the item");

    int w = 0, h = 0;
    test_media_image_size(item, &w, &h);
    expect(w == 120 && h == 90, "the reloaded media is %dx%d, expected 120x90", w, h);
    expect(split_active(render_split(window_render(win))), "the reload broke the split unit");

    free(media);
    free(text);
    test_frame_free(f);
}

/* -------------------------------------------------------------- T12.31 */

/* Reload while a side is still decoding: the pane keeps the picture the unit
 * before it left, the menu entry stays live, and the reloaded side takes the pane
 * once it has its pixels. */
static void t12_31_reload_during_a_load_keeps_the_picture(Window* win)
{
    require_fixture_seed64_png();
    Frame* f = test_scene(win, "seed64.png", 600, 400);

    test_loader_hold_upcoming(true);

    int ran = test_input_command_exec_count(win, CMD_RELOAD);
    test_press(win, CMD_RELOAD, 1);
    test_press(win, CMD_RELOAD, 1);
    expect(test_input_command_exec_count(win, CMD_RELOAD) == ran + 2,
           "Reload during a load ran %d commands",
           test_input_command_exec_count(win, CMD_RELOAD) - ran);

    Media* own = split_side_a(render_split(window_render(win)));
    expect(own != NULL, "the reload left no side of its own");
    expect(test_loader_held(media_loader(own)), "the reloading side is not decoding");

    /* Nothing decoded yet: the pane is painted by the backdrop. */
    Media* shown = render_media(window_render(win));
    expect(shown != NULL, "the reload left the media pane with nothing");
    expect(shown != own, "a side with no pixels paints its pane");

    int w = 0, h = 0;
    test_media_image_size(shown, &w, &h);
    expect(w == 64 && h == 64, "the reload during a load left the pane at %dx%d", w, h);

    int at = reload_menu_index(win);
    expect(at >= 0, "the Reload entry is not on the menu during a load");
    expect(test_ui_menu_item_enabled(window_menu(win), at),
           "the Reload entry is greyed while the unit is decoding");

    ran = test_input_command_exec_count(win, CMD_RELOAD);
    expect(test_ui_menu_invoke(window_menu(win), at),
           "the Reload entry could not be invoked during a load");
    expect(test_input_command_exec_count(win, CMD_RELOAD) == ran + 1,
           "the Reload entry ran %d commands", test_input_command_exec_count(win, CMD_RELOAD) - ran);

    own = split_side_a(render_split(window_render(win)));
    LoaderThread* held = media_loader(own);
    test_loader_release(held);
    expect(test_loader_wait_terminal(held, 4000), "the held decode never came to rest");
    test_split_wait_loaded(render_split(window_render(win)));
    ui_invalidate(window_render(win));

    own = split_side_a(render_split(window_render(win)));
    expect(own != NULL, "the reload left no side of its own");
    test_media_image_size(own, &w, &h);
    expect(w == 64 && h == 64, "the reloaded media decodes to %dx%d", w, h);
    expect(render_media(window_render(win)) == own, "the reloaded media does not paint its pane");

    test_loader_hold_upcoming(false);
    test_frame_free(f);
}

/* -------------------------------------------------------------- T12.32 */

/* A surface the size of a control, painted the way WM_DRAWITEM paints it. */
typedef struct ControlFace {
    HDC          dc;
    HBITMAP      dib;
    unsigned char* bits;   /* [1..1] [owned] [0..w*h] RGBA of `dib` */
    int w;
    int h;
} ControlFace;

static bool control_face_open(int w, int h, ControlFace* face)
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
    face->dib = CreateDIBSection(NULL, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!face->dib || !bits) {
        if (face->dib) gle_warnif(!DeleteObject(face->dib));
        face->dib = NULL; face->bits = NULL; face->dc = NULL;
        return false;
    }
    face->dc   = CreateCompatibleDC(NULL);
    gle_warnif(SelectObject(face->dc, face->dib) == HGDI_ERROR);
    face->bits = (unsigned char*)bits;
    face->w    = w;
    face->h    = h;
    return true;
}

static void control_face_close(ControlFace* face)
{
    if (face->dc)  { gle_warnif(SelectObject(face->dc, NULL) == HGDI_ERROR); gle_warnif(!DeleteDC(face->dc)); }
    if (face->dib) gle_warnif(!DeleteObject(face->dib));
    face->dc = NULL; face->dib = NULL; face->bits = NULL;
}

static void face_pixel(const ControlFace* f, int x, int y, int* r, int* g, int* b)
{
    const unsigned char* p = f->bits + (size_t)y * (size_t)f->w * 4 + (size_t)x * 4;
    *r = p[0]; *g = p[1]; *b = p[2];
}

/* Paint one error-view control into `face` the way the owner answers WM_DRAWITEM. */
static void draw_error_control(Window* win, MediaOverlay* ov, HWND ctl, Command cmd,
                               ControlFace* face)
{
    DRAWITEMSTRUCT dis;
    memset(&dis, 0, sizeof(dis));
    dis.CtlType      = ODT_BUTTON;
    dis.CtlID        = (UINT)(MENU_COMMAND_BASE + cmd);
    dis.itemAction   = ODA_DRAWENTIRE;
    dis.hwndItem     = ctl;
    dis.hDC          = face->dc;
    dis.rcItem.right = face->w;
    dis.rcItem.bottom = face->h;

    media_overlay_draw_button(ov, win, &dis);
}

/* Ink the control carries: the face painted with no command against the face
 * painted with `cmd`, so every differing pixel is the glyph. `mask` is filled
 * with that command's coverage at `gs` px and compared cell by cell against
 * the ink. */
typedef struct GlyphInk {
    int gs;         /* side of the glyph box, device px */
    int ink;        /* pixels the glyph covers */
    int outside;    /* ink beyond the glyph box */
    int mismatch;   /* cells inked where the glyph has no coverage */
} GlyphInk;

static bool control_glyph_ink(Window* win, MediaOverlay* ov, HWND ctl, Command cmd,
                              unsigned char* mask, int mask_cells, ControlFace* bare,
                              ControlFace* painted, GlyphInk* out)
{
    RECT r;
    if (!app_GetClientRect(test_app(), ctl, &r)) return false;

    int w = r.right - r.left, h = r.bottom - r.top;
    out->gs = icon_square_size(w, h, ERROR_ICON_MARGIN_LOGICAL, (UINT)window_dpi(win));
    if (out->gs <= 0 || out->gs * out->gs > mask_cells) return false;
    if (!test_icon_mask(cmd, out->gs, mask)) return false;

    if (!control_face_open(w, h, bare) || !control_face_open(w, h, painted)) return false;

    draw_error_control(win, ov, ctl, CMD_NONE, bare);
    draw_error_control(win, ov, ctl, cmd, painted);

    int x0 = (w - out->gs) / 2, y0 = (h - out->gs) / 2;
    out->ink = 0; out->outside = 0; out->mismatch = 0;

    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            int ar, ag, ab, br, bg, bb;
            face_pixel(bare, x, y, &ar, &ag, &ab);
            face_pixel(painted, x, y, &br, &bg, &bb);
            if (ar == br && ag == bg && ab == bb) continue;

            if (x >= x0 && x < x0 + out->gs && y >= y0 && y < y0 + out->gs) {
                ++out->ink;
                if (mask[(y - y0) * out->gs + (x - x0)] == 0) ++out->mismatch;
            } else {
                ++out->outside;
            }
        }
    }
    return true;
}

/* Writes the ink the control carries beside the glyph mask it should match. */
static void dump_glyph_ink(const ControlFace* bare, const ControlFace* painted,
                           const unsigned char* mask, int gs)
{
    if (!test_failure_count()) return;

    int w = painted->w, h = painted->h;
    unsigned char* ink = (unsigned char*)calloc((size_t)w * (size_t)h, sizeof(unsigned char));
    if (!ink) return;

    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            int ar, ag, ab, br, bg, bb;
            face_pixel(bare, x, y, &ar, &ag, &ab);
            face_pixel(painted, x, y, &br, &bg, &bb);
            ink[(size_t)y * (size_t)w + (size_t)x] = (ar == br && ag == bg && ab == bb) ? 0 : 255;
        }
    }
    test_failure_mask(ink, w, h, mask, gs, gs);
    free(ink);
}

static void t12_32_error_view_controls_show_their_glyphs(Window* win)
{
    require_fixture_truncated_png();
    unsigned char* mask = (unsigned char*)calloc(128 * 128, sizeof(unsigned char));
    expect(mask != NULL, "out of memory for the glyph mask");
    if (!mask) return;

    Frame* f = test_scene(win, "truncated.png", 600, 400);

    MediaOverlay* ov = media_overlay(render_media(window_render(win)));
    HWND open  = test_media_open_button(ov);
    HWND retry = test_media_retry_button(ov);
    expect(open != NULL && retry != NULL, "the error view has no controls");

    ControlFace bare, painted;
    GlyphInk ink;

    expect(control_glyph_ink(win, ov, open, CMD_OPEN_EXTERNALLY, mask, 128 * 128,
                            &bare, &painted, &ink),
           "the Open Externally control could not be painted with a glyph");
    expect(ink.ink > 0, "the Open Externally control is painted with no glyph");
    expect(ink.outside == 0, "the Open Externally control has ink outside its glyph box: lettering");
    expect(ink.mismatch == 0, "the Open Externally control carries ink where its glyph has none: %d cells",
           ink.mismatch);
    dump_glyph_ink(&bare, &painted, mask, ink.gs);
    control_face_close(&bare);
    control_face_close(&painted);

    expect(control_glyph_ink(win, ov, retry, CMD_RELOAD, mask, 128 * 128,
                            &bare, &painted, &ink),
           "the Retry control could not be painted with a glyph");
    expect(ink.ink > 0, "the Retry control is painted with no glyph");
    expect(ink.outside == 0, "the Retry control has ink outside its glyph box: lettering");
    expect(ink.mismatch == 0, "the Retry control carries ink where its glyph has none: %d cells",
           ink.mismatch);
    dump_glyph_ink(&bare, &painted, mask, ink.gs);
    control_face_close(&bare);
    control_face_close(&painted);

    test_frame_free(f);
    free(mask);
}

/* -------------------------------------------------------------- T12.33 */

/* The controls stand centred in the display area whatever edge the band runs
 * along: a band at the top or on a side shifts that area away from the client
 * origin, and the controls move with it. */
static void t12_33_error_controls_follow_the_bar_position(Window* win)
{
    require_fixture_truncated_png();
    Config* cfg = window_config(win);
    config_set(cfg, "control-bar-visibility", "always");

    static const char* positions[] = { "bottom", "top", "left", "right" };
    for (size_t i = 0; i < countof(positions); ++i) {
        config_set(cfg, "bar-position", positions[i]);
        Frame* f = test_scene(win, "truncated.png", 600, 400);

        Media* item = render_media(window_render(win));
        expect(item != NULL, "%s: no media item on screen", positions[i]);
        expect(media_error_text(item)[0], "%s: the broken fixture produced no error view",
               positions[i]);

        MediaOverlay* ov = media_overlay(item);
        HWND open  = test_media_open_button(ov);
        HWND retry = test_media_retry_button(ov);
        expect(open && app_IsWindow(test_app(), open), "%s: no Open Externally control", positions[i]);
        expect(retry && app_IsWindow(test_app(), retry), "%s: no Retry control", positions[i]);

        BarAreas areas;
        test_client_areas(win, &areas);
        int dpi  = window_dpi(win);
        int bw   = dpi_scale(cfg->button_w, dpi);
        int bgap = dpi_scale(ERROR_BUTTON_GAP_LOGICAL, dpi);

        POINT origin = { 0, 0 };
        gle_warnif(!app_ClientToScreen(test_app(), window_handle(win), &origin));

        RECT ro, rr;
        expect(app_GetWindowRect(test_app(), open,  &ro), "%s: the Open Externally control has no rect", positions[i]);
        expect(app_GetWindowRect(test_app(), retry, &rr), "%s: the Retry control has no rect", positions[i]);
        ro.left -= origin.x; ro.right -= origin.x;
        ro.top  -= origin.y; ro.bottom -= origin.y;
        rr.left -= origin.x; rr.right -= origin.x;
        rr.top  -= origin.y; rr.bottom -= origin.y;

        int area_w = areas.display.right - areas.display.left;
        int want_left = areas.display.left + (area_w - (2 * bw + bgap)) / 2;

        expect(ro.left == want_left, "%s: the Open Externally control starts at column %d, not %d",
               positions[i], ro.left, want_left);
        expect(rr.left == want_left + bw + bgap, "%s: the Retry control starts at column %d, not %d",
              positions[i], rr.left, want_left + bw + bgap);
        expect(ro.top >= areas.display.top && ro.bottom <= areas.display.bottom,
               "%s: the controls leave the display area (rows %d..%d of %d..%d)",
               positions[i], ro.top, ro.bottom, areas.display.top, areas.display.bottom);
        expect(ro.left >= areas.display.left && rr.right <= areas.display.right,
               "%s: the controls spill into the band", positions[i]);

        test_frame_free(f);
    }

    config_reset(cfg);
}

const Test phase12_reload_tests[] = {
    INTEGRATION_TEST("T12.22", "Retry sits beside Open Externally on an error view", t12_22_retry_beside_open_externally),
    INTEGRATION_TEST("T12.23", "clicking Retry reads the failed file again",          t12_23_retry_click_reloads_the_failed_file),
    INTEGRATION_TEST("T12.24", "Reload works on media that decoded",                 t12_24_reload_of_media_that_decoded),
    INTEGRATION_TEST("T12.25", "Reload picks up a file replaced on disk",            t12_25_reload_picks_up_a_replaced_file),
    INTEGRATION_TEST("T12.26", "the menu entry, its glyph and its greying",          t12_26_reload_menu_entry_and_glyph),
    INTEGRATION_TEST("T12.27", "f5 and ctrl+r reload, an unbound Reload stays on the menu", t12_27_reload_key),
    REAL_INTEGRATION_TEST("T12.28", "a split unit reloads as a whole",                    t12_28_reload_keeps_a_split_unit),
    INTEGRATION_TEST("T12.31", "Reload during a load keeps the picture on screen",   t12_31_reload_during_a_load_keeps_the_picture),
    INTEGRATION_TEST("T12.32", "the error view's controls carry their command glyphs", t12_32_error_view_controls_show_their_glyphs),
    INTEGRATION_TEST("T12.33", "the error view's controls follow the bar's edge",      t12_33_error_controls_follow_the_bar_position),
    TEST_TABLE_END
};
