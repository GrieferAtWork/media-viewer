#include "../definc.h"

#include "hid.h"

#include <stdlib.h>
#include <string.h>

#include "../util.h"

/* --------------------------------------------------------------------------
   The hid.dll binding singleton: hid_require() LoadLibrarys the system module
   and resolves the five HidP entry points the pad parser uses.
   -------------------------------------------------------------------------- */

static LibHid  g_hid;            /* the singleton: handle and pointers */
static bool    g_hid_bound = false;
static SRWLOCK g_hid_lock;       /* zero-initialised SRWLOCK is initialised */

static void hid_unbind(void)
{
    gle_warnif(!FreeLibrary(g_hid.hid));
    memset(&g_hid, 0, sizeof g_hid);
}

LibHid* hid_require(void)
{
    AcquireSRWLockExclusive(&g_hid_lock);

    if (!g_hid_bound) {
        /* A bare name: LoadLibraryW finds it in the system directories. */
        g_hid.hid = LoadLibraryW(L"hid.dll");
        if (g_hid.hid) {
            g_hid.HidP_GetCaps       = (hid_HidP_GetCaps)      GetProcAddress(g_hid.hid, "HidP_GetCaps");
            g_hid.HidP_GetValueCaps  = (hid_HidP_GetValueCaps) GetProcAddress(g_hid.hid, "HidP_GetValueCaps");
            g_hid.HidP_GetButtonCaps = (hid_HidP_GetButtonCaps)GetProcAddress(g_hid.hid, "HidP_GetButtonCaps");
            g_hid.HidP_GetUsageValue = (hid_HidP_GetUsageValue)GetProcAddress(g_hid.hid, "HidP_GetUsageValue");
            g_hid.HidP_GetUsages     = (hid_HidP_GetUsages)    GetProcAddress(g_hid.hid, "HidP_GetUsages");

            if (g_hid.HidP_GetCaps && g_hid.HidP_GetValueCaps && g_hid.HidP_GetButtonCaps &&
                g_hid.HidP_GetUsageValue && g_hid.HidP_GetUsages) {
                g_hid_bound = true;
            } else {
                char* why = win_error_text(GetLastError());
                util_set_error("hid.dll has no HID parsing functions (Win32 error %s)", why);
                free(why);
                hid_unbind();
            }
        } else {
            char* why = win_error_text(GetLastError());
            util_set_error("hid.dll could not be loaded (Win32 error %s)", why);
            free(why);
        }
    }

    LibHid* result = g_hid_bound ? &g_hid : NULL;
    ReleaseSRWLockExclusive(&g_hid_lock);
    return result;
}
