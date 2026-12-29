#include "definc.h"

#include "config.h"
#include "input.h"     /* Command: the command a binding key belongs to */

#include <stddef.h>
#include <limits.h>

/* --------------------------------------------------------------------------
 * config_keys.c - the one table every tunable lives in. Order is the order the
 * .ini is written in: a key that depends on an earlier one (media-background
 * following display-background) has to come after it.

 * `label`, `tab`, `section` and `sub` drive the settings dialog: a key with no
 * tab shows up only on the "All settings" page. doc/config.md.
 * -------------------------------------------------------------------------- */

#define OFF(field) offsetof(Config, field)

/* The built-in right-click menu: an entry with a sub-menu repeats its own
 * command as the first item of it, except Play / pause, whose sub-menu lists the
 * playback action the state calls for. See doc/config.md for the grammar. */
#define MENU_LAYOUT_DEFAULT \
    "play_pause?:{play?, pause?, seek_back, seek_forward, prev_frame, next_frame}, " \
    "volume_mute?:{volume_mute, volume_up, volume_down}, " \
    "prev, next, enter_fullscreen?, exit_fullscreen?, " \
    "zoom_cycle:{zoom_cycle, zoom_in, zoom_out, -, zoom_auto, zoom_fit, zoom_fill, zoom_hundred}, " \
    "36.\"Pan\":{pan_left, pan_right, pan_up, pan_down}, " \
    "layers?, " \
    "-, show_in_explorer, open_externally, copy_filename, copy_reference, " \
    "-, reload, rename, move_to_trash, " \
    "-, settings, close"

/* Camera raw extensions: the same list as the raw rows of the extension table
 * (mediatype.c). Kept separate so the raw formats stay a block of their own. */
#define RAW_IMAGE_FORMAT_EXTENSIONS \
    "*.3fr;*.ari;*.arw;*.bay;*.braw;*.crw;*.cr2;*.cr3;*.cap;*.data;*.dcs;*.dcr;" \
    "*.dng;*.drf;*.eip;*.erf;*.fff;*.gpr;*.iiq;*.k25;*.kdc;*.mdc;*.mef;*.mos;" \
    "*.mrw;*.nef;*.nrw;*.obm;*.orf;*.pef;*.ptx;*.pxn;*.r3d;*.raf;*.raw;*.rwl;" \
    "*.rw2;*.rwz;*.sr2;*.srf;*.srw;*.x3f"

#define VIEW_ORDER_DEFAULT \
    "*.bmp;*.jpg;*.jpeg;*.jpe;*.jif;*.jfif;*.jfi;*.png;*.apng;*.gif;*.svg;*.psd;" \
    "*.psb;" \
    "*.tga;*.ppm;*.pgm;*.ico;*.cur;*.ani;*.txt;*.md;*.mp4;*.mov;*.m4v;*.3gp;*.3g2;" \
    "*.mkv;*.mk3d;*.webm;*.avi;*.flv;*.asf;*.wmv;*.mpg;*.mpeg;*.m2v;*.vob;*.ts;" \
    "*.mts;*.m2ts;*.ogv;*.webp;*.pcx;*.pcc;*.dcx;*.tif;*.tiff;*.jbg;*.jbig;" \
    "*.lerc1;*.lerc2;" \
    "*.jp2;*.j2c;*.j2k;*.jpf;*.jpm;*.jpg2;*.jpc;*.jpx;*.jpt;" \
    "*.jxl;" \
    "*.ff;" \
    "*.jxr;*.hdp;*.wdp;" \
    "*.avif;*.avifs;" \
    "*.wbmp;" \
    "*.ras;*.sun;*.sunras;*.im1;*.im8;*.im24;*.im32;" \
    "*.sgi;*.rgb;*.rgba;*.bw;*.int;*.inta;" \
    "*.dds;" \
    "*.pdn;" \
    RAW_IMAGE_FORMAT_EXTENSIONS

/* name, label, kind, default, field, min, max, has_range, clamp, enums,
 * enum count, binding slot, tab, section, sub */
static const ConfigKey g_keys[] = {
    {"display-background",    "Display background",        CFG_COLOUR,  "#000000", OFF(display_bg),            0,      0,     false, false, {NULL}, 0, 0, "general", "Surfaces", NULL},
    {"bar-background",        "Control-bar background",    CFG_COLOUR,  "#333333", OFF(bar_bg),                0,      0,     false, false, {NULL}, 0, 0, "general", "Surfaces", NULL},
    {"text-color",            "Status / error text",       CFG_COLOUR,  "#ffffff", OFF(text_fg),               0,      0,     false, false, {NULL}, 0, 0, "general", "Surfaces", NULL},
    {"media-background-mode", "Media background mode",     CFG_ENUM,    "checkerboard", OFF(media_bg_mode),    0,      1,     true,  false, {"checkerboard", "solid"}, 2, 0, "general", "Surfaces", NULL},
    {"media-background",      "Media background",          CFG_COLOUR,  "display-background", OFF(media_bg),   0,      0,     false, false, {NULL}, 0, 0, "general", "Surfaces", NULL},
    {"checker-tile",          "Checker tile size",         CFG_INT,     "16",      OFF(checker_tile),          1,      10000, true,  true,  {NULL}, 0, 0, "general", "Surfaces", NULL},

    {"window-width",          "Saved window width",        CFG_INT,     "800",     OFF(logical_w),             1,      100000, true, false, {NULL}, 0, 0, NULL, "Window", NULL},
    {"window-height",         "Saved window height",       CFG_INT,     "600",     OFF(logical_h),             1,      100000, true, false, {NULL}, 0, 0, NULL, "Window", NULL},
    {"window-x",              "Saved window left",         CFG_INT,     "-1",      OFF(window_x),              0,      0,     false, false, {NULL}, 0, 0, NULL, "Window", NULL},
    {"window-y",              "Saved window top",          CFG_INT,     "-1",      OFF(window_y),              0,      0,     false, false, {NULL}, 0, 0, NULL, "Window", NULL},
    {"window-maximized",      "Saved window maximized",    CFG_BOOL,    "false",   OFF(window_maximized),      0,      0,     false, false, {NULL}, 0, 0, NULL, "Window", NULL},
    {"remember-position",     "Remember window position and size", CFG_BOOL, "true", OFF(remember_position),   0,      0,     false, false, {NULL}, 0, 0, "general", "Window", NULL},
    {"window-title",          "Title bar shows",                   CFG_ENUM,  "basename", OFF(title_mode),      0,      2,     true,  false,
        {"basename", "full-path", "fixed"}, 3, 0, "general", "Window", NULL},
    {"watch-changes",         "Watch the current file for changes", CFG_BOOL, "true", OFF(watch_changes),        0,      0,     false, false, {NULL}, 0, 0, "general", "Behaviour", NULL},
    {"autoplay",              "Autoplay on open",              CFG_BOOL,  "true",    OFF(autoplay),            0,      0,     false, false, {NULL}, 0, 0, "general", "Behaviour", NULL},
    {"reopen-after-restart",  "Restart after reboot",          CFG_BOOL,  "true",    OFF(reopen_after_restart), 0,      0,     false, false, {NULL}, 0, 0, "general", "Behaviour", NULL},
    {"preserve-access-time",  "Do not update a media file's access time", CFG_BOOL, "true", OFF(preserve_access_time), 0, 0, false, false, {NULL}, 0, 0, "general", "Behaviour", NULL},
    {"remember-video-position","Remember where a video stopped", CFG_BOOL, "true",   OFF(remember_video_position), 0,   0,     false, false, {NULL}, 0, 0, "general", "Behaviour", NULL},
    {"remember-text-position","Remember the caret line of a text file", CFG_BOOL, "true", OFF(remember_text_position), 0, 0, false, false, {NULL}, 0, 0, "general", "Behaviour", NULL},
    {"remember-layer-visibility","Remember which layers of a layered file were shown", CFG_BOOL, "true", OFF(remember_layer_visibility), 0, 0, false, false, {NULL}, 0, 0, "general", "Behaviour", NULL},
    {"loading-overlay-ms",    "Loading overlay delay",     CFG_INT,     "10",      OFF(loading_overlay_ms),      0,      60000, true,  true,  {NULL}, 0, 0, "general", "Behaviour", NULL},
    {"image-gpu-rendering",     "Still-image media pane drawn by the GPU",   CFG_ENUM, "none",  OFF(gpu_rendering_image),    0,      1,     true,  false, {"none", "d3d11"}, 2, 0, "general", "Rendering", "Images"},
    {"animation-gpu-rendering", "Animation media pane drawn by the GPU",     CFG_ENUM, "none",  OFF(gpu_rendering_animation), 0,      1,     true,  false, {"none", "d3d11"}, 2, 0, "general", "Rendering", "Animations"},
    {"video-gpu-rendering",     "Video media pane drawn by the GPU",         CFG_ENUM, "d3d11", OFF(gpu_rendering_video),     0,      1,     true,  false, {"none", "d3d11"}, 2, 0, "general", "Rendering", "Videos"},

    {"bar-position",          "Control bar position",      CFG_ENUM,    "bottom",  OFF(bar_position),          0,      3,     true, false,
        {"top", "left", "right", "bottom"}, 4, 0, "layout", "Bar", NULL},
    {"bar-align",             "Control bar fills from",    CFG_ENUM,    "start",   OFF(bar_align),            0,      1,     true, false,
        {"start", "end"}, 2, 0, "layout", "Bar", NULL},
    {"bar-thickness",         "Control-bar thickness",     CFG_INT,     "40",      OFF(bar_thickness),         1,      100000, true, false, {NULL}, 0, 0, "layout", "Bar", NULL},
    {"bar-pad",               "Bar padding",               CFG_INT,     "8",       OFF(bar_pad),               0,      10000, true,  true,  {NULL}, 0, 0, "layout", "Bar", NULL},
    {"button-width",          "Button width",              CFG_INT,     "36",      OFF(button_w),              1,      100000, true, false, {NULL}, 0, 0, "layout", "Bar", NULL},
    {"button-height",         "Button height",             CFG_INT,     "24",      OFF(button_h),              1,      100000, true, false, {NULL}, 0, 0, "layout", "Bar", NULL},
    {"volume-slider-max-width","Volume slider maximum width", CFG_INT,  "150",     OFF(volume_slider_max_w),   1,      100000, true, false, {NULL}, 0, 0, "layout", "Bar", NULL},
    {"font",                  "Text-view font",            CFG_FONT,    "Consolas", OFF(font_name),           0,      0,     false, false, {NULL}, 0, 0, "layout", "Fonts", NULL},
    {"font-size",             "Text-view font size",       CFG_INT,     "14",      OFF(font_size),             1,      10000, true, false, {NULL}, 0, 0, "layout", "Fonts", NULL},
    {"ui-font",               "Menu / dialog font",        CFG_FONT,    "Segoe UI", OFF(ui_font_name),        0,      0,     false, false, {NULL}, 0, 0, "layout", "Fonts", NULL},
    {"ui-font-size",          "Menu / dialog font size",   CFG_INT,     "14",      OFF(ui_font_size),          1,      10000, true, false, {NULL}, 0, 0, "layout", "Fonts", NULL},

    {"text-selection-color",  "Selection highlight",       CFG_COLOUR,  "#6699cc", OFF(text_selection),        0,      0,     false, false, {NULL}, 0, 0, "colors", "Text pane", "Highlights"},
    {"text-line-highlight",   "Caret-line highlight",      CFG_COLOUR,  "#333333", OFF(text_line_bg),          0,      0,     false, false, {NULL}, 0, 0, "colors", "Text pane", "Highlights"},
    {"text-number-color",     "Line-number text",          CFG_COLOUR,  "#c0c0c0", OFF(text_number_fg),        0,      0,     false, false, {NULL}, 0, 0, "colors", "Text pane", "Numbers"},
    {"text-number-background","Line-number margin",        CFG_COLOUR,  "#333333", OFF(text_number_bg),        0,      0,     false, false, {NULL}, 0, 0, "colors", "Text pane", "Numbers"},
    {"text-whitespace-color", "Visible-whitespace glyph",  CFG_COLOUR,  "#ff8080", OFF(text_ws_fg),            0,      0,     false, false, {NULL}, 0, 0, "colors", "Text pane", "Whitespace"},

    {"text-caret-alpha",      "Caret opacity",             CFG_INT,     "200",     OFF(caret_alpha),           0,      255,   true,  true,  {NULL}, 0, 0, "text", "Text pane", "Caret"},
    {"text-caret-blink-ms",   "Caret blink period",        CFG_INT,     "500",     OFF(caret_blink_ms),        0,      10000, true,  true,  {NULL}, 0, 0, "text", "Text pane", "Caret"},
    {"text-caret-width",      "Caret thickness",           CFG_INT,     "1",       OFF(caret_width),           1,      10,    true,  true,  {NULL}, 0, 0, "text", "Text pane", "Caret"},
    {"text-tab-width",        "Tab width",                 CFG_INT,     "4",       OFF(tab_width),             1,      1024,  true,  true,  {NULL}, 0, 0, "text", "Text pane", "Margins"},
    {"text-number-pad",       "Number-column gap",         CFG_INT,     "10",      OFF(number_pad),            0,      10000, true,  true,  {NULL}, 0, 0, "text", "Text pane", "Margins"},
    {"text-whitespace-size",  "Visible-whitespace dot size", CFG_INT,   "1",       OFF(whitespace_size),       0,      10,    true,  true,  {NULL}, 0, 0, "text", "Text pane", "Margins"},

    {"control-bar-visibility","Control bar visibility",    CFG_ENUM,    "always",        OFF(bar_visibility), 0, 2, true, false,
        {"never", "video+animation", "always"}, 3, 0, "general", "Control bar", NULL},
    {"fullscreen-bar-visibility","Control bar visibility in fullscreen", CFG_ENUM, "never", OFF(fullscreen_bar_visibility), 0, 2, true, false,
        {"never", "video+animation", "always"}, 3, 0, "general", "Control bar", NULL},
    {"time-label-mode",       "Seek-bar label shows",      CFG_ENUM,    "current", OFF(time_label_mode),       0,      1,     true,  false,
        {"current", "remaining"}, 2, 0, "general", "Control bar", NULL},

    {"default-zoom-image",    "Starting zoom for still images", CFG_ENUM, "auto-fit", OFF(default_zoom_image), 0, 3, true, false,
        {"fit", "fill", "100", "auto-fit"}, 4, 0, "zoom", "Zoom", "Defaults"},
    {"default-zoom-animation","Starting zoom for animations", CFG_ENUM, "auto-fit", OFF(default_zoom_animation), 0, 3, true, false,
        {"fit", "fill", "100", "auto-fit"}, 4, 0, "zoom", "Zoom", "Defaults"},
    {"default-zoom-video",    "Starting zoom for videos",  CFG_ENUM,    "fit",     OFF(default_zoom_video),    0,      3,     true,  false,
        {"fit", "fill", "100", "auto-fit"}, 4, 0, "zoom", "Zoom", "Defaults"},
    {"zoom-step",             "Zoom step per +/-",         CFG_FLOAT,   "0.1",     OFF(zoom_step),             0.01,   10.0,  true,  true,  {NULL}, 0, 0, "zoom", "Zoom", "Steps"},
    {"middle-zoom-step",      "Zoom per pixel of middle-button travel", CFG_FLOAT, "0.004", OFF(middle_zoom_step), 0.0001, 10.0, true, true, {NULL}, 0, 0, "zoom", "Zoom", "Steps"},
    {"pan-beyond-edges",      "Panning past the media edges", CFG_ENUM, "never",  OFF(pan_edges_mode),     0,      2,     true,  false,
        {"always", "bounded", "never"}, 3, 0, "zoom", "Panning", NULL},
    {"pan-invert",            "Pan keys move the media, not the view", CFG_BOOL, "false", OFF(pan_invert),      0,      0,     false, false, {NULL}, 0, 0, "zoom", "Panning", NULL},
    {"upscale-image",         "Image upscaling",           CFG_ENUM,    "nearest", OFF(upscale_image),         0,      1,     true,  false, {"nearest", "linear"}, 2, 0, "zoom", "Resampling", "Images"},
    {"downscale-image",       "Image downscaling",         CFG_ENUM,    "linear",  OFF(downscale_image),       0,      1,     true,  false, {"nearest", "linear"}, 2, 0, "zoom", "Resampling", "Images"},
    {"upscale-animation",     "Animation upscaling",       CFG_ENUM,    "nearest", OFF(upscale_animation),     0,      1,     true,  false, {"nearest", "linear"}, 2, 0, "zoom", "Resampling", "Animations"},
    {"downscale-animation",   "Animation downscaling",     CFG_ENUM,    "nearest", OFF(downscale_animation),   0,      1,     true,  false, {"nearest", "linear"}, 2, 0, "zoom", "Resampling", "Animations"},
    {"upscale-video",         "Video upscaling",           CFG_ENUM,    "nearest", OFF(upscale_video),         0,      1,     true,  false, {"nearest", "linear"}, 2, 0, "zoom", "Resampling", "Videos"},
    {"downscale-video",       "Video downscaling",         CFG_ENUM,    "nearest", OFF(downscale_video),       0,      1,     true,  false, {"nearest", "linear"}, 2, 0, "zoom", "Resampling", "Videos"},

    {"seek-step-seconds",     "Seek jump size",            CFG_FLOAT,   "10",      OFF(seek_step_seconds),     0.0,    3600.0, true, true, {NULL}, 0, 0, "playback", "Timing", NULL},
    {"loop-vieworder",        "Loop at the ends of the view order", CFG_BOOL, "true", OFF(loop_vieworder),      0,      0,     false, false, {NULL}, 0, 0, "playback", "Looping", NULL},
    {"loop-videos",           "Loop videos",               CFG_BOOL,    "true",    OFF(loop_videos),           0,      0,     false, false, {NULL}, 0, 0, "playback", "Looping", NULL},
    {"loop-animations",       "Loop animations",           CFG_BOOL,    "true",    OFF(loop_animations),       0,      0,     false, false, {NULL}, 0, 0, "playback", "Looping", NULL},
    {"stream-animations",     "Stream animations",         CFG_BOOL,    "true",    OFF(stream_animations),     0,      0,     false, false, {NULL}, 0, 0, "playback", "Decoding", "Animations"},
    {"video-decode-ahead",    "Decode-ahead buffer",       CFG_INT,     "250",     OFF(video_decode_ahead_ms), 1,      60000, true,  true,  {NULL}, 0, 0, "playback", "Decoding", "Video"},
    {"video-hardware-decode", "Video hardware decoding",   CFG_ENUM,    "auto",    OFF(video_hw_decode),       0,      7,     true,  false,
        {"none", "auto", "cuvid", "qsv", "amf", "cuda", "d3d11va", "dxva2"}, 8, 0, "playback", "Decoding", "Video"},

    {"view-order-pattern",    "Media view-order filter",   CFG_LONG_STRING, VIEW_ORDER_DEFAULT, OFF(view_order_pattern), 0, 0, false, false, {NULL}, 0, 0, "list", "View order", "Filter"},
    {"view-order-explorer",   "Read the view order from Explorer", CFG_BOOL, "true", OFF(view_order_explorer), 0, 0, false, false, {NULL}, 0, 0, "list", "View order", "Source"},
    {"view-order-fallback",   "View order when Explorer has none", CFG_ENUM, "modified-desc", OFF(view_order_fallback), 0, 10, true, false,
        {"none", "alpha-asc", "alpha-desc", "version-asc", "version-desc", "created-asc", "created-desc", "modified-asc", "modified-desc", "size-asc", "size-desc"}, 11, 0, "list", "View order", "Fallback"},
    {"preload-prev-count",    "Cached items behind the cursor", CFG_INT, "0",       OFF(preload_prev_count),    0,      64,    true,  true,  {NULL}, 0, 0, "list", "View order", "Preloading"},
    {"preload-next-count",    "Cached items ahead of the cursor", CFG_INT, "1",     OFF(preload_next_count),    0,      64,    true,  true,  {NULL}, 0, 0, "list", "View order", "Preloading"},
    {"preload-threads",       "Parallel preload decodes",     CFG_INT,     "2",       OFF(preload_thread_limit),  0,      INT_MAX, true,  true,  {NULL}, 0, 0, "list", "View order", "Preloading"},
    {"split-layout",          "Split-screen layout",       CFG_ENUM,    "left-right", OFF(split_layout),       0,      4,     true,  false,
        {"left-right", "right-left", "top-bottom", "bottom-top", "none"}, 5, 0, "list", "Split screen", "Layout"},
    {"split-text-pattern",    "Description-file filter",   CFG_STRING,  "*.txt;*.md", OFF(split_text_pattern),  0,      0,     false, false, {NULL}, 0, 0, "list", "Split screen", "Layout"},
    {"split-separator",       "Separator position",        CFG_FLOAT,   "0.5",     OFF(split_separator),       0.0,    1.0,   true,  true,  {NULL}, 0, 0, "list", "Split screen", "Separator"},
    {"split-separator-limit", "Separator hard limit",      CFG_FLOAT,   "0.1",     OFF(split_separator_limit), 0.0,    0.5,   true,  true,  {NULL}, 0, 0, "list", "Split screen", "Separator"},
    {"split-separator-auto-limit", "Separator auto-position limit", CFG_FLOAT, "0.2", OFF(split_separator_auto_limit), 0.0, 0.5, true, true, {NULL}, 0, 0, "list", "Split screen", "Separator"},

    {"menu-items",            "Right-click menu",          CFG_LONG_STRING, MENU_LAYOUT_DEFAULT, OFF(menu_items),    0,      0,     false, false, {NULL}, 0, 0, "menu", "Menu", NULL},

    {"bind-prev",             "Previous media",            CFG_BINDING, "mouse_back, left, media_prev, tap_on_display_left_quarter",  OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_PREV, "bindings", "Navigation", NULL},
    {"bind-next",             "Next media",                CFG_BINDING, "mouse_forward, right, media_next, tap_on_display_right_quarter", OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_NEXT, "bindings", "Navigation", NULL},
    {"bind-play-pause",       "Play / pause",              CFG_BINDING, "space, k, left_click_on_display, tap_on_display, media_play_pause", OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_PLAY_PAUSE, "bindings", "Playback", NULL},
    {"bind-prev-frame",       "Previous frame",            CFG_BINDING, "comma",                                       OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_PREV_FRAME, "bindings", "Playback", NULL},
    {"bind-next-frame",       "Next frame",                CFG_BINDING, "period",                                      OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_NEXT_FRAME, "bindings", "Playback", NULL},
    {"bind-seek-back",        "Seek back",                 CFG_BINDING, "j",                                           OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_SEEK_BACK, "bindings", "Playback", NULL},
    {"bind-seek-forward",     "Seek forward",              CFG_BINDING, "l",                                           OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_SEEK_FORWARD, "bindings", "Playback", NULL},
    {"bind-fullscreen",       "Toggle fullscreen",         CFG_BINDING, "f11, f, double_click_on_display, double_tap_on_display_center_half", OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_TOGGLE_FULLSCREEN, "bindings", "View", NULL},
    {"bind-exit-fullscreen",  "Leave fullscreen",          CFG_BINDING, "esc",                                         OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_EXIT_FULLSCREEN, "bindings", "View", NULL},
    {"bind-zoom-cycle",       "Cycle zoom",                CFG_BINDING, "o",                                           OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_ZOOM_CYCLE, "bindings", "View", NULL},
    {"bind-zoom-in",          "Zoom in",                   CFG_BINDING, "plus",                                        OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_ZOOM_IN, "bindings", "View", NULL},
    {"bind-zoom-out",         "Zoom out",                  CFG_BINDING, "minus",                                       OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_ZOOM_OUT, "bindings", "View", NULL},
    {"bind-pan-up",           "Pan up",                    CFG_BINDING, "w",                                           OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_PAN_UP, "bindings", "View", NULL},
    {"bind-pan-left",         "Pan left",                  CFG_BINDING, "a",                                           OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_PAN_LEFT, "bindings", "View", NULL},
    {"bind-pan-down",         "Pan down",                  CFG_BINDING, "s",                                           OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_PAN_DOWN, "bindings", "View", NULL},
    {"bind-pan-right",        "Pan right",                 CFG_BINDING, "d",                                           OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_PAN_RIGHT, "bindings", "View", NULL},
    {"bind-auto-separator",   "Auto-place separator",      CFG_BINDING, "double_click_on_split_divider, double_tap_on_split_divider", OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_AUTO_SEPARATOR, "bindings", "View", NULL},
    {"bind-reset-layers",     "Reset layer visibility",    CFG_BINDING, "none",                                        OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_RESET_LAYERS, "bindings", "Layers", NULL},
    {"bind-close-layer-menu", "Close the layer list",      CFG_BINDING, "esc",                                         OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_CLOSE_LAYER_MENU, "bindings", "Layers", NULL},
    {"bind-volume-up",        "Volume up",                 CFG_BINDING, "volume_up",                                   OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_VOLUME_UP, "bindings", "Audio", NULL},
    {"bind-volume-down",      "Volume down",               CFG_BINDING, "volume_down",                                 OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_VOLUME_DOWN, "bindings", "Audio", NULL},
    {"bind-mute",             "Mute",                      CFG_BINDING, "m, volume_mute",                          OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_VOLUME_MUTE, "bindings", "Audio", NULL},
    {"bind-rename",           "Rename",                    CFG_BINDING, "f2",                                          OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_RENAME, "bindings", "File actions", NULL},
    {"bind-explorer",         "Show in Explorer",          CFG_BINDING, "u",                                           OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_SHOW_IN_EXPLORER, "bindings", "File actions", NULL},
    {"bind-copy-filename",    "Copy filename",             CFG_BINDING, "ctrl+c",                                      OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_COPY_FILENAME, "bindings", "File actions", NULL},
    {"bind-copy-reference",   "Copy reference",            CFG_BINDING, "ctrl+shift+c",                                OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_COPY_REFERENCE, "bindings", "File actions", NULL},
    {"bind-move-to-trash",    "Move to trash",             CFG_BINDING, "delete",                                      OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_MOVE_TO_TRASH, "bindings", "File actions", NULL},
    {"bind-open-externally",  "Open externally",           CFG_BINDING, "e",                                           OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_OPEN_EXTERNALLY, "bindings", "File actions", NULL},
    {"bind-reload",           "Reload",                    CFG_BINDING, "f5, ctrl+r",                                  OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_RELOAD, "bindings", "File actions", NULL},
    {"bind-settings",         "Open settings",             CFG_BINDING, "ctrl+p",                                      OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_SETTINGS, "bindings", "Dialogs", NULL},
    {"bind-settings-close",   "Close settings",            CFG_BINDING, "none",                                        OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_SETTINGS_CLOSE, "bindings", "Dialogs", NULL},
    {"bind-close-app",        "Close app",                 CFG_BINDING, "ctrl+w",                                      OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_CLOSE_APP, "bindings", "Dialogs", NULL},
    {"bind-about",            "About",                     CFG_BINDING, "f1",                                          OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_ABOUT, "bindings", "Dialogs", NULL},
    {"bind-open-menu",        "Open context menu",         CFG_BINDING, "apps",                                        OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_OPEN_MENU, "bindings", "Dialogs", NULL},
    {"bind-rename-confirm",   "Rename confirm",            CFG_BINDING, "none",                                        OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_RENAME_CONFIRM, "bindings", "Dialogs", NULL},
    {"bind-rename-cancel",    "Rename cancel",             CFG_BINDING, "none",                                        OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_RENAME_CANCEL, "bindings", "Dialogs", NULL},

    {"touchpad-enabled",      "Two-finger touchpad gestures", CFG_BOOL, "true",      OFF(touchpad_enabled),      0,      0,     false, false, {NULL}, 0, 0, "devices", "Touchpad", NULL},
    {"touchpad-scale-x",      "Pan per full horizontal sweep", CFG_FLOAT, "1500",    OFF(touchpad_scale_x),      0.0,    100000.0, true, true, {NULL}, 0, 0, "devices", "Touchpad", NULL},
    {"touchpad-scale-y",      "Pan per full vertical sweep",  CFG_FLOAT, "1500",     OFF(touchpad_scale_y),      0.0,    100000.0, true, true, {NULL}, 0, 0, "devices", "Touchpad", NULL},

    {"pan-navigate-touchscreen","Touch pan shows the neighbour", CFG_BOOL, "true",   OFF(pan_navigate_touchscreen), 0, 0, false, false, {NULL}, 0, 0, "devices", "Pan navigation", NULL},
    {"pan-navigate-mouse",    "Mouse drag shows the neighbour", CFG_BOOL, "false",   OFF(pan_navigate_mouse),      0, 0, false, false, {NULL}, 0, 0, "devices", "Pan navigation", NULL},
    {"pan-navigate-touchpad", "Touchpad pan shows the neighbour", CFG_BOOL, "true",  OFF(pan_navigate_touchpad),   0, 0, false, false, {NULL}, 0, 0, "devices", "Pan navigation", NULL},
    {"pan-coast-touchscreen", "Touch pan lets the media coast", CFG_BOOL, "true",    OFF(pan_coast_touchscreen),   0, 0, false, false, {NULL}, 0, 0, "devices", "Pan coasting", NULL},
    {"pan-coast-mouse",       "Mouse drag lets the media coast", CFG_BOOL, "true",   OFF(pan_coast_mouse),         0, 0, false, false, {NULL}, 0, 0, "devices", "Pan coasting", NULL},
    {"pan-coast-touchpad",    "Touchpad pan lets the media coast", CFG_BOOL, "true", OFF(pan_coast_touchpad),      0, 0, false, false, {NULL}, 0, 0, "devices", "Pan coasting", NULL},
    {"pan-navigate-speed-weight","Weight of the coast a pan's speed predicts", CFG_FLOAT, "8",   OFF(pan_speed_weight),   0.0,   100.0, true, true, {NULL}, 0, 0, "devices", "Pan navigation", NULL},
    {"pan-navigate-speed-window-ms","How far back the pan's steps count", CFG_INT, "500", OFF(pan_speed_window_ms), 1,   10000, true, true, {NULL}, 0, 0, "devices", "Pan navigation", NULL},
    {"pan-coast-inertia-divisor",   "Speed division per coast interval", CFG_FLOAT, "1.5", OFF(pan_coast_inertia_divisor), 1.0, 100.0, true, true, {NULL}, 0, 0, "devices", "Pan coasting", NULL},
    {"pan-coast-inertia-ms",        "Milliseconds per coast interval",   CFG_INT, "16",   OFF(pan_coast_inertia_ms),  1,     10000, true, true, {NULL}, 0, 0, "devices", "Pan coasting", NULL},

    {"shell-thumbnail-cache", "Use the shell thumbnail cache", CFG_BOOL, "true",     OFF(shell_thumbnail_cache), 0,      0,     false, false, {NULL}, 0, 0, "integration", "Thumbnails", NULL},
    {"loader-thread-worker-timeout-ms", "Idle loader worker lifetime", CFG_INT, "30000", OFF(loader_worker_timeout_ms), 1, 3600000, true, true, {NULL}, 0, 0, "integration", "Loader threads", NULL},
};

int config_key_count(void) { return (int)countof(g_keys); }

const ConfigKey* config_key_table(void) { return g_keys; }

const ConfigKey* config_find_key(const char* name)
{
    if (!name) return NULL;
    for (int i = 0; i < (int)countof(g_keys); ++i)
        if (_stricmp(g_keys[i].name, name) == 0) return &g_keys[i];
    return NULL;
}
