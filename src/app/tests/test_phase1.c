#include "../definc.h"
//

#include "test_phase1.h"
#include "test_core.h"
#include "fixtures.h"

#include <string.h>
#include <stdlib.h>

#include "../window.h"
#include "../render.h"
#include "../ui_bar.h"
#include "../config.h"
#include "../input.h"
#include "../util.h"

/* ---------------------------------------------------------------- helpers */

static void write_ini(const char* path, const char* text)
{
    if (!heap_write_file(path, text, strlen(text)))
        expect(0, "could not write the fixture %s (%s)", path, util_last_error());
}

/* Each test starts from the documented defaults and works on its own file. */
static void start_config(const char* name)
{
    char* path = fixture_path(name);
    config_reset();
    config_set_path(path);
    free(path);
}

/* --------------------------------------------------------------- T1.1 */

/* The defaults the specification promises. This table is the contract: the key
   table in config.c has to match it, and every key config.c knows has to
   appear here (the count check catches an undocumented key). */
static const struct { const char* key; const char* def; } g_documented[] = {
    {"display-background",    "#000000"},
    {"bar-background",        "#333333"},
    {"text-color",            "#ffffff"},
    {"media-background-mode", "checkerboard"},
    {"media-background",      "display-background"},
    {"checker-tile",          "16"},

    {"window-width",          "800"},
    {"window-height",         "600"},
    {"bar-height",            "40"},
    {"bar-pad",               "8"},
    {"button-width",          "90"},
    {"button-height",         "24"},
    {"font-size",             "20"},
    {"ui-font-size",          "14"},
    {"font",                  "Consolas"},
    {"ui-font",               "Segoe UI"},

    {"fullscreen-hides-bar",  "true"},
    {"control-bar-visibility","video+animation"},
    {"default-zoom",          "fit"},
    {"zoom-step",             "0.1"},
    {"autoplay",              "true"},
    {"enable-images",         "true"},
    {"enable-videos",         "true"},
    {"enable-text",           "true"},
    {"split-layout",          "left-right"},
    {"split-separator",       "0.5"},
    {"watch-changes",         "true"},
    {"remember-position",     "true"},
    {"window-x",              "-1"},
    {"window-y",              "-1"},
    {"upscale-image",         "nearest"},
    {"downscale-image",       "linear"},
    {"upscale-video",         "nearest"},
    {"downscale-video",       "linear"},
    {"loop-vieworder",        "true"},
    {"loop-videos",           "true"},
    {"loop-animations",       "true"},
    {"pan-beyond-edges",      "true"},
    {"preload-prev",          "false"},
    {"preload-next",          "true"},
    {"stream-animations",     "true"},

    {"key-prev",              "left"},
    {"key-next",              "right"},
    {"key-fullscreen",        "f11"},
    {"key-exit-fullscreen",   "esc"},
    {"key-rename",            "f2"},
    {"key-explorer",          "l"},
    {"key-zoom-cycle",        "o"},
    {"key-zoom-in",           "plus"},
    {"key-zoom-out",          "minus"},
    {"key-pan-up",            "w"},
    {"key-pan-left",          "a"},
    {"key-pan-down",          "s"},
    {"key-pan-right",         "d"},
};

static void t1_1_defaults(void)
{
    config_reset();

    int documented = (int)(sizeof(g_documented) / sizeof(g_documented[0]));
    expect(config_key_count() == documented,
           "the config has %d keys but only %d are documented; every key must "
           "have a documented default", config_key_count(), documented);

    for (int i = 0; i < documented; ++i) {
        const char* key = g_documented[i].key;
        expect(config_key_exists(key), "documented key '%s' is missing", key);
        expect(strcmp(config_default_text(key), g_documented[i].def) == 0,
               "the default for '%s' is '%s', the specification says '%s'",
               key, config_default_text(key), g_documented[i].def);
        expect(strcmp(config_value_text(key), g_documented[i].def) == 0,
               "the live value of '%s' is '%s' before anything is loaded",
               key, config_value_text(key));
    }

    /* Defaults must be self-consistent: the bar fits a padded row of buttons. */
    expect(config()->bar_height >= config()->button_h + 2 * config()->bar_pad,
           "the default bar height (%d) does not fit button %d + 2 x pad %d",
           config()->bar_height, config()->button_h, config()->bar_pad);

    /* Nothing was changed, so nothing needs writing. */
    expect(config_dirty() == 0, "config_reset() left the config dirty");
    expect(config_save() == 0, "config_save() wrote a file although nothing changed");
    expect(config_write_count() == 0, "write count is %d with no changes",
           config_write_count());
}

/* --------------------------------------------------------------- T1.2 */

static void t1_2_load_real_ini(void)
{
    start_config("t1-2.ini");

    const char* text =
        "# a real-world .ini: comments, blank lines, mixed case, spaces\n"
        "\n"
        "DISPLAY-BACKGROUND = FF0000     ; red, no leading '#'\n"
        "bar-background=#00ff00\n"
        "text-color=000000\n"
        "media-background-mode=Solid\n"
        "media-background=#123456\n"
        "checker-tile=32\n"
        "window-width=1024\n"
        "window-height=768\n"
        "bar-height=60\n"
        "font-size=24\n"
        "font=Courier New\n"
        "default-zoom=100\n"
        "zoom-step=0.25\n"
        "autoplay=false\n"
        "split-layout=top-bottom\n"
        "split-separator=0.25\n"
        "loop-videos=no\n"
        "upscale-image=linear\n"
        "key-prev=home\n";

    write_ini(config_path(), text);

    expect(config_load_file(config_path()) == 1, "config_load_file() failed: %s",
           util_last_error());
    expect(config_warning_count() == 0, "a valid .ini produced %d warnings",
           config_warning_count());

    const Config* c = config();
    expect(c->display_bg[0] == 0xFF && c->display_bg[1] == 0x00 && c->display_bg[2] == 0x00,
           "display-background parsed as %02x%02x%02x",
           c->display_bg[0], c->display_bg[1], c->display_bg[2]);
    expect(c->bar_bg[0] == 0x00 && c->bar_bg[1] == 0xFF && c->bar_bg[2] == 0x00,
           "bar-background parsed as %02x%02x%02x",
           c->bar_bg[0], c->bar_bg[1], c->bar_bg[2]);
    expect(c->media_bg_mode == MEDIA_BG_SOLID, "media-background-mode is %d, not solid",
           c->media_bg_mode);
    expect(c->media_bg[0] == 0x12 && c->media_bg[1] == 0x34 && c->media_bg[2] == 0x56,
           "media-background parsed as %02x%02x%02x",
           c->media_bg[0], c->media_bg[1], c->media_bg[2]);
    expect(c->checker_tile == 32, "checker-tile is %d", c->checker_tile);
    expect(c->logical_w == 1024 && c->logical_h == 768, "window size is %dx%d",
           c->logical_w, c->logical_h);
    expect(c->bar_height == 60, "bar-height is %d", c->bar_height);
    expect(c->font_size == 24, "font-size is %d", c->font_size);
    expect(c->font_name && strcmp(c->font_name, "Courier New") == 0,
           "font is '%s'", c->font_name ? c->font_name : "");
    expect(c->default_zoom == ZOOM_HUNDRED, "default-zoom is %d", c->default_zoom);
    expect(c->zoom_step == 0.25, "zoom-step is %g", c->zoom_step);
    expect(c->autoplay == 0, "autoplay is %d", c->autoplay);
    expect(c->split_layout == SPLIT_TOP_BOTTOM, "split-layout is %d", c->split_layout);
    expect(c->split_separator == 0.25, "split-separator is %g", c->split_separator);
    expect(c->loop_videos == 0, "loop-videos is %d", c->loop_videos);
    expect(c->upscale_image == SCALE_LINEAR, "upscale-image is %d", c->upscale_image);
    expect(c->bindings[CMD_PREV] == VK_HOME, "key-prev resolved to %d, not VK_HOME",
           c->bindings[CMD_PREV]);

    /* A loaded file is not dirty: reloading it changes nothing. */
    expect(config_dirty() == 0, "loading a file left the config dirty");

    /* The UI follows the loaded config on the next repaint. */
    ui_invalidate();
    Frame* f = frame_capture();
    if (f) {
        expect_region_is(f, 0, 0, 0, 0, 0xFF, 0x00, 0x00, 255,
                         "display background after loading an .ini");
        frame_free(f);
    }

    config_reset();
}

/* --------------------------------------------------------------- T1.3 */

static void t1_3_garbage_values(void)
{
    start_config("t1-3.ini");

    const char* text =
        "display-background=not a colour\n"
        "zoom-step=banana\n"
        "autoplay=maybe\n"
        "split-layout=diagonal\n"
        "bar-height=twelve\n"
        "key-prev=qwerty\n"
        "checker-tile=\n"
        "this line is not a pair\n";

    write_ini(config_path(), text);
    expect(config_load_file(config_path()) == 1, "the garbage file did not load");

    expect(config_warning_count() == 8, "8 bad lines produced %d warnings",
           config_warning_count());

    /* Every rejected value keeps the default. */
    expect(config()->display_bg[0] == 0x00 && config()->display_bg[1] == 0x00 &&
           config()->display_bg[2] == 0x00,
           "garbage changed display-background to %02x%02x%02x",
           config()->display_bg[0], config()->display_bg[1], config()->display_bg[2]);
    expect(config()->zoom_step == 0.1, "zoom-step became %g", config()->zoom_step);
    expect(config()->autoplay == 1, "autoplay became %d", config()->autoplay);
    expect(config()->split_layout == SPLIT_LEFT_RIGHT, "split-layout became %d",
           config()->split_layout);
    expect(config()->bar_height == 40, "bar-height became %d", config()->bar_height);
    expect(config()->bindings[CMD_PREV] == VK_LEFT, "key-prev became %d",
           config()->bindings[CMD_PREV]);
    expect(config()->checker_tile == 16, "checker-tile became %d", config()->checker_tile);

    expect(config_dirty() == 0, "a file of rejected values marked the config dirty");

    /* Warnings are readable and identify the offending line. */
    int with_line = 0;
    for (int i = 0; i < config_warning_count(); ++i)
        if (strstr(config_warning(i), "line ")) with_line++;
    expect(with_line == 8, "%d of 8 warnings name the offending line", with_line);

    config_reset();
}

/* --------------------------------------------------------------- T1.4 */

static void t1_4_unknown_keys(void)
{
    start_config("t1-4.ini");

    const char* text =
        "turbo-mode=on\n"
        "display-backgroundX=#ff0000\n"
        "display-background=#ffffff\n"
        "\n"
        "# a comment line\n"
        "; another comment\n";

    write_ini(config_path(), text);
    expect(config_load_file(config_path()) == 1, "the file did not load");

    expect(config_warning_count() == 2, "two unknown keys produced %d warnings",
           config_warning_count());
    expect(strstr(config_warning(0), "turbo-mode") != NULL,
           "the first warning does not mention turbo-mode: '%s'", config_warning(0));
    expect(strstr(config_warning(1), "display-backgroundX") != NULL,
           "the second warning does not mention display-backgroundX: '%s'",
           config_warning(1));

    /* Comments and blank lines are not keys, so only the one real key applied. */
    expect(config()->display_bg[0] == 0xFF && config()->display_bg[1] == 0xFF &&
           config()->display_bg[2] == 0xFF, "the valid key was not applied");
    expect(config()->bar_bg[0] == 0x33, "an unknown key changed bar-background");
    expect(config_key_exists("display-backgroundX") == 0,
           "'display-backgroundX' was accepted as a key");

    config_reset();
}

/* --------------------------------------------------------------- T1.5 */

static void t1_5_dirty_only_writes(void)
{
    start_config("t1-5.ini");

    expect(config_dirty() == 0, "a fresh config is dirty before anything changes");
    expect(config_save() == 0, "config_save() wrote a file although nothing changed");
    expect(config_write_count() == 0, "write count is %d with no changes",
           config_write_count());

    config_set_int("bar-height", 64);
    expect(config_dirty() == 1, "changing bar-height did not mark the config dirty");

    expect(config_save() == 1, "the first real change was not written");
    expect(config_write_count() == 1, "one change produced %d writes",
           config_write_count());

    /* Saving again with no change in between writes nothing. */
    expect(config_save() == 0, "a second save with no change wrote again");
    expect(config_write_count() == 1, "the config was written %d times, expected 1",
           config_write_count());

    /* Setting a key to the value it already has is not a change. */
    config_set_int("bar-height", 64);
    expect(config_dirty() == 0, "setting a key to its current value marked it dirty");
    expect(config_save() == 0, "a no-op change still wrote the file");
    expect(config_write_count() == 1, "write count is %d after a no-op change",
           config_write_count());

    config_set_int("bar-height", 72);
    expect(config_save() == 1, "the second real change was not written");
    expect(config_write_count() == 2, "write count is %d, expected 2",
           config_write_count());

    /* What landed on disk is exactly the canonical text. */
    size_t len = 0;
    char* on_disk = heap_read_file(config_path(), &len);
    expect(on_disk != NULL, "could not read back %s", config_path());
    if (on_disk) {
        const char* canonical = config_serialize();
        expect(len == strlen(canonical) && memcmp(on_disk, canonical, len) == 0,
               "the file on disk (%zu bytes) differs from the canonical text (%zu bytes)",
               len, strlen(canonical));
        free(on_disk);
    }

    config_reset();
}

/* --------------------------------------------------------------- T1.6 */

static void t1_6_round_trip(void)
{
    start_config("t1-6.ini");

    /* A config that exercises every value kind, including the alias. */
    config_set_colour("display-background", 0x20, 0x21, 0x22);
    config_set_colour("bar-background",     0x33, 0x44, 0x55);
    config_set("media-background", "display-background");
    config_set("media-background-mode", "solid");
    config_set_int("checker-tile", 40);
    config_set_double("split-separator", 0.125);
    config_set_double("zoom-step", 0.05);
    config_set("font", "Cascadia Mono");
    config_set("ui-font", "Arial");
    config_set("key-pan-up", "up");
    config_set_bool("preload-prev", 1);
    config_set_int("window-x", 25);
    config_set_int("window-y", 30);

    unsigned long first = config_checksum();
    size_t text_len = strlen(config_serialize());

    expect(config_save() == 1, "the changed config was not written");

    config_reset();
    expect(config_load_file(config_path()) == 1, "the written file did not reload");

    expect(config_checksum() == first,
           "the round trip changed the config: checksum %lu -> %lu",
           first, config_checksum());

    size_t disk_len = 0;
    char* disk = heap_read_file(config_path(), &disk_len);
    const char* again = config_serialize();
    expect(disk != NULL && disk_len == text_len && memcmp(disk, again, disk_len) == 0,
           "re-serialising the loaded config produced different text");
    free(disk);

    /* Idempotent: re-saving a freshly loaded config writes nothing. */
    expect(config_dirty() == 0, "loading a file left the config dirty");
    int writes_before = config_write_count();
    expect(config_save() == 0, "re-saving an unchanged config wrote a second time");
    expect(config_write_count() == writes_before, "write count grew to %d",
           config_write_count());

    /* Spot-check that derived values survived too. */
    expect(config()->media_bg[0] == 0x20 && config()->media_bg[1] == 0x21 &&
           config()->media_bg[2] == 0x22,
           "the media-background alias did not survive the round trip");
    expect(strcmp(config_value_text("media-background"), "display-background") == 0,
           "the alias serialised as '%s'", config_value_text("media-background"));
    expect(config()->font_name && strcmp(config()->font_name, "Cascadia Mono") == 0,
           "the font name came back as '%s'", config()->font_name ? config()->font_name : "");
    expect(config()->bindings[CMD_PAN_UP] == VK_UP, "key-pan-up came back as %d",
           config()->bindings[CMD_PAN_UP]);
    expect(config()->window_x == 25 && config()->window_y == 30,
           "the window position came back as %d,%d",
           config()->window_x, config()->window_y);

    config_reset();
}

/* --------------------------------------------------------------- T1.7 */

static void t1_7_clamps(void)
{
    start_config("t1-7.ini");

    config_set_double("split-separator", -3.0);
    expect(config()->split_separator == 0.0,
           "split-separator -3 became %g, expected 0.0", config()->split_separator);

    config_set_double("split-separator", 1.7);
    expect(config()->split_separator == 1.0,
           "split-separator 1.7 became %g, expected 1.0", config()->split_separator);

    config_set_double("zoom-step", 0.0);
    expect(config()->zoom_step == 0.01, "zoom-step 0 became %g, expected 0.01",
           config()->zoom_step);

    config_set_double("zoom-step", -1.0);
    expect(config()->zoom_step == 0.01, "zoom-step -1 became %g", config()->zoom_step);

    config_set_double("zoom-step", 99.0);
    expect(config()->zoom_step == 10.0, "zoom-step 99 became %g, expected 10",
           config()->zoom_step);

    config_set_int("checker-tile", 0);
    expect(config()->checker_tile == 1, "checker-tile 0 became %d", config()->checker_tile);

    config_set_int("bar-pad", -5);
    expect(config()->bar_pad == 0, "bar-pad -5 became %d", config()->bar_pad);

    expect(config_warning_count() == 7, "7 clamps produced %d warnings",
           config_warning_count());

    /* A band too short for its own padding is grown, never rejected. */
    config_set_int("bar-height", 1);
    int min_bar = config()->button_h + 2 * config()->bar_pad;
    expect(config()->bar_height == min_bar,
           "bar-height 1 became %d, expected %d (button %d + 2 x pad %d)",
           config()->bar_height, min_bar, config()->button_h, config()->bar_pad);

    /* The clamped value is what gets written out. */
    expect(strcmp(config_value_text("split-separator"), "1") == 0,
           "the clamped separator serialises as '%s'",
           config_value_text("split-separator"));

    config_reset();
}

/* --------------------------------------------------------------- T1.8 */

static void t1_8_colour_aliases(void)
{
    start_config("t1-8.ini");

    /* By default the media background is an alias of the display background. */
    expect(config()->media_bg_alias == 1, "media-background is not an alias by default");
    config_set_colour("display-background", 0x10, 0x20, 0x30);
    expect(config()->media_bg[0] == 0x10 && config()->media_bg[1] == 0x20 &&
           config()->media_bg[2] == 0x30,
           "the aliased media background did not follow the display background "
           "(it is %02x%02x%02x)",
           config()->media_bg[0], config()->media_bg[1], config()->media_bg[2]);

    /* A literal colour breaks the alias. */
    config_set_colour("media-background", 0xAA, 0xBB, 0xCC);
    expect(config()->media_bg_alias == 0, "a literal colour kept the alias");
    config_set_colour("display-background", 0x01, 0x02, 0x03);
    expect(config()->media_bg[0] == 0xAA && config()->media_bg[1] == 0xBB &&
           config()->media_bg[2] == 0xCC,
           "the media background no longer holds its literal colour");

    /* Re-naming the alias restores the tracking. */
    config_set("media-background", "display-background");
    expect(config()->media_bg[0] == 0x01 && config()->media_bg[1] == 0x02 &&
           config()->media_bg[2] == 0x03, "re-aliasing did not copy the display colour");
    expect(strcmp(config_value_text("media-background"), "display-background") == 0,
           "the alias serialises as '%s'", config_value_text("media-background"));

    /* Malformed colours fall back to the previous value. */
    config_set("media-background", "#12g456");
    expect(config()->media_bg[0] == 0x01, "a malformed colour changed the media background");
    config_set_colour("bar-background", 300, -1, 0);
    expect(config()->bar_bg[0] == 0x33, "an out-of-range colour changed bar-background");
    expect(config_warning_count() == 2, "2 invalid colours produced %d warnings",
           config_warning_count());

    /* Three-digit shorthand expands (#f0f = #ff00ff) and serialises in full. */
    config_set("text-color", "#f0f");
    expect(config()->text_fg[0] == 0xFF && config()->text_fg[1] == 0x00 &&
           config()->text_fg[2] == 0xFF,
           "#f0f expanded to %02x%02x%02x",
           config()->text_fg[0], config()->text_fg[1], config()->text_fg[2]);
    expect(strcmp(config_value_text("text-color"), "#ff00ff") == 0,
           "the shorthand serialises as '%s'", config_value_text("text-color"));

    config_reset();
}

/* --------------------------------------------------------------- T1.9 */

static void t1_9_bindings_remap(void)
{
    start_config("t1-9.ini");

    int prev_before = input_command_exec_count(CMD_PREV);

    ui_send_key(VK_LEFT);
    expect(input_command_exec_count(CMD_PREV) == prev_before + 1,
           "the default left-arrow binding did not run prev");

    /* Rebind prev to J: the old key stops working, the new one takes over. */
    expect(config_set("key-prev", "j") == 1, "rebinding key-prev was rejected");
    expect(strcmp(config_value_text("key-prev"), "j") == 0,
           "key-prev reads back as '%s'", config_value_text("key-prev"));

    ui_send_key(VK_LEFT);
    expect(input_command_exec_count(CMD_PREV) == prev_before + 1,
           "left still triggered prev after the rebinding");

    ui_send_key('J');
    expect(input_command_exec_count(CMD_PREV) == prev_before + 2,
           "J did not trigger prev after the rebinding");

    /* The other bindings are untouched: the right arrow still runs next. */
    int next_before = input_command_exec_count(CMD_NEXT);
    ui_send_key(VK_RIGHT);
    expect(input_command_exec_count(CMD_NEXT) == next_before + 1,
           "remapping prev broke arrow-key dispatch for next");

    /* An unbound key does nothing. */
    expect(config_set("key-prev", "none") == 1, "unbinding key-prev was rejected");
    int unbound_before = input_command_exec_count(CMD_PREV);
    ui_send_key('J');
    ui_send_key(VK_LEFT);
    expect(input_command_exec_count(CMD_PREV) == unbound_before,
           "an unbound key still ran prev (%d extra commands)",
           input_command_exec_count(CMD_PREV) - unbound_before);

    /* A nonsense key name is refused; the binding stays as it was. */
    expect(config_set("key-prev", "qwertyuiop") == 0, "an invalid key name was accepted");
    expect(config()->bindings[CMD_PREV] == 0,
           "the rejected binding changed key-prev to %d", config()->bindings[CMD_PREV]);
    expect(config_warning_count() >= 1, "the invalid key name produced no warning");

    /* Bindings survive a write/read cycle and stay wired to the window. */
    config_set("key-prev", "b");
    config_set("key-next", "n");
    config_save();
    config_reset();
    config_load_file(config_path());

    expect(config()->bindings[CMD_PREV] == 'B' && config()->bindings[CMD_NEXT] == 'N',
           "bindings did not survive the reload (prev=%d next=%d)",
           config()->bindings[CMD_PREV], config()->bindings[CMD_NEXT]);

    int b_before = input_command_exec_count(CMD_PREV);
    int n_before = input_command_exec_count(CMD_NEXT);
    ui_send_key('B');
    ui_send_key('N');
    expect(input_command_exec_count(CMD_PREV) == b_before + 1 &&
           input_command_exec_count(CMD_NEXT) == n_before + 1,
           "the reloaded bindings are not wired to the window");

    config_reset();
}

/* --------------------------------------------------------------- T1.11 */

static void t1_11_invalid_input_changes_nothing(void)
{
    start_config("t1-9.ini");

    unsigned long before = config_checksum();

    expect(config_set_int("window-width", -100) == 0, "window-width -100 was accepted");
    expect(config_set_int("button-height", 0) == 0, "button-height 0 was accepted");
    expect(config_set_int("bar-height", -5) == 0, "bar-height -5 was accepted");
    expect(config_set_int("font-size", -3) == 0, "font-size -3 was accepted");
    expect(config_set_colour("text-color", 256, -1, 0) == 0,
           "the colour 256,-1,0 was accepted");
    expect(config_set("display-background", "zzzzzz") == 0,
           "an invalid colour string was accepted");
    expect(config_set("zoom-step", "1e999") == 0, "zoom-step 1e999 was accepted");
    expect(config_set("autoplay", "truex") == 0, "autoplay 'truex' was accepted");
    expect(config_set("split-layout", "sideways") == 0, "split-layout 'sideways' accepted");
    expect(config_set(NULL, "x") == 0, "a NULL key was accepted");

    expect(config()->logical_w == 800 && config()->logical_h == 600,
           "the window size became %dx%d", config()->logical_w, config()->logical_h);
    expect(config()->button_h == 24, "button-height became %d", config()->button_h);
    expect(config()->bar_height == 40, "bar-height became %d", config()->bar_height);
    expect(config()->text_fg[0] == 0xFF && config()->text_fg[1] == 0xFF &&
           config()->text_fg[2] == 0xFF,
           "text colour became %02x%02x%02x",
           config()->text_fg[0], config()->text_fg[1], config()->text_fg[2]);
    expect(config()->zoom_step == 0.1, "zoom-step became %g", config()->zoom_step);
    expect(config()->autoplay == 1, "autoplay became %d", config()->autoplay);

    expect(config_checksum() == before, "invalid input changed the config checksum");
    expect(config_dirty() == 0, "invalid input marked the config dirty");
    expect(config_warning_count() == 10, "%d invalid inputs produced %d warnings",
           10, config_warning_count());

    config_reset();
}

/* --------------------------------------------------------------- T1.10 */

static void t1_10_window_position(void)
{
    start_config("t1-10.ini");

    HWND hwnd = window_handle();
    expect(hwnd != NULL, "there is no window to move");
    if (!hwnd) return;

    RECT outer;
    GetWindowRect(hwnd, &outer);
    int w = outer.right - outer.left;
    int h = outer.bottom - outer.top;

    /* Nothing has been remembered yet, so the position keys are not written. */
    expect(config_window_position_known() == 0,
           "a fresh config claims a remembered position");
    expect(strstr(config_serialize(), "window-x") == NULL,
           "the default file carries window-x/window-y although no position is known");

    const int nx = 137, ny = 211;
    SetWindowPos(hwnd, NULL, nx, ny, w, h, 0);
    input_pump();                        /* WM_MOVE is delivered, not waited on */

    expect(config()->remember_position == 1, "remember-position is not true by default");
    expect(config_window_position_known() == 1, "moving the window did not record a position");
    expect(config()->window_x == nx && config()->window_y == ny,
           "moving the window to %d,%d stored %d,%d",
           nx, ny, config()->window_x, config()->window_y);
    expect(config_dirty() == 1, "a moved window did not mark the config dirty");
    expect(config_save() == 1, "the remembered position was not written");

    /* Reload: the stored position is back. */
    config_reset();
    expect(config()->window_x == -1 && config()->window_y == -1,
           "config_reset() did not clear the remembered position");
    expect(config_load_file(config_path()) == 1, "the position file did not reload");
    expect(config()->window_x == nx && config()->window_y == ny,
           "the remembered position came back as %d,%d",
           config()->window_x, config()->window_y);

    /* A window created from that config opens where it was left. */
    window_close();
    expect(window_create() == 1, "the window could not be recreated: %s",
           util_last_error());
    GetWindowRect(window_handle(), &outer);
    expect(outer.left == nx && outer.top == ny,
           "a recreated window opened at %d,%d instead of the remembered %d,%d",
           outer.left, outer.top, nx, ny);

    /* Turning remembering off drops the stored position at once. */
    config_set_bool("remember-position", 0);
    expect(config()->window_x == -1 && config()->window_y == -1,
           "remember-position=false kept the position at %d,%d",
           config()->window_x, config()->window_y);
    expect(config_window_position_known() == 0,
           "remember-position=false still claims a remembered position");
    expect(strstr(config_serialize(), "window-x") == NULL,
           "the serialised config still carries a position after forgetting it");
    config_save();

    /* Moving the window now leaves the config untouched. */
    SetWindowPos(window_handle(), NULL, 400, 400, w, h, 0);
    input_pump();
    expect(config_dirty() == 0, "moving the window changed the config while "
                                "remembering is off");
    expect(config()->window_x == -1 && config()->window_y == -1,
           "a moved window stored %d,%d while remembering is off",
           config()->window_x, config()->window_y);

    /* Leave the window in the state the rest of the suite expects. */
    window_close();
    config_reset();
    window_create();
}

/* --------------------------------------------------------------- T1.12 */

/* The window geometry - position and size - is part of the config. */
static void t1_12_window_size(void)
{
    start_config("t1-12.ini");

    HWND hwnd = window_handle();
    expect(hwnd != NULL, "there is no window to resize");
    if (!hwnd) return;

    UINT dpi = window_dpi();
    const int lw = 1024, lh = 720;

    window_set_client_size(dpi_scale(lw, dpi), dpi_scale(lh, dpi));
    input_pump();

    expect(config()->logical_w == lw && config()->logical_h == lh,
           "resizing the window to %dx%d logical recorded %dx%d",
           lw, lh, config()->logical_w, config()->logical_h);
    expect(config_dirty() == 1, "resizing the window did not mark the config dirty");
    expect(config_save() == 1, "the new window size was not written");

    /* Fullscreen is the monitor's geometry, not the window's: entering it must
       not overwrite the remembered size or position. */
    int saved_w = config()->logical_w, saved_h = config()->logical_h;
    int saved_x = config()->window_x, saved_y = config()->window_y;

    window_set_fullscreen(1);
    input_pump();
    expect(window_is_fullscreen() == 1, "the fullscreen test could not enter fullscreen");
    expect(config()->logical_w == saved_w && config()->logical_h == saved_h,
           "fullscreen recorded the monitor size as %dx%d",
           config()->logical_w, config()->logical_h);
    expect(config()->window_x == saved_x && config()->window_y == saved_y,
           "fullscreen stored the window origin as %d,%d",
           config()->window_x, config()->window_y);

    window_set_fullscreen(0);
    input_pump();

    /* Reload and rebuild: the window opens at the remembered size. */
    config_reset();
    expect(config_load_file(config_path()) == 1, "the size file did not reload");
    expect(config()->logical_w == saved_w && config()->logical_h == saved_h,
           "the remembered size came back as %dx%d",
           config()->logical_w, config()->logical_h);

    window_close();
    expect(window_create() == 1, "the window could not be recreated: %s",
           util_last_error());
    int cw, ch;
    window_get_client_size(&cw, &ch);
    expect(cw == dpi_scale(saved_w, window_dpi()) && ch == dpi_scale(saved_h, window_dpi()),
          "a recreated window has a %dx%d client area, expected %dx%d",
          cw, ch, dpi_scale(saved_w, window_dpi()), dpi_scale(saved_h, window_dpi()));

    /* Leaving remembering off stops recording, but keeps the last size. */
    config_set_bool("remember-position", 0);
    config_save();                                  /* the switch itself is a change */
    window_set_client_size(dpi_scale(500, window_dpi()), dpi_scale(400, window_dpi()));
    input_pump();
    expect(config()->logical_w == saved_w && config()->logical_h == saved_h,
           "a resize was recorded while remember-position was off (%dx%d)",
           config()->logical_w, config()->logical_h);
    expect(config_dirty() == 0, "resizing while remembering is off marked the config dirty");

    config_reset();
    window_close();
    window_create();
}

/* --------------------------------------------------------------- T1.13 */

/* A remembered position may legitimately be negative: the placeholder default
   (-1) must not be confused with a real coordinate. */
static void t1_13_negative_position(void)
{
    start_config("t1-13.ini");

    expect(config_window_position_known() == 0, "a fresh config should not know a position");

    config_note_window_position(-300, -150);
    expect(config_window_position_known() == 1, "note_window_position did not record the origin");
    expect(config()->window_x == -300 && config()->window_y == -150,
           "the origin was stored as %d,%d", config()->window_x, config()->window_y);
    expect(config_dirty() == 1, "a new position did not mark the config dirty");

    const char* text = config_serialize();
    expect(strstr(text, "window-x=-300") != NULL, "the position serialised as '%s'", text);

    config_save();
    config_reset();
    expect(config_load_file(config_path()) == 1, "the position file did not reload");
    expect(config_window_position_known() == 1, "the reloaded position is not flagged as known");
    expect(config()->window_x == -300 && config()->window_y == -150,
           "the negative position came back as %d,%d",
           config()->window_x, config()->window_y);

    /* Re-noting the same origin is not a change. */
    config_note_window_position(-300, -150);
    expect(config_dirty() == 0, "re-noting the same position marked the config dirty");

    config_reset();
}

/* --------------------------------------------------------------- T1.14 */

static void t1_14_comments_and_bom(void)
{
    start_config("t1-14.ini");

    const char* text =
        "\xEF\xBB\xBF"                                   /* UTF-8 BOM           */
        "# window-x = 12 was commented out by hand\n"    /* '=' inside a comment*/
        "  ; checker-tile = 99, keep it off\n"
        "zoom-step = 0.2    ; inline comment\n"
        "bar-background = #223344 # trailing hash\n"
        "font-size=22\n";

    write_ini(config_path(), text);
    expect(config_load_file(config_path()) == 1, "the file did not load");
    expect(config_warning_count() == 0, "a clean file produced %d warnings",
           config_warning_count());

    expect(config()->zoom_step == 0.2, "zoom-step is %g", config()->zoom_step);
    expect(config()->checker_tile == 16, "the commented-out key changed checker-tile to %d",
           config()->checker_tile);
    expect(config()->bar_bg[0] == 0x22 && config()->bar_bg[1] == 0x33 &&
           config()->bar_bg[2] == 0x44,
           "bar-background parsed as %02x%02x%02x",
           config()->bar_bg[0], config()->bar_bg[1], config()->bar_bg[2]);
    expect(config()->font_size == 22, "font-size is %d", config()->font_size);
    expect(config_window_position_known() == 0,
           "a comment mentioning window-x recorded a position");

    config_reset();
}

/* --------------------------------------------------------------- T1.15 */

static void t1_15_values_that_do_not_fit(void)
{
    start_config("t1-15.ini");

    /* A number outside the int range must be rejected, not silently wrapped. */
    expect(config_set_int("window-x", 9999999999LL) == 0,
           "window-x = 9999999999 was accepted");
    expect(config()->window_x == -1, "window-x became %d after an overflow",
           config()->window_x);
    expect(config_set_int("window-width", 2147483648LL) == 0,
           "window-width = 2147483648 was accepted");
    expect(config()->logical_w == 800, "window-width became %d", config()->logical_w);

    /* An empty string is not a font name. */
    expect(config_set("font", "") == 0, "an empty font name was accepted");
    expect(config()->font_name && strcmp(config()->font_name, "Consolas") == 0,
           "the font became '%s'", config()->font_name ? config()->font_name : "");
    expect(config_set("ui-font", "   ") == 0, "a whitespace-only font name was accepted");

    /* The visibility enum is validated like every other enum. */
    expect(config_set("control-bar-visibility", "always") == 1,
           "control-bar-visibility=always was rejected");
    expect(config()->bar_visibility == BAR_ALWAYS, "bar_visibility is %d",
           config()->bar_visibility);
    expect(config_set("control-bar-visibility", "sometimes") == 0,
           "an invalid visibility mode was accepted");
    expect(config()->bar_visibility == BAR_ALWAYS,
           "the rejected visibility mode changed bar_visibility to %d",
           config()->bar_visibility);

    expect(config_warning_count() == 5, "5 rejected values produced %d warnings",
           config_warning_count());
    expect(config_dirty() == 1, "the accepted change did not mark the config dirty");

    config_reset();
}

/* --------------------------------------------------------------- T1.16 */

/* Recreating the window must not accumulate GDI objects. */
static void t1_16_window_recreation_leak(void)
{
    size_t before = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);

    window_close();
    config_reset();
    window_create();
    window_close();
    config_reset();
    window_create();

    size_t after = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    expect(after <= before, "two window recreations leaked %zu GDI objects",
           after - before);

    /* The new window is the one the remaining tests use. */
    expect(window_handle() != NULL, "the suite ended without a window");
}

/* --------------------------------------------------------------- T1.17 */

/* The config is shared: the UI thread writes it, loader threads read it. A
   reader that briefly holds the lock can never see a half-applied change. */
static volatile LONG g_lock_reads      = 0;
static volatile LONG g_lock_inconsist = 0;

static DWORD WINAPI config_reader_thread(void* arg)
{
    const int iterations = (int)(size_t)arg;

    for (int i = 0; i < iterations; ++i) {
        config_lock();
        const Config* c = config();

        /* normalize() guarantees both; a torn read could break either. */
        if (c->bar_height < c->button_h + 2 * c->bar_pad) ++g_lock_inconsist;
        if (c->media_bg_alias && memcmp(c->media_bg, c->display_bg, 3) != 0) ++g_lock_inconsist;

        /* Font names are heap strings that a setter frees and replaces, so a
           locked read must always see one of the two names being written. */
        if (!c->font_name || (strcmp(c->font_name, "Consolas") != 0 &&
                              strcmp(c->font_name, "Segoe UI") != 0)) ++g_lock_inconsist;

        config_unlock();
        ++g_lock_reads;
    }
    return 0;
}

static void t1_17_lock_serializes_reads_and_writes(void)
{
    start_config("t1-17.ini");

    /* Critical sections are re-entrant: a setter called while the lock is
       already held must work, not deadlock. */
    config_lock();
    int nested_ok = config_set_int("checker-tile", 20);
    config_unlock();
    config_unlock();
    expect(nested_ok == 1, "a setter inside a held lock was rejected");
    expect(config()->checker_tile == 20, "the nested setter left checker-tile at %d",
           config()->checker_tile);

    HANDLE reader = CreateThread(NULL, 0, config_reader_thread,
                                 (void*)(intptr_t)3000, 0, NULL);
    expect(reader != NULL, "could not start the reader thread (error %lu)",
           (unsigned long)GetLastError());

    /* Opposite geometry values force normalize() to grow and shrink the bar;
       the alias toggle makes the media colour follow the display colour. */
    for (int i = 0; i < 600; ++i) {
        config_set_int("bar-pad", (i % 2) ? 40 : 1);
        config_set_int("button-height", (i % 2) ? 2 : 60);
        if (i % 2) config_set("media-background", "display-background");
        else       config_set_colour("media-background", 0x11, 0x22, 0x33);
        config_set("font", (i % 2) ? "Consolas" : "Segoe UI");
    }

    DWORD waited = WaitForSingleObject(reader, 2000);
    CloseHandle(reader);
    expect(waited == WAIT_OBJECT_0, "the reader thread did not finish (error %lu)",
           (unsigned long)GetLastError());

    expect(g_lock_reads > 0, "the reader thread read nothing");
    expect(g_lock_inconsist == 0, "%d of %d locked reads saw a half-applied config",
           g_lock_inconsist, g_lock_reads);

    /* The state left behind is the last write. normalize() only ever grows
       bar-height, so the peak (60 + 2*40) survives. */
    expect(config()->bar_pad == 40 && config()->button_h == 2 &&
           config()->bar_height == 140,
           "the final geometry is %d/%d/%d",
           config()->bar_pad, config()->button_h, config()->bar_height);

    config_reset();
}

/* ------------------------------------------------------------ registration */

void register_phase1_tests(void)
{
    test_register("T1.1",  "every key has the documented default",     t1_1_defaults);
    test_register("T1.2",  "a real .ini loads with typed values",      t1_2_load_real_ini);
    test_register("T1.3",  "garbage values keep defaults and warn",    t1_3_garbage_values);
    test_register("T1.4",  "unknown keys are ignored and warned about",t1_4_unknown_keys);
    test_register("T1.5",  "only a changed config is written",         t1_5_dirty_only_writes);
    test_register("T1.6",  "write then reload gives the same config",  t1_6_round_trip);
    test_register("T1.7",  "out-of-range values are clamped",          t1_7_clamps);
    test_register("T1.8",  "the media-background colour alias",        t1_8_colour_aliases);
    test_register("T1.9",  "keyboard bindings come from the config",   t1_9_bindings_remap);
    test_register("T1.10", "window position is remembered",            t1_10_window_position);
    test_register("T1.11", "invalid input changes nothing and warns",  t1_11_invalid_input_changes_nothing);
    test_register("T1.12", "window size is remembered",                t1_12_window_size);
    test_register("T1.13", "a negative position round-trips",          t1_13_negative_position);
    test_register("T1.14", "BOM and comment lines are parsed",         t1_14_comments_and_bom);
    test_register("T1.15", "values that do not fit are rejected",      t1_15_values_that_do_not_fit);
    test_register("T1.16", "recreating the window leaks no GDI objects",t1_16_window_recreation_leak);
    test_register("T1.17", "loader threads read the config through the lock",
                  t1_17_lock_serializes_reads_and_writes);
}
