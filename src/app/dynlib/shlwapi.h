/*
 * shlwapi.h - StrCmpLogicalW reached through LoadLibrary/GetProcAddress. Nothing
 * links against shlwapi.lib: the entry point is a function pointer in the
 * LibShlwapi singleton, which comes up the first time a name has to be compared
 * the way Explorer compares them. doc/vieworder.md.
 */
#ifndef APP_DYNLIB_SHLWAPI_H
#define APP_DYNLIB_SHLWAPI_H

#include "../definc.h"

#include <windows.h>
#include <stdbool.h>

typedef int (*shlwapi_StrCmpLogicalW)(PCWSTR a, PCWSTR b);

/* Every shlwapi function the app calls. The handle and the pointer are set
 * together by shlwapi_require(). */
typedef struct LibShlwapi {
    HMODULE  shlwapi;             // [1..1] [owned] [const] the module
    shlwapi_StrCmpLogicalW StrCmpLogicalW; // [1..1] [const]
} LibShlwapi;

/* The singleton, brought up on the first call. NULL when the module cannot be
 * loaded or the symbol is missing; the reason is in the calling thread's
 * last-error slot. Subsequent calls return the same object without loading
 * anything again. */
LibShlwapi* shlwapi_require(void);   // [lock]

/* Explorer's version comparison, written out: runs of ASCII digits read as
 * numbers (a run written with more leading zeros sorts first), every other
 * character compared case-insensitively. Code units above 0x7F are compared as
 * they are - only ASCII is folded. Negative, zero and positive exactly like
 * StrCmpLogicalW, so it stands in for it when the module is unavailable. */
int ascii_version_cmp(const wchar_t* a, const wchar_t* b);

#endif /* APP_DYNLIB_SHLWAPI_H */
