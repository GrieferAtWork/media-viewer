#ifndef APP_APPLICATION_H
#define APP_APPLICATION_H

#include "definc.h"

#include <stdbool.h>
#include <windows.h>
#include "config.h"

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

/* --------------------------------------------------------------------------
   application.c - the object a process runs everything through. It owns the
   app-level singletons: the settings model, and the settings and About dialogs
   it currently has open. Objects are built from it: the window, its pipeline,
   the loaders. doc/config.md.
   -------------------------------------------------------------------------- */

typedef struct Application {
    Config _config;      /* [1..1] the settings of this run, set up by app_init */
    HWND   _settings;    /* [0..1] this app's settings dialog: NULL while it is closed */
    HWND   _about;       /* [0..1] this app's About window: NULL while it is closed */
} Application;

/* Set up the app-level objects in the storage the caller provides. */
void app_init(Application* app);
/* Release everything app_init() set up. */
void app_fini(Application* app);

/* The settings of this app. */
Config* app_config(Application* app);

/* The handle of the settings dialog / About window this app has open: NULL while
   it is closed. A handle whose window is gone is forgotten on the spot. */
HWND app_settings_window(Application* app);
HWND app_about_window(Application* app);

/* Open the settings dialog of this app, owned by `parent` (NULL: the dialog
   stands on its own), and close it. Opening again returns the dialog that is
   already there; closing does nothing when there is none. NULL when opening
   failed; util_last_error() then holds the reason. */
SettingsWindow* app_settings_open(Application* app, HWND parent);
void            app_settings_close(Application* app);

/* Open the About window of this app with `owner` as its owner window, and close
   it. Same rules as the settings dialog. */
AboutWindow* app_about_open(Application* app, Window* owner);
void         app_about_close(Application* app);

#endif
