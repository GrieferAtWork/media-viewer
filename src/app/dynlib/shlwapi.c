#include "../definc.h"

#include "shlwapi.h"

#include <stdlib.h>
#include <string.h>

#include "../util.h"

/* --------------------------------------------------------------------------
   The shlwapi binding singleton: shlwapi_require() LoadLibrarys the system
   module and resolves StrCmpLogicalW. ascii_version_cmp() is the same
   comparison written out, used when the binding is unavailable.
   -------------------------------------------------------------------------- */

static LibShlwapi  g_shlwapi;          /* the singleton: handle and pointers */
static bool        g_shlwapi_bound = false;
static SRWLOCK     g_shlwapi_lock;     /* zero-initialised SRWLOCK is initialised */

LibShlwapi* shlwapi_require(void)
{
    AcquireSRWLockExclusive(&g_shlwapi_lock);

    if (!g_shlwapi_bound) {
        /* A bare name: LoadLibraryW finds it in the system directories. */
        g_shlwapi.shlwapi = LoadLibraryW(L"shlwapi.dll");
        if (g_shlwapi.shlwapi) {
            g_shlwapi.StrCmpLogicalW =
                (shlwapi_StrCmpLogicalW)GetProcAddress(g_shlwapi.shlwapi, "StrCmpLogicalW");
            if (g_shlwapi.StrCmpLogicalW) {
                g_shlwapi_bound = true;
            } else {
                char* why = win_error_text(GetLastError());
                util_set_error("shlwapi.dll has no StrCmpLogicalW (Win32 error %s)", why);
                free(why);
                gle_warnif(!FreeLibrary(g_shlwapi.shlwapi));
                memset(&g_shlwapi, 0, sizeof g_shlwapi);
            }
        } else {
            char* why = win_error_text(GetLastError());
            util_set_error("shlwapi.dll could not be loaded (Win32 error %s)", why);
            free(why);
        }
    }

    LibShlwapi* result = g_shlwapi_bound ? &g_shlwapi : NULL;
    ReleaseSRWLockExclusive(&g_shlwapi_lock);
    return result;
}

static bool is_ascii_digit(wchar_t c)
{
    return c >= L'0' && c <= L'9';
}

static wchar_t ascii_tolower(wchar_t c)
{
    return (c >= L'A' && c <= L'Z') ? (wchar_t)(c + (L'a' - L'A')) : c;
}

/* Compare the digit runs starting at *pa and *pb as numbers. Both sides are
   digits on entry. On equality the two cursors are left after the runs. */
static int digit_run_cmp(const wchar_t** pa, const wchar_t** pb)
{
    const wchar_t* a_raw = *pa;
    const wchar_t* b_raw = *pb;

    const wchar_t* a = a_raw;
    const wchar_t* b = b_raw;
    while (*a == L'0') ++a;             /* leading zeros carry no value */
    while (*b == L'0') ++b;

    const wchar_t* a_end = a;
    const wchar_t* b_end = b;
    while (is_ascii_digit(*a_end)) ++a_end;
    while (is_ascii_digit(*b_end)) ++b_end;

    size_t a_len = (size_t)(a_end - a);
    size_t b_len = (size_t)(b_end - b);
    if (a_len != b_len) return a_len < b_len ? -1 : 1;   /* more digits = bigger */
    for (size_t i = 0; i < a_len; ++i)
        if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;

    /* Same value: the run written with more leading zeros comes first. */
    size_t a_raw_len = (size_t)(a_end - a_raw);
    size_t b_raw_len = (size_t)(b_end - b_raw);
    if (a_raw_len != b_raw_len) return a_raw_len < b_raw_len ? 1 : -1;

    *pa = a_end;
    *pb = b_end;
    return 0;
}

int ascii_version_cmp(const wchar_t* a, const wchar_t* b)
{
    app_assert(a != NULL);
    app_assert(b != NULL);

    while (*a && *b) {
        if (is_ascii_digit(*a) && is_ascii_digit(*b)) {
            int by_number = digit_run_cmp(&a, &b);
            if (by_number) return by_number;
            continue;
        }
        wchar_t ca = ascii_tolower(*a);
        wchar_t cb = ascii_tolower(*b);
        if (ca != cb) return ca < cb ? -1 : 1;
        ++a;
        ++b;
    }

    /* Equal so far: the shorter name comes first; both ending at once is a tie. */
    if (*a) return 1;
    if (*b) return -1;
    return 0;
}
