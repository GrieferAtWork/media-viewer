/*
 * uxtheme.h - the visual-theme functions reached through LoadLibrary/
 * GetProcAddress. Nothing links against uxtheme.lib: the entry points are
 * function pointers in the LibUxtheme singleton, which comes up the first time
 * a control bar needs its themed button face. doc/icons.md.
 */
#ifndef APP_DYNLIB_UXTHEME_H
#define APP_DYNLIB_UXTHEME_H

#include "../definc.h"

#include <windows.h>
#include <uxtheme.h>   /* HTHEME only: the functions come from the binding */
#include <stdbool.h>

typedef HTHEME  (STDAPICALLTYPE *uxtheme_OpenThemeData)      (HWND hwnd,
                                                              LPCWSTR pszClassList);
typedef HRESULT (STDAPICALLTYPE *uxtheme_DrawThemeBackground)(HTHEME hTheme,
                                                              HDC hdc,
                                                              int iPartId,
                                                              int iStateId,
                                                              LPCRECT pRect,
                                                              LPCRECT pClipRect);
typedef HRESULT (STDAPICALLTYPE *uxtheme_CloseThemeData)     (HTHEME hTheme);

/* Every uxtheme function the app calls. The handle and the pointers are set
 * together by uxtheme_require(). */
typedef struct LibUxtheme {
    HMODULE uxtheme;                 // [1..1] [owned] [const] the module
    uxtheme_OpenThemeData       OpenThemeData;       // [1..1] [const]
    uxtheme_DrawThemeBackground DrawThemeBackground; // [1..1] [const]
    uxtheme_CloseThemeData      CloseThemeData;      // [1..1] [const]
} LibUxtheme;

/* The singleton, brought up on the first call. NULL when the module cannot be
 * loaded or a symbol is missing; the reason is in the calling thread's
 * last-error slot. Subsequent calls return the same object without loading
 * anything again. */
LibUxtheme* uxtheme_require(void);   // [lock]

#endif /* APP_DYNLIB_UXTHEME_H */
