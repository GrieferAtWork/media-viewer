#ifndef APP_APPLICATION_H
#define APP_APPLICATION_H

#include "definc.h"

#include <stdbool.h>
#include <windows.h>
#include "config.h"
#include "util.h"   /* Buf */

#ifndef APP_SETTINGS_WINDOW_FWD
#define APP_SETTINGS_WINDOW_FWD
typedef struct SettingsWindow SettingsWindow;   /* opaque: defined by ui_settings.c */
#endif /* APP_SETTINGS_WINDOW_FWD */

#ifndef APP_ABOUT_WINDOW_FWD
#define APP_ABOUT_WINDOW_FWD
typedef struct AboutWindow AboutWindow;         /* opaque: defined by ui_about.c */
#endif /* APP_ABOUT_WINDOW_FWD */

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;                   /* opaque: defined by window.c */
#endif /* APP_WINDOW_FWD */

#ifndef APP_LOADERTHREAD_WORKER_FWD
#define APP_LOADERTHREAD_WORKER_FWD
typedef struct LoaderWorker LoaderWorker;       /* opaque: defined by loaderthread_priv.h */
#endif /* APP_LOADERTHREAD_WORKER_FWD */

#ifndef APP_MOCK_WINDOWS_FWD
#define APP_MOCK_WINDOWS_FWD
typedef struct MockWindows MockWindows;         /* opaque: defined by mock_windows.c */
#endif /* APP_MOCK_WINDOWS_FWD */

/* --------------------------------------------------------------------------
 * application.c - the object a process runs everything through. It owns the
 * app-level singletons: the settings model, and the settings and About dialogs
 * it currently has open. Objects are built from it: the window, its pipeline,
 * the loaders. doc/config.md.
 * -------------------------------------------------------------------------- */

typedef struct Application {
    Config _config;      /* [1..1] the settings of this run, set up by app_init */
    HWND   _settings;    /* [0..1] this app's settings dialog: NULL while it is closed */
    HWND   _about;       /* [0..1] this app's About window: NULL while it is closed */

    SRWLOCK        _worker_lock;   /* guards the list of this app's live loader workers */
    LoaderWorker*  _workers;       /* [0..1] [lock(_worker_lock)] the loader workers of this
                                    * app that are still attached to a loader */

#ifndef WITHOUT_TESTS
    /* Fake windows (mock_windows.c): set by the harness, never by a GUI run.
     * While it is on, every app_* window call whose handle the table knows goes
     * to the mock table instead of user32. */
    bool        fake_windows;     /* this app's windows are stand-ins, not system ones */
    MockWindows* mock;            /* [0..1] [owned] [valid_if(fake_windows)] the fake windows
                                   * this app created: NULL until the first one */

    /* Recorded side effects (stubs.c): in self-test mode the real action is
     * replaced by a note here. */
    char*   last_open;        /* [0..1] [owned] last external-open request */
    char*   last_explorer;    /* [0..1] [owned] last "show in Explorer" call */
    char*   last_clipboard;   /* [0..1] [owned] last reference copied */
    char*   last_restart;     /* [0..1] [owned] command line the last register_restart used */
    int     restart_count;    /* register_restart calls the stub recorded */
    int     unregister_count; /* unregister_restart calls it recorded */
    bool    restart_armed;    /* the last of those calls armed the restart */
    long    audio_samples;    /* samples the null audio sink was handed */
    int     audio_peak;       /* largest absolute value among them */
    Buf     audio_pcm;        /* [owned] every sample the null sink was handed */
    char**  trash_paths;      /* [1..1] [owned] [0..trash_count] [owned]
                               * paths move_to_trash was asked for, in order */
    size_t  trash_count;
    size_t  trash_space;      /* slots allocated for trash_paths */
    char*   last_confirm;     /* [0..1] [owned] "title: text" of the last popup */
    int     confirm_count;
    bool    confirm_answer;   /* what the test answers the popup with */
    bool    decode_hold;      /* decodes created while set start held at their first unit of work */
    int     pane_waits;       /* panes put aside while a decode still held their device */
    bool    gpu_test_enabled; /* this app may build a media pane: set by the tests that draw through it */
    char*   session_file;     /* [0..1] [owned] where this app's session end writes its
                               * session: this app's own file instead of the process temp one */
    unsigned long long tick_count;  /* the clock app_GetTickCount64() answers with: the
                                     * tick a self-test run set, 0 before the first one */
    unsigned int refresh_rate_hz;  /* [0..1] the monitor refresh rate, in Hz, the app is
                                    * told to run at: 0 leaves it to DWM. Set by the
                                    * self-test only. */

    /* Pixel buffers this app's Images hold. Both counters move atomically, so a
     * decoder thread and the UI thread each read a consistent number. */
    long long image_live_buffers;
    size_t    image_live_bytes;
#endif // !WITHOUT_TESTS
} Application;

/* Set up the app-level objects in the storage the caller provides. */
void app_init(Application* app);
/* Release everything app_init() set up. */
void app_fini(Application* app);

/* The settings of this app. */
#define app_config(app) (&(app)->_config)

/* true when this app's windows are the self-test's stand-ins rather than system
 * ones: behaviour that needs a real window is then left out. doc/win-wrappers.md. */
#ifndef WITHOUT_TESTS
#define app_fake_windows(app) (app)->fake_windows
#else
#define app_fake_windows(app) false
#endif

#ifndef WITHOUT_TESTS
/* The session file a session end of this app writes: the path set here, or the
 * process temp file when nothing was set. Setting it replaces the previous one;
 * NULL clears it. */
void        test_app_set_session_file(Application* app, const char* path);
const char* test_app_session_file(Application* app);

/* The refresh rate, in Hz, the app's screen-paced timers run at: 0 leaves it to
 * DWM. A self-test sets it where no monitor stands behind the window. */
void test_app_set_refresh_rate(Application* app, unsigned int hz);

/* The clock a self-test run reads: app_GetTickCount64() answers with this instead of
 * the system's tick. Setting it fixes the reading; advancing it moves it forward by
 * `ms` and returns the new value. */
void test_app_set_tick_count(Application* app, unsigned long long tick);
unsigned long long test_app_advance_tick(Application* app, unsigned long long ms);
#endif // !WITHOUT_TESTS

/* The handle of the settings dialog / About window this app has open: NULL while
 * it is closed. A handle whose window is gone is forgotten on the spot. */
HWND app_settings_window(Application* app);
HWND app_about_window(Application* app);

/* Open the settings dialog of this app, owned by `parent` (NULL: the dialog
 * stands on its own), and close it. Opening again returns the dialog that is
 * already there; closing does nothing when there is none. NULL when opening
 * failed; util_last_error() then holds the reason. */
SettingsWindow* app_settings_open(Application* app, HWND parent);
void            app_settings_close(Application* app);

/* Open the About window of this app with `owner` as its owner window, and close
 * it. Same rules as the settings dialog. */
AboutWindow* app_about_open(Application* app, Window* owner);
void         app_about_close(Application* app);

#endif
