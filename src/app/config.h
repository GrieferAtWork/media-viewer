#ifndef APP_CONFIG_H
#define APP_CONFIG_H

#include "definc.h"
//

#include <stddef.h>
#include <windows.h>
#include "input.h"     /* Command enum: keyboard bindings live in the config */

/* --------------------------------------------------------------------------
   config.c - the single configuration model: defaults, .ini parsing, typed
   setters with validation, and write-on-change-only saving.

   Every tunable the app has is a *key* in one table (config_key_name()). The
   table carries the documented default, so defaults, parsing, serialisation
   and the settings dialog (Phase 17) all come from the same source.

   Rule: no UI module hard-codes a colour, size or font. It reads config().
   A setter takes effect on the next ui_invalidate(); the window is not
   recreated.
   -------------------------------------------------------------------------- */

typedef enum ZoomMode {
    ZOOM_FIT = 0,
    ZOOM_FILL = 1,
    ZOOM_HUNDRED = 2,
    /* Set by zooming in/out or by the wheel: the zoom is a stored rational
       rather than one derived from the media area. Not a .ini value. */
    ZOOM_CUSTOM = 3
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
    SPLIT_DISABLED    = 4
} SplitLayout;

typedef enum ScaleMethod {
    SCALE_NEAREST = 0,
    SCALE_LINEAR  = 1     /* area average when downsampling */
} ScaleMethod;

/* Control-bar visibility modes. The value is parsed and stored here; the bar
   itself applies it once the media model exists (Phase 7). */
typedef enum BarVisibility {
    BAR_NEVER = 0,
    BAR_VIDEO_ANIMATION = 1,   /* default: bar for video / animation media */
    BAR_ALWAYS = 2
} BarVisibility;

typedef struct Config {
    /* Colours (RGB). */
    unsigned char display_bg[3];      /* everything that is not media or UI */
    unsigned char bar_bg[3];          /* control-bar band                   */
    unsigned char text_fg[3];         /* status / error text                */
    unsigned char media_bg[3];        /* solid "media background" colour    */
    int media_bg_mode;                /* checkerboard (default) or solid    */
    int media_bg_alias;               /* 1: media_bg tracks display_bg      */
    int checker_tile;                 /* logical px per checkerboard tile   */

    /* Geometry and fonts, in logical (96 dpi) pixels. */
    int logical_w;                    /* default client width               */
    int logical_h;                    /* default client height              */
    int bar_height;                   /* never smaller than button_h + 2*pad */
    int bar_pad;
    int button_w;
    int button_h;
    int font_size;                    /* status / text-view font            */
    int ui_font_size;                 /* control-bar button font            */
    char* font_name;                  /* heap allocated, never fixed size   */
    char* ui_font_name;

    /* Behaviour. */
    int fullscreen_hides_bar;
    int bar_visibility;             /* never / video+animation / always     */
    int default_zoom;
    double zoom_step;
    int autoplay;
    int enable_images;
    int enable_videos;
    int enable_text;
    int split_layout;
    double split_separator;           /* 0.0 = left/top, 1.0 = right/bottom */
    int watch_changes;
    int remember_position;          /* remembers position *and* size        */
    int window_position_known;      /* 0: window-x/window-y are placeholders */
    int window_x;                   /* outer window origin, valid when known */
    int window_y;
    int upscale_image;
    int downscale_image;
    int upscale_video;
    int downscale_video;
    int loop_vieworder;
    int loop_videos;
    int loop_animations;
    int pan_beyond_edges;
    int preload_prev;
    int preload_next;
    int stream_animations;

    /* VK code bound to each command (0 = unbound). */
    int bindings[CMD_COUNT];
} Config;

/* Locking. Setters take the lock themselves. config_lock()/config_unlock()
   exist for the threads that only *read* the config (image loader, media
   view-order loader): they must hold it briefly around config() reads, since
   a setter can change the struct - and free/replace its heap strings - at
   any moment. The UI/main thread needs no lock: it is the only writer. */
void config_lock(void);
void config_unlock(void);

/* Pointer to the shared config. Reading it without the lock is only safe on
   the UI/main thread (see above). Any string copied from it must be copied
   while the lock is held. */
const Config* config(void);

/* Restore the built-in defaults (clears warnings, clears the dirty flag). */
void config_reset(void);

/* The .ini lives next to the executable unless a path is supplied. */
const char* config_path(void);
void        config_set_path(const char* path);

/* Load from config_path(). Returns 1 if a file was read, 0 if it was absent.
   A missing file is not an error: defaults simply stay in effect. */
int  config_load(void);
int  config_load_file(const char* path);

/* Write the .ini. Returns 1 if a file was written, 0 if nothing changed. */
int  config_save(void);
int  config_dirty(void);
int  config_write_count(void);

/* Set a key from text, exactly as the .ini parser would. Invalid text is
   rejected (previous value kept) and a warning is recorded. Returns 1 on
   success. Unknown keys are ignored (also warned about). */
int  config_set(const char* key, const char* value);
int  config_set_int(const char* key, long long value);
int  config_set_bool(const char* key, int value);
int  config_set_double(const char* key, double value);
int  config_set_colour(const char* key, int r, int g, int b);

/* Lookups: canonical text of the current value and of the documented default. */
const char* config_value_text(const char* key);
const char* config_default_text(const char* key);
int         config_key_count(void);
const char* config_key_name(int index);
int         config_key_exists(const char* key);

/* Canonical .ini text of the current config (owned by config.c). */
const char* config_serialize(void);
unsigned long config_checksum(void);

/* Invalid values, one heap string each: "line 4: zoom-step 'banana' ...". */
int         config_warning_count(void);
const char* config_warning(int index);
void        config_clear_warnings(void);

/* Called by window.c when the window moves or is resized, so the geometry can
   be remembered. Sizes are logical (96 dpi) pixels. Remembering is disabled
   by remember-position = false. */
void config_note_window_position(int x, int y);
void config_note_window_size(int logical_w, int logical_h);

/* 1 when an outer origin has actually been recorded (window-x/window-y are
   only written to the .ini in that case), 0 when they are placeholders. */
int config_window_position_known(void);

void config_shutdown(void);

#endif
