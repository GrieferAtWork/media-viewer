#ifndef APP_CONFIG_H
#define APP_CONFIG_H

#include "definc.h"

#include <stddef.h>
#include <stdbool.h>
#include <windows.h>
#include "input.h"     /* Command enum and Binding: the bindings live in the config */
#include "mediatype.h" /* MediaKind: the default-zoom keys are chosen by media class */
#include "pixel.h"     /* color_bgr: every stored colour */

/* A command can be triggered by several keys and mouse gestures. The cap is a
 * fixed size because the command list is compile-time fixed. */
#define MAX_BINDINGS_PER_COMMAND 8

/* --------------------------------------------------------------------------
 * config.c - every tunable in one key table: default, kind, storage in Config,
 * valid range. Parsing, UI setters and serialisation share one validate-and-store
 * path. No UI module hard-codes a colour, size or font: it reads the app's Config.
 * A setter takes effect on the next ui_invalidate(); the window is not recreated.
 * -------------------------------------------------------------------------- */

typedef enum ZoomMode {
    ZOOM_FIT = 0,
    ZOOM_FILL = 1,
    ZOOM_HUNDRED = 2,
    /* Fit capped at 1/1: media smaller than the area keeps its own pixels.
     * Only reachable through the default-zoom-* .ini keys. */
    ZOOM_AUTO_FIT = 3,
    /* Zoom set by the wheel or +/-: a stored rational, not a .ini value. */
    ZOOM_CUSTOM = 4
} ZoomMode;

typedef enum MediaBgMode {
    MEDIA_BG_CHECKERBOARD = 0,
    MEDIA_BG_SOLID = 1
} MediaBgMode;

typedef enum SplitLayout {
    SPLIT_LEFT_RIGHT  = 0,
    SPLIT_RIGHT_LEFT  = 1,
    SPLIT_TOP_BOTTOM  = 2,
    SPLIT_BOTTOM_TOP  = 3,
    SPLIT_NONE        = 4    /* no split-screen: media and text stay separate items */
} SplitLayout;

typedef enum ScaleMethod {
    SCALE_NEAREST = 0,
    SCALE_LINEAR  = 1     /* area average when downsampling */
} ScaleMethod;

/* How FFmpeg decodes video. The names are FFmpeg's: a dedicated vendor decoder
 * (`<codec>_cuvid`, ...) or a hwaccel device on the ordinary decoder. `auto` takes
 * the first one the machine supports; anything else falls back to software. */
typedef enum VideoHardware {
    HW_NONE = 0,      /* software decoding */
    HW_AUTO = 1,      /* whichever hardware way works here */
    HW_CUVID = 2,     /* NVDEC as its own decoder */
    HW_QSV = 3,       /* Intel Quick Sync */
    HW_AMF = 4,       /* AMD AMF */
    HW_CUDA = 5,      /* NVDEC hwaccel on the ordinary decoder */
    HW_D3D11VA = 6,   /* Direct3D 11 hwaccel */
    HW_DXVA2 = 7      /* Direct3D 9 hwaccel */
} VideoHardware;

/* How the media pane is painted. `d3d11` draws it with a Direct3D 11 swap chain;
 * `none` keeps the CPU composite. */
typedef enum GpuRenderMode {
    GPU_RENDER_NONE  = 0,
    GPU_RENDER_D3D11 = 1
} GpuRenderMode;

/* Control-bar visibility modes: parsed and stored here, applied by the bar. */
typedef enum BarVisibility {
    BAR_NEVER = 0,
    BAR_VIDEO_ANIMATION = 1,   /* bar for video / animation media */
    BAR_ALWAYS = 2             /* the `control-bar-visibility` default */
} BarVisibility;

/* How far the media may be panned away from the centre of its pane. `never`
 * also pins every axis the media does not fill to the centre of the pane. */
typedef enum PanEdgesMode {
    PAN_EDGES_ALWAYS  = 0,   /* the media may be dragged entirely out of view */
    PAN_EDGES_BOUNDED = 1,   /* the media rect never leaves the pane */
    PAN_EDGES_NEVER   = 2    /* as bounded, plus centring on the unfilled axes */
} PanEdgesMode;

/* Which edge of the client area the control bar runs along. */
typedef enum BarPosition {
    BAR_POS_TOP    = 0,
    BAR_POS_LEFT   = 1,
    BAR_POS_RIGHT  = 2,
    BAR_POS_BOTTOM = 3    /* default */
} BarPosition;

/* Which end of the bar the controls are placed at. It is also the end a slider
 * counts from: `start` is left for a top/bottom bar and top for a side bar,
 * `end` is right and bottom. */
typedef enum BarAlign {
    BAR_ALIGN_START = 0,   /* default */
    BAR_ALIGN_END   = 1
} BarAlign;

/* What the bar's time label reads first: the time already played, or the time
 * left of the run. The total is the same either way. */
typedef enum TimeLabelMode {
    TIME_LABEL_CURRENT   = 0,
    TIME_LABEL_REMAINING = 1
} TimeLabelMode;

/* What the title bar shows for the item on screen. `fixed` shows the app name
 * whatever the pipeline holds. */
typedef enum TitleMode {
    TITLE_BASENAME  = 0,   /* the file name, without its folder */
    TITLE_FULL_PATH = 1,   /* the path as opened */
    TITLE_FIXED     = 2    /* APP_TITLE_TEXT */
} TitleMode;

/* The name a `window-title = fixed` title bar shows. */
#define APP_TITLE_TEXT "Media Viewer"

/* How the view order is built when no Explorer view order is available: the
 * folder holding the launched file, sorted by the chosen key. */
typedef enum ViewOrderFallback {
    VO_FALLBACK_NONE = 0,        /* the launched file stands alone */
    VO_FALLBACK_ALPHA_ASC = 1,   /* the order the directory reports the files in */
    VO_FALLBACK_ALPHA_DESC = 2,  /* that order reversed */
    VO_FALLBACK_VERSION_ASC = 3, /* name, digits read as numbers */
    VO_FALLBACK_VERSION_DESC = 4,
    VO_FALLBACK_CREATED_ASC = 5,
    VO_FALLBACK_CREATED_DESC = 6,
    VO_FALLBACK_MODIFIED_ASC = 7,
    VO_FALLBACK_MODIFIED_DESC = 8,
    VO_FALLBACK_SIZE_ASC = 9,
    VO_FALLBACK_SIZE_DESC = 10
} ViewOrderFallback;

/* One rejected value: the key it is about (NULL when it is not about one key)
 * and the readable message. A config keeps a list of these; the settings dialog
 * keeps its own. */
typedef struct ConfigWarning {
    char* key;     // [0..1] [owned] the key the message is about
    char* text;    // [1..1] [owned] the message
} ConfigWarning;

typedef struct ConfigWarnings {
    ConfigWarning* items;   // [0..1] [owned] [0..count] [owned]
    int            count;   // messages in the set
    int            cap;     // slots `items` was allocated for
} ConfigWarnings;

/* The settings of one Application. Its heap strings are owned by it and replaced
 * by the setters. Sizes are logical (96 dpi) pixels. */
typedef struct Config {
    color_bgr display_bg;             /* everything that is not media or UI */
    color_bgr bar_bg;                 /* control-bar band */
    color_bgr text_fg;                /* status / error text */
    color_bgr media_bg;               /* solid "media background" colour */
    MediaBgMode media_bg_mode;        /* checkerboard (default) or solid */
    bool media_bg_alias;              /* true: media_bg tracks display_bg */
    int checker_tile;                 /* logical px per tile: 1..10000 */

    int logical_w;                    /* default client width */
    int logical_h;                    /* default client height */
    BarPosition bar_position;         /* the edge the control bar runs along */
    BarAlign    bar_align;            /* the end of the bar the controls start at */
    int bar_thickness;                /* across the bar: height for a top/bottom bar,
                                       * width for a side bar; kept as written */
    int bar_pad;
    int button_w;
    int button_h;
    int volume_slider_max_w;          /* the volume track bar never grows past this
                                       * many logical px along the bar */
    int font_size;                    /* status / text-view font */
    int ui_font_size;                 /* context-menu text font */
    char* font_name;                  /* [0..1] [owned] heap string */
    char* ui_font_name;               /* [0..1] [owned] heap string */

    /* Text pane (Scintilla): margins and sizes are pane pixels, taken as
     * given - Scintilla does its own DPI handling. */
    color_bgr text_selection;         /* selection highlight */
    color_bgr text_line_bg;           /* caret-line highlight */
    color_bgr text_number_fg;         /* line-number text */
    color_bgr text_number_bg;         /* line-number margin */
    color_bgr text_ws_fg;             /* visible-whitespace glyph */
    int caret_alpha;                  /* caret opacity 0..255 */
    int caret_blink_ms;               /* caret blink period: 0 = steady */
    int caret_width;                  /* caret thickness in px */
    int tab_width;                    /* columns per tab */
    int number_pad;                   /* gap between the number column and the text */
    int whitespace_size;              /* dot size for visible whitespace */

    BarVisibility bar_visibility;     /* never / video+animation / always */
    BarVisibility fullscreen_bar_visibility;  /* the same modes, while fullscreen */
    TimeLabelMode time_label_mode;    /* the seek bar's label: elapsed or remaining */
    ZoomMode default_zoom_image;      /* the rule a still image's view starts with */
    ZoomMode default_zoom_animation;  /* likewise for a media with several frames */
    ZoomMode default_zoom_video;      /* likewise for a video */
    double zoom_step;                 /* fraction of the zoom per +/-: 0.01..10 */
    double middle_zoom_step;          /* fraction of the zoom per screen pixel the
                                       * pointer moves while the middle button is held */
    double seek_step_seconds;         /* seconds a seek command jumps: 0..3600 */
    bool autoplay;
    char* view_order_pattern;         /* [0..1] [owned] ';' separated wildcards */
    bool view_order_explorer;         /* the order is read from an Explorer view */
    ViewOrderFallback view_order_fallback; /* the order built when there is no Explorer order */
    char* menu_items;                 /* [0..1] [owned] the right-click menu layout:
                                       * `,`-separated items, see doc/config.md */
    SplitLayout split_layout;
    char* split_text_pattern;         /* [0..1] [owned] wildcards a neighbour must
                                       * match to be the description side of a unit */
    double split_separator;           /* 0.0 = left/top, 1.0 = right/bottom */
    double split_separator_limit;     /* the separator never leaves [limit, 1-limit] */
    double split_separator_auto_limit;/* the extra clamp auto-positioning adds */
    bool watch_changes;
    bool preserve_access_time;        /* reads of a media file leave its
                                       * last-access time untouched */
    bool remember_position;           /* remembers placement *and* size */
    TitleMode title_mode;             /* what the title bar shows for the item on screen */
    bool remember_video_position;     /* the frame a video or animation stopped at */
    bool remember_text_position;      /* the caret line and top line of a text file */
    bool remember_layer_visibility;   /* which layers of a layered file were shown */
    bool window_placement_known;      /* false: window-x/window-y/window-maximized are placeholders */
    int window_x;                     /* [valid_if(window_placement_known)] outer origin of the restored window */
    int window_y;                     /* [valid_if(window_placement_known)] likewise */
    bool window_maximized;            /* [valid_if(window_placement_known)] the show state the window was left in */
    int  loading_overlay_ms;          /* decode time past which a decode still
                                       * in flight arms the "Loading..." overlay:
                                       * 0..60000 ms */
    ScaleMethod upscale_image;
    ScaleMethod downscale_image;
    ScaleMethod upscale_animation;
    ScaleMethod downscale_animation;
    ScaleMethod upscale_video;
    ScaleMethod downscale_video;
    bool loop_vieworder;
    bool loop_videos;
    bool loop_animations;
    int  video_decode_ahead_ms;           /* milliseconds of video the decoder
                                           * keeps ready: 10..60000 */
    VideoHardware video_hw_decode;        /* none = software decoding; auto =
                                           * the first hardware way that works */
    GpuRenderMode gpu_rendering_image;    /* the media rect of a still image is
                                           * painted by a Direct3D 11 swap chain */
    GpuRenderMode gpu_rendering_animation;/* likewise for a media whose frames advance */
    GpuRenderMode gpu_rendering_video;    /* likewise for a video */
    PanEdgesMode pan_edges_mode;      /* how far the media may be dragged out of the area */
    bool pan_invert;                  /* pan commands move the media the other way */
    bool pan_navigate_touchscreen;    /* a touchscreen pan shows the neighbour beside the media */
    bool pan_navigate_mouse;          /* a left-button drag does the same */
    bool pan_navigate_touchpad;       /* a two-finger pad pan does the same */
    bool pan_coast_touchscreen;       /* a touchscreen pan leaves the media coasting when it
                                       * ends short of the neighbour */
    bool pan_coast_mouse;             /* a left-button drag does the same */
    bool pan_coast_touchpad;          /* a two-finger pad pan does the same */
    double pan_speed_weight;          /* how much of the coast a pan's speed predicts counts
                                       * toward the step onto the neighbour */
    int    pan_speed_window_ms;       /* milliseconds of pan motion that count toward that
                                       * speed: a step this many ms older than the newest one
                                       * counts nothing */
    double pan_coast_inertia_divisor; /* the speed a pan leaves the media coasting with is
                                       * divided by this much every `pan-coast-inertia-ms` */
    int    pan_coast_inertia_ms;      /* the interval the coast's decay is measured in: the
                                       * screen refresh only decides how finely it is sampled */
    int preload_prev_count;           /* view-order entries decoded behind the cursor */
    int preload_next_count;           /* view-order entries decoded ahead of it */
    int preload_thread_limit;         /* cached decodes running at the same time */
    bool stream_animations;
    bool shell_thumbnail_cache;       /* a loader thread asks the shell's thumbnail
                                       * cache for a stored picture of the file it
                                       * is about to decode */
    bool reopen_after_restart;        /* re-launch after the OS ends the session */
    int  loader_worker_timeout_ms;    /* how long a parked loader worker waits
                                       * for the next claim before it ends:
                                       * 1..3600000 ms */
    bool touchpad_enabled;            /* two-finger pad gestures are handled */
    double touchpad_scale_x;          /* screen px a full left-to-right pad sweep pans */
    double touchpad_scale_y;          /* screen px a full top-to-bottom pad sweep pans */

    /* Every command carries the triggers that run it: only the first
     * binding_count[cmd] entries of bindings[cmd] are in use. */
    Binding bindings[CMD_COUNT][MAX_BINDINGS_PER_COMMAND];   /* [1..1] [0..binding_count[cmd]] */
    int     binding_count[CMD_COUNT];                        /* triggers per command: never more than MAX_BINDINGS_PER_COMMAND */

    /* The model's own state: the file it reads and writes, whether it moved
     * since that file was read, and the values it refused. */
    char*            _path;         /* [0..1] [owned] the .ini this model uses */
    bool             _dirty;        /* a value changed since that file was written */
    bool             _dirty_geometry; /* the window placement or size moved since then */
    bool             _dirty_other;    /* any other key moved since then */
    int              _loaded_x;       /* the placement this model read from its file */
    int              _loaded_y;       /* likewise */
    int              _loaded_w;       /* likewise */
    int              _loaded_h;       /* likewise */
    bool             _loaded_maximized; /* likewise */
    bool             _loaded_known;     /* whether that file carried a placement at all */
    ConfigWarnings   _warnings;     /* [owned] rejected values, one message each */
    SRWLOCK _lock;                  /* [1..1] guards every field above: built by
                                     * config_init() or config_snapshot() */
} Config;

/* --------------------------------------------------------------------------
 * The key table, public so a UI can build a control for every key without
 * knowing the keys in advance. Adding a setting means adding a row to the
 * table in config_keys.c: nothing else has to change.

 * `label`, `tab`, `section` and `sub` are the settings dialog's own layout
 * data: a key with no tab has its home only on the "All settings" page.
 * -------------------------------------------------------------------------- */
typedef enum ConfigKind {
    CFG_BOOL, CFG_INT, CFG_FLOAT, CFG_COLOUR, CFG_ENUM, CFG_BINDING,
    CFG_STRING, CFG_LONG_STRING, CFG_FONT
} ConfigKind;

typedef struct ConfigKey {
    const char*  name;         /* [1..1] [const] the name written to the .ini */
    const char*  label;        /* [1..1] [const] what the settings dialog shows */
    ConfigKind   kind;
    const char*  def;          /* [1..1] [const] documented default, in .ini syntax */
    size_t       offset;       /* address of the field inside Config */
    double       min, max;     /* [valid_if(has_range)] the valid range */
    bool         has_range;
    bool         clamp;        /* out of range -> clamp; otherwise keep old */
    const char*  enums[12];    /* [1..1] [0..enum_count] accepted enum names */
    int          enum_count;   /* entries in use: never more than 12 */
    int          slot;         /* the command a CFG_BINDING key belongs to */
    const char*  tab;          /* [0..1] [const] the settings tab it belongs to, NULL for none */
    const char*  section;      /* [1..1] [const] heading on that tab */
    const char*  sub;          /* [0..1] [const] sub-heading under the section */
} ConfigKey;

void        config_warnings_add(ConfigWarnings* w, const char* key, const char* fmt, ...);
void        config_warnings_clear(ConfigWarnings* w);
void        config_warnings_free(ConfigWarnings* w);   /* clear + release the arrays */
int         config_warnings_count(const ConfigWarnings* w);
const char* config_warnings_at(const ConfigWarnings* w, int index);
void        config_warnings_drop(ConfigWarnings* w, const char* key);  /* the warnings about `key` */

/* The static key table and a lookup by name (case-insensitive). Neither takes
 * the lock: the table never changes. Its size is config_key_count(). */
const ConfigKey* config_key_table(void);
const ConfigKey* config_find_key(const char* name);

/* Canonical .ini text of `key`'s value in `cfg`. Heap string; the caller frees. */
char* config_value_text(const Config* cfg, const ConfigKey* key);

/* Validate `text` for `key` and store it in `cfg`. A rejected value leaves the
 * model alone and appends the reason to `warnings` (may be NULL). `*changed`
 * reports whether the model moved; it may be NULL. `derive` runs the derived
 * rules (bar height, background alias) afterwards. */
bool config_value_set(Config* cfg, const ConfigKey* key, const char* text,
                      ConfigWarnings* warnings, bool* changed, bool derive);

/* Derived rules over a whole model: what a single key cannot decide on its own.
 * Returns true when one of them moved a value. */
bool config_normalize(Config* cfg);

/* The title-bar text `window-title` produces for `path`: the basename, the whole
 * path, or the app name. A NULL/empty path is no item on screen: the basename
 * and full-path modes then show the message the empty display area carries. Heap
 * string; the caller frees. */
char* config_window_title(const Config* cfg, const char* path);

/* How many keys the table holds. */
int config_key_count(void);

/* window-x, window-y and window-maximized describe one remembered placement:
 * they are written as a group and mean nothing without it. */
bool config_is_placement_key(const ConfigKey* key);
/* true for the keys that describe where the window sits and how big it is: the
 * placement keys plus window-width/window-height. */
bool config_is_window_geometry_key(const ConfigKey* key);

/* --------------------------------------------------------------------------
 * Staging: a settings dialog works on a copy of the config and commits it when
 * the user applies it. A staged copy owns its heap strings, so it has to be
 * released with config_snapshot_free().
 * -------------------------------------------------------------------------- */
/* Copy the live config into `out`. false when an allocation failed. */
bool config_snapshot(Config* cfg, Config* out); // [lock]
void config_snapshot_free(Config* stage);

/* Set one key of a staged copy. The live config is not touched. */
bool config_stage_set(Config* stage, const char* key, const char* text,
                      ConfigWarnings* warnings);

/* Commit a staged copy: every key of `stage` goes into the live config. Returns
 * true when at least one value changed. */
bool config_apply(Config* cfg, const Config* stage); // [lock]

/* `[lock]` on an entry point: it takes the config's own lock, so it is safe
 * to call from any thread. Reading through the pointer `app_config()` returns
 * takes no lock: a thread doing so holds a config read lock while it does,
 * since a setter can replace a heap string at any moment. An entry point
 * without the mark touches only the static key table.

 * The lock is an SRW lock: `config_rlock()`/`config_runlock()` take it in
 * shared mode (readers may overlap), `config_wlock()`/`config_wunlock()` take
 * it exclusively. Neither mode can be acquired recursively: a locked entry
 * point calls the `*_locked` helpers, never another entry point. */
#define config_rlock(cfg) AcquireSRWLockShared(&(cfg)->_lock)
#define config_runlock(cfg) ReleaseSRWLockShared(&(cfg)->_lock)
#define config_wlock(cfg) AcquireSRWLockExclusive(&(cfg)->_lock)
#define config_wunlock(cfg) ReleaseSRWLockExclusive(&(cfg)->_lock)

/* Set up the model in the storage the caller provides: the lock, the warnings
 * and the documented defaults. */
void config_init(Config* cfg);
/* Release the model's heap strings, warnings and lock. Teardown: no lock, the
 * config is not used afterwards. */
void config_fini(Config* cfg);

/* Restore the built-in defaults (clears warnings and the dirty flag). */
#ifndef WITHOUT_TESTS
void test_config_reset(Config* cfg); // [lock]
#endif // !WITHOUT_TESTS

/* The .ini sits next to the exe, named after it. A path supplied here overrides
 * that; NULL restores the exe-derived default. Neither call touches the model,
 * so neither takes the lock. */
const char* config_path(Config* cfg);
#ifndef WITHOUT_TESTS
void        test_config_set_path(Config* cfg, const char* path);
#endif // !WITHOUT_TESTS

/* true when a file was read; a missing file is not an error - defaults stay in
 * effect. */
bool config_load(Config* cfg); // [lock]
bool config_load_file(Config* cfg, const char* path); // [lock]

/* true when a file was written, false when nothing changed. */
bool config_save(Config* cfg); // [lock]
/* The session-end write: nothing happens when only the window's placement or
 * size changed since the file was read; otherwise the geometry written is the
 * one read from the file. true when a file was written. */
bool config_save_at_session_end(Config* cfg); // [lock]

/* Set a key from text exactly as the .ini parser would: invalid text is rejected
 * (previous value kept) and warned about. true on success. */
bool config_set(Config* cfg, const char* key, const char* value);   // [lock]

/* The zoom rule a media item's view starts with: a video takes its own key, a
 * media whose frames advance the animation key, everything else the image one. */
ZoomMode config_default_zoom(Config* cfg, MediaKind kind, bool animated); // [lock]

/* Which renderer paints an item's media rect: the video key for a video, the
 * animation key for a media whose frames advance, the image key for a still image
 * and for a media whose kind is not known yet. Text has no rect of its own. */
GpuRenderMode config_gpu_rendering(Config* cfg, MediaKind kind, bool animated); // [lock]

/* Canonical .ini text of the current config (heap string, caller frees). */
#ifndef WITHOUT_TESTS
char* test_config_serialize(Config* cfg); // [lock]
#endif // !WITHOUT_TESTS

#ifndef WITHOUT_TESTS
void test_config_clear_warnings(Config* cfg); // [lock]
#endif // !WITHOUT_TESTS

/* Called by window.c on move/resize so the geometry can be remembered (sizes are
 * logical px; disabled by remember-position = false). `x`/`y` are the outer origin
 * of the *restored* window and `maximized` its show state. */
void config_note_window_placement(Config* cfg, int x, int y, bool maximized); // [lock]
void config_note_window_size(Config* cfg, int logical_w, int logical_h);      // [lock]

/* true when a placement has actually been recorded; window-x, window-y and
 * window-maximized are written to the .ini only then. */
bool config_window_placement_known(Config* cfg); // [lock]
bool config_preserve_access_time(Config* cfg);   // [lock]


#ifndef WITHOUT_TESTS
bool test_config_dirty(Config* cfg); // [lock]
/* true when every change since the .ini was read is a window placement/size change */
bool test_config_dirty_window_only(Config* cfg); // [lock]

bool test_config_set_bool(Config* cfg, const char* key, bool value);        // [lock]
bool test_config_set_int(Config* cfg, const char* key, long long value);    // [lock]
bool test_config_set_double(Config* cfg, const char* key, double value);    // [lock]
bool test_config_set_colour(Config* cfg, const char* key, color_bgr value); // [lock]

/* Every media type's pane put aside: the CPU composite paints all of them. */
void test_config_gpu_off(Config* cfg); // [lock]

/* Lookups: canonical text of the current value (heap string, caller frees) and
 * of the documented default. The default text and the key list are static table
 * data: they need no lock. */
char*       test_config_value_text(Config* cfg, const char* key); // [lock]
const char* test_config_default_text(const char* key);
int         test_config_key_count(void);
bool        test_config_key_exists(const char* key);

/* How many triggers a command has, and the index-th one of them. Reading these
 * through the accessors is safe on any thread; indexing c->bindings directly
 * needs the lock. */
int test_config_binding_count(Config* cfg, Command cmd);                 // [lock]
const Binding* test_config_binding(Config* cfg, Command cmd, int index); // [lock]

/* Invalid values, one heap string each: "line 4: zoom-step 'banana' ...". */
int         test_config_warning_count(Config* cfg); // [lock]
const char* test_config_warning(Config* cfg, int index); // [lock]
#endif // !WITHOUT_TESTS
#endif
