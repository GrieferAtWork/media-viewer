#ifndef APP_CONFIG_H
#define APP_CONFIG_H

#include "definc.h"
//

#include <stddef.h>
#include <stdbool.h>
#include <windows.h>
#include "input.h"     /* Command enum and Binding: the bindings live in the config */

/* A command can be triggered by several keys and mouse gestures. The cap is a
   fixed size because the command list is compile-time fixed. */
#define MAX_BINDINGS_PER_COMMAND 8

/* --------------------------------------------------------------------------
   config.c - the single configuration model: defaults, .ini parsing, typed
   setters with validation, and write-on-change-only saving.

   Every tunable the app has is a *key* in one table. The
   table carries the documented default: defaults, parsing, serialisation and the
   settings dialog all read it.

   Rule: no UI module hard-codes a colour, size or font. It reads config().
   A setter takes effect on the next ui_invalidate(); the window is not
   recreated.
   -------------------------------------------------------------------------- */

typedef enum ZoomMode {
    ZOOM_FIT = 0,
    ZOOM_FILL = 1,
    ZOOM_HUNDRED = 2,
    /* Fit, but never below 1/1: the whole media is visible and a media
       smaller than the media area is not upscaled. Reachable only through
       the default-zoom .ini key; the zoom cycle never steps into it. */
    ZOOM_AUTO_FIT = 3,
    /* Zoom from the wheel or +/-. A stored rational, not derived from the
       media area. Not a .ini value. */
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

/* Control-bar visibility modes: parsed and stored here, applied by the bar. */
typedef enum BarVisibility {
    BAR_NEVER = 0,
    BAR_VIDEO_ANIMATION = 1,   /* default: bar for video / animation media */
    BAR_ALWAYS = 2
} BarVisibility;

/* The one shared model. Its heap strings are owned by it and replaced by the
   setters; every field is read or written while the config lock is held, except
   by the UI thread, which is the only writer. */
typedef struct Config {
    /* Colours (RGB). */
    unsigned char display_bg[3];      /* everything that is not media or UI */
    unsigned char bar_bg[3];          /* control-bar band                   */
    unsigned char text_fg[3];         /* status / error text                */
    unsigned char media_bg[3];        /* solid "media background" colour    */
    MediaBgMode media_bg_mode;      /* checkerboard (default) or solid    */
    bool media_bg_alias;              /* true: media_bg tracks display_bg   */
    int checker_tile;                 /* [1..10000] logical px per checkerboard tile */

    /* Geometry and fonts, in logical (96 dpi) pixels. */
    int logical_w;                    /* default client width               */
    int logical_h;                    /* default client height              */
    int bar_height;                   /* never smaller than button_h + 2*pad */
    int bar_pad;
    int button_w;
    int button_h;
    int font_size;                    /* status / text-view font            */
    int ui_font_size;                 /* context-menu text font             */
    char* font_name;                  /* [0..1] [owned] heap string, never fixed size */
    char* ui_font_name;               /* [0..1] [owned] heap string                   */

    /* Behaviour. */
    bool fullscreen_hides_bar;
    BarVisibility bar_visibility;   /* never / video+animation / always     */
    ZoomMode default_zoom;
    double zoom_step;                 /* [0.01..10] fraction of the zoom per +/- */
    bool autoplay;
    char* view_order_pattern;         /* [0..1] [owned] heap string; ';' separated wildcards */
    SplitLayout split_layout;
    char* split_text_pattern;         /* [0..1] [owned] heap string; wildcards a neighbour
                                         must match to be the description side of a unit */
    double split_separator;           /* [0.0..1.0]: 0.0 = left/top, 1.0 = right/bottom */
    bool watch_changes;
    bool remember_position;           /* remembers position *and* size        */
    bool window_position_known;       /* false: window-x/window-y are placeholders */
    int window_x;                   /* [valid_if(window_position_known)] outer window origin */
    int window_y;                   /* [valid_if(window_position_known)] ... */
    ScaleMethod upscale_image;
    ScaleMethod downscale_image;
    ScaleMethod upscale_animation;
    ScaleMethod downscale_animation;
    ScaleMethod upscale_video;
    ScaleMethod downscale_video;
    bool loop_vieworder;
    bool loop_videos;
    bool loop_animations;
    bool pan_beyond_edges;          /* the media may be dragged out of the area   */
    bool pan_invert;                /* pan commands move the media the other way  */
    bool preload_prev;
    bool preload_next;
    bool stream_animations;
    bool reopen_after_restart;        /* re-launch after the OS ends the session */
    int  loader_worker_timeout_ms;    /* [1..3600000] how long a parked loader worker
                                         waits for the next claim before it ends */
    bool touchpad_enabled;            /* two-finger pad gestures are handled    */
    double touchpad_scale_x;          /* screen px a full left-to-right pad sweep pans */
    double touchpad_scale_y;          /* screen px a full top-to-bottom pad sweep pans  */

    /* Bindings: every command carries the list of triggers that run it. The
       row is a fixed cap; only the first binding_count[cmd] entries of it are in
       use, so a trigger lives in bindings[cmd][0..binding_count[cmd]-1]. */
    Binding bindings[CMD_COUNT][MAX_BINDINGS_PER_COMMAND];
    int     binding_count[CMD_COUNT];                        /* [0..MAX_BINDINGS_PER_COMMAND] */
} Config;

/* Locking. `[lock]` on an entry point means it takes the config lock itself and
   may therefore be called from any thread. config_lock()/config_unlock() exist
   for the threads that only *read* the config (image loader, media view-order
   loader): they must hold it briefly around config() reads, since a setter can
   change the struct - and free/replace its heap strings - at any moment. The
   UI/main thread needs no lock: it is the only writer. An entry point without
   `[lock]` either touches only the static key table or expects the caller to
   hold the lock. */
void config_lock(void);
void config_unlock(void);

/* Pointer to the shared config; takes no lock of its own. Reading it without the
   lock is only safe on the UI/main thread (see above). Any string copied from it
   must be copied while the lock is held. */
const Config* config(void);

/* Restore the built-in defaults (clears warnings, clears the dirty flag). */
void config_reset(void);                       // [lock]

/* The .ini lives next to the executable unless a path is supplied. Neither call
   touches the config model, so neither takes the lock. */
const char* config_path(void);
void        config_set_path(const char* path);

/* Load from config_path(). true when a file was read, false when it was absent.
   A missing file is not an error: defaults simply stay in effect. */
bool config_load(void);                       // [lock]
bool config_load_file(const char* path);      // [lock]

/* Write the .ini. true when a file was written, false when nothing changed. */
bool config_save(void);                       // [lock]

/* Set a key from text, exactly as the .ini parser would. Invalid text is
   rejected (previous value kept) and a warning is recorded. true on success.
   Unknown keys are ignored (also warned about). */
bool config_set(const char* key, const char* value);   // [lock]
bool config_set_int(const char* key, long long value); // [lock]

/* Canonical .ini text of the current config (heap string, caller frees). */
char* config_serialize(void); // [lock]

void config_clear_warnings(void); // [lock]

/* Called by window.c when the window moves or is resized, so the geometry can
   be remembered. Sizes are logical (96 dpi) pixels. Remembering is disabled
   by remember-position = false. */
void config_note_window_position(int x, int y);             // [lock]
void config_note_window_size(int logical_w, int logical_h); // [lock]

/* true when an outer origin has actually been recorded (window-x/window-y are
   only written to the .ini in that case), false when they are placeholders. */
bool config_window_position_known(void);       // [lock]

/* Releases the model's heap strings and its warnings. Teardown: nothing else
   uses the config afterwards, so no lock is taken. */
void config_shutdown(void);


#ifndef WITHOUT_TESTS
bool test_config_dirty(void); // [lock]

bool test_config_set_bool(const char* key, bool value);            // [lock]
bool test_config_set_double(const char* key, double value);        // [lock]
bool test_config_set_colour(const char* key, int r, int g, int b); // [lock]

/* Lookups: canonical text of the current value (heap string, caller frees) and
   of the documented default. The default text and the key list are static table
   data: they need no lock. */
char*       test_config_value_text(const char* key); // [lock]
const char* test_config_default_text(const char* key);
int         test_config_key_count(void);
bool        test_config_key_exists(const char* key);

/* How many triggers a command has, and the index-th one of them. Reading these
   through the accessors is safe on any thread; indexing c->bindings directly
   needs the lock. */
int test_config_binding_count(Command cmd);                  // [lock]
const Binding* test_config_binding(Command cmd, int index);  // [lock]

/* Invalid values, one heap string each: "line 4: zoom-step 'banana' ...". */
int         test_config_warning_count(void); // [lock]
const char* test_config_warning(int index);  // [lock]
#endif // !WITHOUT_TESTS
#endif
