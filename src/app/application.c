#include "definc.h"

#include "application.h"
#include "config.h"

/* --------------------------------------------------------------------------
   application.c - the app-level object. Its storage belongs to the caller;
   app_init() fills it and app_fini() empties it. Everything that reads settings
   is created from it. doc/config.md.
   -------------------------------------------------------------------------- */

void app_init(Application* app)
{
    app_assert(app != NULL);

    memset(app, 0, sizeof(Application));
    config_init(&app->_config);
}

void app_fini(Application* app)
{
    app_assert(app != NULL);
    config_fini(&app->_config);
}

Config* app_config(Application* app)
{
    app_assert(app != NULL);
    return &app->_config;
}
