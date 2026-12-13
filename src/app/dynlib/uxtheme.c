#include "../definc.h"

#include "uxtheme.h"

#include <stdlib.h>
#include <string.h>

#include "../util.h"

/* --------------------------------------------------------------------------
   The uxtheme binding singleton: uxtheme_require() LoadLibrarys the system
   module and resolves the three theme functions the control bar needs.
   -------------------------------------------------------------------------- */

static LibUxtheme  g_uxtheme;        /* the singleton: handle and pointers */
static bool        g_uxtheme_bound = false;
static SRWLOCK     g_uxtheme_lock = SRWLOCK_INIT;

static void uxtheme_unbind(void)
{
    gle_warnif(!FreeLibrary(g_uxtheme.uxtheme));
    memset(&g_uxtheme, 0, sizeof g_uxtheme);
}

LibUxtheme* uxtheme_require(void)
{
    AcquireSRWLockExclusive(&g_uxtheme_lock);

    if (!g_uxtheme_bound) {
        /* A bare name: LoadLibraryW finds it in the system directories. */
        g_uxtheme.uxtheme = LoadLibraryW(L"uxtheme.dll");
        if (g_uxtheme.uxtheme) {
            g_uxtheme.OpenThemeData        = (uxtheme_OpenThemeData)      GetProcAddress(g_uxtheme.uxtheme, "OpenThemeData");
            g_uxtheme.DrawThemeBackground  = (uxtheme_DrawThemeBackground)GetProcAddress(g_uxtheme.uxtheme, "DrawThemeBackground");
            g_uxtheme.CloseThemeData       = (uxtheme_CloseThemeData)     GetProcAddress(g_uxtheme.uxtheme, "CloseThemeData");

            if (g_uxtheme.OpenThemeData && g_uxtheme.DrawThemeBackground && g_uxtheme.CloseThemeData) {
                g_uxtheme_bound = true;
            } else {
                char* why = win_error_text(GetLastError());
                util_set_error("uxtheme.dll has no theme functions (Win32 error %s)", why);
                free(why);
                uxtheme_unbind();
            }
        } else {
            char* why = win_error_text(GetLastError());
            util_set_error("uxtheme.dll could not be loaded (Win32 error %s)", why);
            free(why);
        }
    }

    LibUxtheme* result = g_uxtheme_bound ? &g_uxtheme : NULL;
    ReleaseSRWLockExclusive(&g_uxtheme_lock);
    return result;
}
