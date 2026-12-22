#include "../definc.h"

#include "d3d11.h"

#include <stdlib.h>
#include <string.h>

#include "../util.h"

/* --------------------------------------------------------------------------
   The Direct3D binding singleton: d3d11_require() LoadLibrarys the system module
   and resolves the entry points the media pane needs.
   -------------------------------------------------------------------------- */

static LibD3D11  g_d3d11;        /* the singleton: handle and pointers */
static bool      g_d3d11_bound = false;
static SRWLOCK   g_d3d11_lock = SRWLOCK_INIT;

static void d3d11_unbind(void)
{
    if (g_d3d11.d3d11) gle_warnif(!FreeLibrary(g_d3d11.d3d11));
    memset(&g_d3d11, 0, sizeof g_d3d11);
}

LibD3D11* d3d11_require(void)
{
    AcquireSRWLockExclusive(&g_d3d11_lock);

    if (!g_d3d11_bound) {
        /* Bare name: LoadLibraryW finds it in the system directories. */
        g_d3d11.d3d11 = LoadLibraryW(L"d3d11.dll");

        if (g_d3d11.d3d11) {
            g_d3d11.CreateDeviceAndSwapChain =
                (d3d11_CreateDeviceAndSwapChain)GetProcAddress(g_d3d11.d3d11,
                                                               "D3D11CreateDeviceAndSwapChain");

            if (g_d3d11.CreateDeviceAndSwapChain) {
                g_d3d11_bound = true;
            } else {
                char* why = win_error_text((unsigned long)GetLastError());
                util_set_error("d3d11.dll has no device function (Win32 error %s)", why);
                free(why);
                d3d11_unbind();
            }
        } else {
            char* why = win_error_text((unsigned long)GetLastError());
            util_set_error("Direct3D 11 could not be loaded (Win32 error %s)", why);
            free(why);
            d3d11_unbind();
        }
    }

    LibD3D11* result = g_d3d11_bound ? &g_d3d11 : NULL;
    ReleaseSRWLockExclusive(&g_d3d11_lock);
    return result;
}
