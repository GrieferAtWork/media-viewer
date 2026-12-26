#include "../application_windows.h"
#include "../definc.h"

#include "test_core.h"
#include "test_phase14_rename.h"
#include "fixtures.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <commctrl.h>

#include "../render.h"
#include "../window.h"
#include "../media.h"
#include "../mediatype.h"
#include "../split.h"
#include "../vieworder.h"
#include "../watch.h"
#include "../config.h"
#include "../stubs.h"
#include "../dialog/ui_rename.h"
#include "../util.h"

/* --------------------------------------------------------------------------
   Phase 14: the rename popup. doc/rendering.md holds its geometry; the rename
   itself moves the file, re-points the view-order entry and puts the unit back
   on the pipeline.
   -------------------------------------------------------------------------- */

static bool file_present(const char* path)
{
    wchar_t* w = wide_from_utf8(path);
    if (!w) return false;
    bool ok = GetFileAttributesW(w) != INVALID_FILE_ATTRIBUTES;
    free(w);
    return ok;
}

/* A name a test renames to is free before the test starts. */
static void clear_fixture(const char* name)
{
    char* path = test_private_path(name);
    wchar_t* w = wide_from_utf8(path);
    if (w) {
        if (DeleteFileW(w) == FALSE) SetLastError(0);
        free(w);
    }
    free(path);
}

/* Put one fixture on screen and wait for it. */
static void rename_scene(Window* win, const char** paths, int count, const char* initial)
{
    vo_seed(window_view_order(win), paths, count, initial);
    render_show(window_render(win), initial);
    expect(test_render_wait_idle(window_render(win), 2000), "the unit never settled");
    ui_invalidate(window_render(win));
}

/* The popup that a press of F2 opens. NULL when it did not open. */
static RenameDialog* open_popup(Window* win)
{
    test_press(win, CMD_RENAME, 1);
    return rename_dialog_of(win);
}

static void click(RenameDialog* r, const char* which)
{
    HWND h = test_rename_button(r, which);
    if (h) app_SendMessageW(test_app(), h, BM_CLICK, 0, 0);   /* BM_CLICK's return value means nothing */
}

/* --------------------------------------------------------------- T14.1 */

/* F2 opens one popup whose field holds the name of the media file under the
   cursor; pressing F2 again does not open a second one. */
static void t14_1_dialog_prefills(Window* win)
{
    char* a = test_private_path("pop_a.png");
    char* b = test_private_path("pop_b.png");
    test_write_png("pop_a.png", 8, 8, 21);
    test_write_png("pop_b.png", 8, 8, 22);

    const char* order[2] = { a, b };
    rename_scene(win, order, 2, a);

    expect(rename_dialog_of(win) == NULL, "the popup is open before it is asked for");

    RenameDialog* r = open_popup(win);
    expect(r != NULL, "F2 opened no rename popup: %s", util_last_error());
    if (!r) { free(a); free(b); return; }

    char* typed = test_rename_field_text(r);
    expect(typed && strcmp(typed, "pop_a.png") == 0,
           "the field holds \"%s\" instead of the file on screen", typed ? typed : "");
    free(typed);

    expect(rename_dialog_paired(r) == false, "a single file is treated as a pair");
    expect(test_rename_confirm_enabled(r), "Confirm is disabled for a plain name");

    expect(rename_dialog_open(win) == r, "F2 twice opened two popups");

    click(r, "cancel");
    expect(rename_dialog_of(win) == NULL, "Cancel left the popup open");

    vo_shutdown(window_view_order(win));
    free(a); free(b);
}

/* --------------------------------------------------------------- T14.2 */

/* Confirm moves the file, re-points the order entry in place, puts the new name
   on the pipeline and re-arms the watch on it. */
static void t14_2_confirm_renames(Window* win)
{
    char* a = test_private_path("mv_src.png");
    char* b = test_private_path("mv_next.png");
    char* n = test_private_path("mv_dst.png");
    test_write_png("mv_src.png", 8, 8, 23);
    test_write_png("mv_next.png", 8, 8, 24);
    clear_fixture("mv_dst.png");

    const char* order[2] = { a, b };
    rename_scene(win, order, 2, a);

    ViewOrder* vo = window_view_order(win);
    int before = vo_find(vo, a);
    expect(before >= 0, "the seeded order has no entry for the media on screen");

    RenameDialog* r = open_popup(win);
    expect(r != NULL, "F2 opened no rename popup: %s", util_last_error());
    if (!r) { free(a); free(b); free(n); return; }

    test_rename_type(r, "mv_dst.png");
    click(r, "confirm");

    expect(rename_dialog_of(win) == NULL, "Confirm left the popup open");
    expect(!file_present(a), "\"mv_src.png\" still exists after the rename");
    expect(file_present(n), "\"mv_dst.png\" is not on disk after the rename");

    expect(vo_find(vo, a) < 0, "the order still names the old path");
    expect(vo_find(vo, n) == before, "the renamed entry left position %d", before);
    expect(vo_current_path(vo) && strcmp(vo_current_path(vo), n) == 0,
           "the cursor is at \"%s\" after the rename", vo_current_path(vo) ? vo_current_path(vo) : "");

    expect(split_side_a_path(render_split(window_render(win))) &&
           strcmp(split_side_a_path(render_split(window_render(win))), n) == 0,
           "the media pane still reads the old file");
    expect(test_render_wait_idle(window_render(win), 2000), "the renamed unit never settled");

    /* The watch follows the new name: writing the renamed file is seen. */
    test_write_png("mv_dst.png", 8, 8, 25);
    expect(watch_manager_wait_reload(window_change_manager(win), n, 2000),
           "the watch is not armed on the renamed file");

    vo_shutdown(vo);
    free(a); free(b); free(n);
}

/* --------------------------------------------------------------- T14.3 */

/* Cancel closes the popup and touches nothing. */
static void t14_3_cancel_no_effect(Window* win)
{
    char* a = test_private_path("keep_a.png");
    char* b = test_private_path("keep_b.png");
    test_write_png("keep_a.png", 8, 8, 26);
    test_write_png("keep_b.png", 8, 8, 27);
    clear_fixture("this_name_is_never_used.png");

    const char* order[2] = { a, b };
    rename_scene(win, order, 2, a);

    RenameDialog* r = open_popup(win);
    expect(r != NULL, "F2 opened no rename popup: %s", util_last_error());
    if (!r) { free(a); free(b); return; }

    test_rename_type(r, "this_name_is_never_used.png");
    click(r, "cancel");

    char* ghost = test_private_path("this_name_is_never_used.png");
    expect(rename_dialog_of(win) == NULL, "Cancel left the popup open");
    expect(file_present(a), "Cancel removed or moved \"%s\"", a);
    expect(!file_present(ghost), "Cancel renamed the file anyway");
    expect(strcmp(split_side_a_path(render_split(window_render(win))), a) == 0,
           "the media pane changed without a Confirm");

    vo_shutdown(window_view_order(win));
    free(a); free(b); free(ghost);
}

/* --------------------------------------------------------------- T14.4 */

/* A name already taken is refused: the popup stays open, says why, and nothing
   on disk changes. */
static void t14_4_collision(Window* win)
{
    char* a = test_private_path("clash_a.png");
    char* b = test_private_path("clash_b.png");
    test_write_png("clash_a.png", 8, 8, 28);
    test_write_png("clash_b.png", 8, 8, 29);

    const char* order[2] = { a, b };
    rename_scene(win, order, 2, a);

    RenameDialog* r = open_popup(win);
    expect(r != NULL, "F2 opened no rename popup: %s", util_last_error());
    if (!r) { free(a); free(b); return; }

    test_rename_type(r, "clash_b.png");
    expect(test_rename_confirm_enabled(r), "Confirm is disabled for a free name");
    click(r, "confirm");

    RenameDialog* still = rename_dialog_of(win);
    expect(still != NULL, "a refused rename closed the popup");

    char* why = still ? test_rename_error_text(still) : NULL;
    expect(why && strstr(why, "clash_b.png") != NULL,
           "the popup reports \"%s\" as the reason for the refusal", why ? why : "");
    free(why);

    expect(file_present(a), "\"clash_a.png\" vanished during a refused rename");
    expect(file_present(b), "\"clash_b.png\" was overwritten");
    expect(strcmp(split_side_a_path(render_split(window_render(win))), a) == 0,
           "the media pane moved to the colliding name");

    click(still, "cancel");
    vo_shutdown(window_view_order(win));
    free(a); free(b);
}

/* --------------------------------------------------------------- T14.5 */

/* An unpaired file may take any extension: content decides the kind, so a text
   body behind a .png name becomes readable after the rename. */
static void t14_5_extension_change(Window* win)
{
    const char body[] = "renamed text body, rendered as text";
    test_write_raw("flip.png", body, strlen(body));
    clear_fixture("flip.txt");

    char* a = test_private_path("flip.png");
    const char* order[1] = { a };
    rename_scene(win, order, 1, a);

    RenameDialog* r = open_popup(win);
    expect(r != NULL, "F2 opened no rename popup: %s", util_last_error());
    if (!r) { free(a); return; }

    test_rename_type(r, "flip.txt");
    expect(test_rename_confirm_enabled(r), "Confirm is disabled for an unpaired extension change");
    click(r, "confirm");

    expect(rename_dialog_of(win) == NULL, "the extension change left the popup open");
    expect(test_render_wait_idle(window_render(win), 2000), "the renamed unit never settled");
    render_poll(window_render(win));

    Media* item = split_side_a(render_split(window_render(win)));
    expect(item != NULL, "the renamed unit has no media");
    expect(test_media_wait_loaded(item, 2000), "the renamed text never loaded: %s",
           media_error_text(item));
    expect(media_kind(item) == KIND_TEXT, "the renamed file is read as %d, not as text",
           (int)media_kind(item));

    char* want = test_private_path("flip.txt");
    const char* path = split_side_a_path(render_split(window_render(win)));
    expect(path && strcmp(path, want) == 0, "the media pane still reads \"%s\"", path ? path : "");
    free(want);

    vo_shutdown(window_view_order(win));
    free(a);
}

/* --------------------------------------------------------------- T14.6 */

/* U records the file the current item is; the self-test has no Explorer view, so
   nothing is opened and no origin window is remembered. */
static void t14_6_show_in_explorer_stub(Window* win)
{
    char* a = test_private_path("explorer_u.png");
    char* b = test_private_path("explorer_v.png");
    test_write_png("explorer_u.png", 8, 8, 30);
    test_write_png("explorer_v.png", 8, 8, 31);

    const char* order[2] = { a, b };
    rename_scene(win, order, 2, a);

    expect(vo_origin_window(window_view_order(win)) == NULL,
           "the self-test remembers an Explorer window");

    test_press(win, CMD_SHOW_IN_EXPLORER, 1);
    expect(test_last_explorer() && strcmp(test_last_explorer(), a) == 0,
           "U recorded \"%s\" instead of the file on screen",
           test_last_explorer() ? test_last_explorer() : "(nothing)");

    test_press(win, CMD_NEXT, 1);
    expect(test_render_wait_idle(window_render(win), 2000), "the next unit never settled");
    test_press(win, CMD_SHOW_IN_EXPLORER, 1);
    expect(test_last_explorer() && strcmp(test_last_explorer(), b) == 0,
           "U recorded the previous file after navigating");

    vo_shutdown(window_view_order(win));
    free(a); free(b);
}

/* --------------------------------------------------------------- T14.7 */

/* A paired unit is renamed as a whole: both files take the typed stem, each
   keeping its own extension, and both order entries follow. */
static void t14_7_pair_renamed_together(Window* win)
{
    char* a = test_private_path("unit_a.png");
    char* t = test_private_path("unit_a.txt");
    char* n = test_private_path("unit_other.png");
    test_write_png("unit_a.png", 8, 8, 32);
    test_write_txt("unit_a.txt", "the description of unit_a");
    test_write_png("unit_other.png", 8, 8, 33);
    clear_fixture("unit_z.png");
    clear_fixture("unit_z.txt");

    const char* order[3] = { a, t, n };
    rename_scene(win, order, 3, a);

    const MediaSplit* unit = render_split(window_render(win));
    expect(split_active(unit), "the seeded pair did not pair up");

    RenameDialog* r = open_popup(win);
    expect(r != NULL, "F2 opened no rename popup: %s", util_last_error());
    if (!r) { free(a); free(t); free(n); return; }

    expect(rename_dialog_paired(r), "the popup does not know about the description file");
    test_rename_type(r, "unit_z.png");
    expect(test_rename_confirm_enabled(r), "Confirm is disabled for a matching extension");
    click(r, "confirm");

    expect(rename_dialog_of(win) == NULL, "the pair rename left the popup open");
    expect(!file_present(a), "\"unit_a.png\" is still there after the pair rename");
    expect(!file_present(t), "\"unit_a.txt\" is still there after the pair rename");
    char* za = test_private_path("unit_z.png");
    char* zt = test_private_path("unit_z.txt");
    expect(file_present(za), "the media file was not renamed");
    expect(file_present(zt), "the description file was not renamed");

    ViewOrder* vo = window_view_order(win);
    expect(vo_find(vo, a) < 0, "the order still names the old media file");
    expect(vo_find(vo, t) < 0, "the order still names the old description file");
    expect(vo_find(vo, za) >= 0, "the order lost the renamed media file");
    expect(vo_find(vo, zt) >= 0, "the order lost the renamed description file");

    expect(test_render_wait_idle(window_render(win), 2000), "the renamed pair never settled");
    const MediaSplit* now = render_split(window_render(win));
    expect(split_active(now), "the renamed pair is no longer a pair");
    expect(strcmp(split_side_a_path(now), za) == 0,
           "side A of the renamed pair is \"%s\"", split_side_a_path(now));
    expect(split_side_b_path(now) && strcmp(split_side_b_path(now), zt) == 0,
           "side B of the renamed pair is \"%s\"",
           split_side_b_path(now) ? split_side_b_path(now) : "");

    vo_shutdown(vo);
    free(a); free(t); free(n); free(za); free(zt);
}

/* --------------------------------------------------------------- T14.8 */

/* The description file keeps its own extension, so a typed extension that
   differs from the media file's disables Confirm. */
static void t14_8_pair_extension_locked(Window* win)
{
    char* a = test_private_path("lock_a.png");
    char* t = test_private_path("lock_a.txt");
    test_write_png("lock_a.png", 8, 8, 34);
    test_write_txt("lock_a.txt", "a description to keep");
    clear_fixture("lock_a.jpg");

    const char* order[2] = { a, t };
    rename_scene(win, order, 2, a);

    RenameDialog* r = open_popup(win);
    expect(r != NULL, "F2 opened no rename popup: %s", util_last_error());
    if (!r) { free(a); free(t); return; }

    test_rename_type(r, "lock_a.jpg");
    expect(!test_rename_confirm_enabled(r), "Confirm accepts a new extension for a pair");

    test_rename_type(r, "lock_a.PNG");
    expect(test_rename_confirm_enabled(r), "Confirm rejects an extension that only differs in case");

    test_rename_type(r, "no extension at all");
    expect(!test_rename_confirm_enabled(r), "Confirm accepts a name without an extension");

    char* jpg = test_private_path("lock_a.jpg");
    click(r, "cancel");
    expect(file_present(a) && file_present(t), "the pair vanished during the locked test");
    expect(!file_present(jpg), "\"lock_a.jpg\" was created anyway");

    vo_shutdown(window_view_order(win));
    free(a); free(t); free(jpg);
}

/* --------------------------------------------------------------- T14.9 */

/* A refused Confirm is reported in the popup instead of closing it. */
static void t14_9_refused_rename_stays(Window* win)
{
    char* a = test_private_path("stay_a.png");
    char* t = test_private_path("stay_a.txt");
    test_write_png("stay_a.png", 8, 8, 35);
    test_write_txt("stay_a.txt", "still here");

    const char* order[2] = { a, t };
    rename_scene(win, order, 2, a);

    RenameDialog* r = open_popup(win);
    expect(r != NULL, "F2 opened no rename popup: %s", util_last_error());
    if (!r) { free(a); free(t); return; }

    test_rename_type(r, "stay_a.gif");
    expect(rename_dialog_confirm(r) == false, "Confirm accepted an extension change for a pair");

    RenameDialog* still = rename_dialog_of(win);
    expect(still == r, "a refused rename closed the popup");

    char* why = test_rename_error_text(still);
    expect(why && strstr(why, "stay_a.gif") != NULL, "the refusal says nothing about \"%s\"",
           why ? why : "stay_a.gif");
    free(why);

    int x, y, w, h;
    expect(test_rename_rect(still, "error", &x, &y, &w, &h), "the error line has no rectangle");
    RECT client;
    gle_warnif(!app_GetClientRect(test_app(), app_GetParent(test_app(), test_rename_field(still)), &client));
    expect(y + h <= client.bottom - client.top, "the error line falls outside the popup");

    click(still, "cancel");
    vo_shutdown(window_view_order(win));
    free(a); free(t);
}

/* -------------------------------------------------------------- T14.10 */

/* With no media on screen there is nothing to rename: F2 opens nothing. */
static void t14_10_no_media_no_popup(Window* win)
{
    render_clear_display(window_render(win));
    ui_invalidate(window_render(win));

    test_press(win, CMD_RENAME, 1);
    expect(rename_dialog_of(win) == NULL, "F2 opened a popup with nothing on screen");
}

/* -------------------------------------------------------------- T14.11 */

/* The popup paints its heading and its buttons; the Confirm face is brightened
   when enabled and the bar face when disabled. */
static void t14_11_popup_painted(Window* win)
{
    const Config* cfg = window_config(win);
    char* a = test_private_path("paint_a.png");
    test_write_png("paint_a.png", 8, 8, 36);

    const char* order[1] = { a };
    rename_scene(win, order, 1, a);

    RenameDialog* r = open_popup(win);
    expect(r != NULL, "F2 opened no rename popup: %s", util_last_error());
    if (!r) { free(a); return; }

    HWND hwnd = app_GetParent(test_app(), test_rename_field(r));
    Frame* f = test_window_capture(hwnd);
    expect(f != NULL, "the popup could not be captured: %s", util_last_error());
    if (!f) { click(r, "cancel"); free(a); return; }

    expect_region_is(f, 0, 0, 2, 2, color_bgr_aspixel(cfg->display_bg, 255),
                     "the popup background");

    int x, y, w, h;
    expect(test_rename_rect(r, "heading", &x, &y, &w, &h), "the heading has no rectangle");
    expect_region_has_ink(f, x, y, x + w - 1, y + h - 1, 1, "the heading is not drawn");

    expect(test_rename_rect(r, "confirm", &x, &y, &w, &h), "Confirm has no rectangle");
    pixel_bgra bright = test_frame_px(f, x + w / 2, y + h / 2);
    expect(bright != 0, "the Confirm face is outside the capture");
    expect(pixel_bgra_getr(bright) > color_bgr_getr(cfg->bar_bg) ||
           pixel_bgra_getg(bright) > color_bgr_getg(cfg->bar_bg) ||
           pixel_bgra_getb(bright) > color_bgr_getb(cfg->bar_bg),
           "the enabled Confirm face is the plain bar colour");
    if (test_failure_count())
        test_failure_image(f, x, y, x + w - 1, y + h - 1, x + w / 2, y + h / 2);

    test_rename_type(r, "");
    expect(!test_rename_confirm_enabled(r), "an empty name leaves Confirm enabled");
    Frame* dim = test_window_capture(hwnd);
    if (dim) {
        pixel_bgra dull = test_frame_px(dim, x + w / 2, y + h / 2);
        expect(dull != 0, "the disabled Confirm face is outside the capture");
        expect(pixel_bgra_getr(dull) <= pixel_bgra_getr(bright) &&
               pixel_bgra_getg(dull) <= pixel_bgra_getg(bright) &&
               pixel_bgra_getb(dull) <= pixel_bgra_getb(bright),
               "the disabled Confirm face is brighter than the enabled one");
        if (test_failure_count())
            test_failure_image(dim, x, y, x + w - 1, y + h - 1, x + w / 2, y + h / 2);
        test_frame_free(dim);
    }

    test_frame_free(f);
    click(r, "cancel");
    vo_shutdown(window_view_order(win));
    free(a);
}

/* -------------------------------------------------------------- T14.12 */

/* Ink per column of a button face: how many pixels of each column differ from
   the face colour. Returns the total ink of the face. */
static int face_ink_columns(const Frame* f, int x, int y, int w, int h,
                            color_bgr face, int* columns)
{
    app_assert(f != NULL);
    app_assert(columns != NULL);

    int total = 0;
    for (int col = 0; col < w; ++col) {
        int ink = 0;
        for (int row = 0; row < h; ++row) {
            pixel_bgra px = test_frame_px(f, x + col, y + row);
            if (pixel_bgra_ascolor(px) != face) ++ink;
        }
        columns[col] = ink;
        total += ink;
    }
    return total;
}

/* Both buttons are owner-drawn, so the label each face carries is what the popup
   paints: Confirm on the left face, Cancel on the right one. */
static void t14_12_each_button_names_itself(Window* win)
{
    const Config* cfg = window_config(win);
    char* a = test_private_path("label_a.png");
    test_write_png("label_a.png", 8, 8, 36);

    const char* order[1] = { a };
    rename_scene(win, order, 1, a);

    RenameDialog* r = open_popup(win);
    expect(r != NULL, "F2 opened no rename popup: %s", util_last_error());
    if (!r) { free(a); return; }

    HWND hwnd = app_GetParent(test_app(), test_rename_field(r));
    Frame* f = test_window_capture(hwnd);
    expect(f != NULL, "the popup could not be captured: %s", util_last_error());
    if (!f) { click(r, "cancel"); free(a); return; }

    int fr = color_bgr_getr(cfg->bar_bg) + 40; if (fr > 255) fr = 255;
    int fg = color_bgr_getg(cfg->bar_bg) + 40; if (fg > 255) fg = 255;
    int fb = color_bgr_getb(cfg->bar_bg) + 40; if (fb > 255) fb = 255;
    color_bgr face = color_bgr_of(fb, fg, fr);

    int x, y, w, h;
    expect(test_rename_rect(r, "confirm", &x, &y, &w, &h), "Confirm has no rectangle");
    int cx, cy, cw, ch;
    expect(test_rename_rect(r, "cancel", &cx, &cy, &cw, &ch), "Cancel has no rectangle");
    expect(cw == w && ch == h, "the two button faces are %dx%d and %dx%d", w, h, cw, ch);

    int* confirm_cols = (int*)calloc((size_t)w, sizeof(int));
    int* cancel_cols  = (int*)calloc((size_t)w, sizeof(int));
    expect(confirm_cols != NULL && cancel_cols != NULL, "out of memory for the label probe");

    int confirm_ink = face_ink_columns(f, x, y, w, h, face, confirm_cols);
    int cancel_ink  = face_ink_columns(f, cx, cy, cw, ch, face, cancel_cols);
    expect(confirm_ink > 0, "the Confirm face has no label drawn");
    expect(cancel_ink > 0, "the Cancel face has no label drawn");
    if (test_failure_count()) {
        test_failure_image(f, x, y, x + w - 1, y + h - 1, -1, -1);
        test_failure_image(f, cx, cy, cx + cw - 1, cy + ch - 1, -1, -1);
    }

    expect_region_differs(f, x, y, x + w - 1, y + h - 1, f, cx, cy,
                          "both button faces are painted with the same label");

    free(confirm_cols);
    free(cancel_cols);

    test_frame_free(f);
    click(r, "cancel");
    vo_shutdown(window_view_order(win));
    free(a);
}

/* -------------------------------------------------------------- T14.13 */

/* The popup focuses the name edit and selects everything before the last dot:
   the caret sits at the end of the selection and the extension is not covered. */
static void t14_13_field_focus_and_stem_selection(Window* win)
{
    char* a = test_private_path("dot.name.png");
    char* b = test_private_path("sibling.png");
    test_write_png("dot.name.png", 8, 8, 33);
    test_write_png("sibling.png", 8, 8, 34);

    const char* order[2] = { a, b };
    rename_scene(win, order, 2, a);

    RenameDialog* r = open_popup(win);
    expect(r != NULL, "F2 opened no rename popup: %s", util_last_error());
    if (!r) { free(a); free(b); return; }

    HWND field = test_rename_field(r);
    expect(app_GetFocus(test_app()) == field, "the focus is not on the name edit");

    int start = 0, end = 0;
    test_rename_selection(r, &start, &end);
    expect(start == 0, "the selection starts at %d instead of 0", start);
    expect(end == 8, "the selection ends at %d instead of after \"dot.name\"", end);

    char* typed = test_rename_field_text(r);
    expect(typed && strcmp(typed, "dot.name.png") == 0,
           "the field holds \"%s\"", typed ? typed : "");
    free(typed);

    click(r, "cancel");
    expect(rename_dialog_of(win) == NULL, "Cancel left the popup open");

    vo_shutdown(window_view_order(win));
    free(a); free(b);
}

const Test phase14_dialog_tests[] = {
    INTEGRATION_TEST("T14.1", "rename popup prefill",              t14_1_dialog_prefills),
    INTEGRATION_TEST("T14.2", "Confirm renames the file",          t14_2_confirm_renames),
    INTEGRATION_TEST("T14.3", "Cancel changes nothing",            t14_3_cancel_no_effect),
    INTEGRATION_TEST("T14.4", "a taken name is refused",           t14_4_collision),
    REAL_INTEGRATION_TEST("T14.5", "extension change re-detects kind",  t14_5_extension_change),
    INTEGRATION_TEST("T14.6", "show in Explorer stub",             t14_6_show_in_explorer_stub),
    INTEGRATION_TEST("T14.13", "the edit has the focus and the stem selected", t14_13_field_focus_and_stem_selection),
    TEST_TABLE_END
};

const Test phase14_pair_tests[] = {
    REAL_INTEGRATION_TEST("T14.7",  "a pair renames as a whole",        t14_7_pair_renamed_together),
    REAL_INTEGRATION_TEST("T14.8",  "paired extension is locked",       t14_8_pair_extension_locked),
    REAL_INTEGRATION_TEST("T14.9",  "a refused rename stays open",      t14_9_refused_rename_stays),
    INTEGRATION_TEST("T14.10", "no media, no popup",               t14_10_no_media_no_popup),
    INTEGRATION_TEST("T14.11", "popup geometry and faces",         t14_11_popup_painted),
    INTEGRATION_TEST("T14.12", "each button face carries its label", t14_12_each_button_names_itself),
    TEST_TABLE_END
};
