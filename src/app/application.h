#ifndef APP_APPLICATION_H
#define APP_APPLICATION_H

#include "definc.h"

#include <stdbool.h>
#include "config.h"

/* --------------------------------------------------------------------------
   application.c - the object a process runs everything through. It owns the
   app-level singletons; today that is the settings model alone. Objects are
   built from it: the window, its pipeline, the loaders. doc/config.md.
   -------------------------------------------------------------------------- */

typedef struct Application {
    Config _config;      /* [1..1] the settings of this run, set up by app_init */
} Application;

/* Set up the app-level objects in the storage the caller provides. */
void app_init(Application* app);
/* Release everything app_init() set up. */
void app_fini(Application* app);

/* The settings of this app. */
Config* app_config(Application* app);

#endif
