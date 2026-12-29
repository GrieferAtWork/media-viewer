/*
 * dwmapi.h - the composition-timing function reached through LoadLibrary/
 * GetProcAddress. Nothing links against dwmapi.lib: the entry point is a function
 * pointer in the LibDwm singleton, which comes up the first time a window needs
 * its screen refresh period. doc/pannav.md. */
#ifndef APP_DYNLIB_DWMAPI_H
#define APP_DYNLIB_DWMAPI_H

#include "../definc.h"

#include <windows.h>
#include <dwmapi.h>   /* DWM_TIMING_INFO only: the function comes from the binding */
#include <stdbool.h>

typedef HRESULT (STDAPICALLTYPE *dwmapi_GetCompositionTimingInfo)(HWND hwnd,
                                                                  DWM_TIMING_INFO* pTimingInfo);

/* Every dwmapi function the app calls. The handle and the pointer are set
 * together by dwm_require(). */
typedef struct LibDwm {
    HMODULE dwmapi;                                // [1..1] [owned] [const] the module
    dwmapi_GetCompositionTimingInfo GetCompositionTimingInfo; // [1..1] [const]
} LibDwm;

/* The singleton, brought up on the first call. NULL when the module cannot be
 * loaded or the symbol is missing; the reason is in the calling thread's
 * last-error slot. Subsequent calls return the same object without loading
 * anything again. */
LibDwm* dwm_require(void);   // [lock]

#endif /* APP_DYNLIB_DWMAPI_H */
