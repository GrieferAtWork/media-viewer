#include "../definc.h"

#include "dwmapi.h"

#include <stdlib.h>
#include <string.h>

#include "../util.h"

/* --------------------------------------------------------------------------
 * The dwmapi binding singleton: dwm_require() LoadLibrarys the system module and
 * resolves the composition-timing function the coasting timer needs.
 * -------------------------------------------------------------------------- */

static LibDwm   g_dwm;            /* the singleton: handle and pointer */
static bool     g_dwm_bound = false;
static SRWLOCK  g_dwm_lock = SRWLOCK_INIT;

static void dwm_unbind(void)
{
    gle_warnif(!FreeLibrary(g_dwm.dwmapi));
    memset(&g_dwm, 0, sizeof g_dwm);
}

LibDwm* dwm_require(void)
{
    AcquireSRWLockExclusive(&g_dwm_lock);

    if (!g_dwm_bound) {
        /* A bare name: LoadLibraryW finds it in the system directories. */
        g_dwm.dwmapi = LoadLibraryW(L"dwmapi.dll");
        if (g_dwm.dwmapi) {
            g_dwm.GetCompositionTimingInfo = (dwmapi_GetCompositionTimingInfo)
                GetProcAddress(g_dwm.dwmapi, "DwmGetCompositionTimingInfo");

            if (g_dwm.GetCompositionTimingInfo) {
                g_dwm_bound = true;
            } else {
                char* why = win_error_text(GetLastError());
                util_set_error("dwmapi.dll has no composition-timing function (Win32 error %s)", why);
                free(why);
                dwm_unbind();
            }
        } else {
            char* why = win_error_text(GetLastError());
            util_set_error("dwmapi.dll could not be loaded (Win32 error %s)", why);
            free(why);
        }
    }

    LibDwm* result = g_dwm_bound ? &g_dwm : NULL;
    ReleaseSRWLockExclusive(&g_dwm_lock);
    return result;
}
