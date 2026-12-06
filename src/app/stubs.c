#include "definc.h"
//

#include "stubs.h"

#include <windows.h>
#include <shellapi.h>
#include <stdlib.h>
#include <string.h>
#include "util.h"
#include "vieworder_explorer.h"

#ifndef WITHOUT_TESTS
static bool   g_selftest = false;
static char*  g_last_open = NULL;
static char*  g_last_explorer = NULL;
static char*  g_last_clipboard = NULL;
static char*  g_last_restart   = NULL;
static int    g_restart_count  = 0;
static long   g_audio_samples = 0;
static int    g_audio_peak = 0;
#endif // !WITHOUT_TESTS

/* ShellExecuteW takes UTF-16, so every open goes through here. */
static void shell_open(const char* path)
{
    wchar_t* w = wide_from_utf8(path);
    if (!w) return;
    ShellExecuteW(NULL, L"open", w, NULL, NULL, 0);
    free(w);
}

void open_externally(const char* path)
{
    if (!path) return;
#ifndef WITHOUT_TESTS
    if (g_selftest) {
        free(g_last_open);
        g_last_open = heap_strdup(path);
        return;
    }
#endif // !WITHOUT_TESTS
    shell_open(path);
}

/* "Show in Explorer": the view the file came from is still open, select the
   file in it and bring it to the front; otherwise open the containing folder
   with the file selected. */
void show_in_explorer(const char* file, HWND origin_window)
{
#ifndef WITHOUT_TESTS
    if (g_selftest) {
        free(g_last_explorer);
        g_last_explorer = heap_strdup(file ? file : "");
        return;
    }
#endif // !WITHOUT_TESTS
    if (origin_window && vo_explorer_select(origin_window, file)) return;
    if (file) {
        wchar_t* args = wide_from_utf8(heap_format("/select \"%s\"", file));
        if (args) {
            ShellExecuteW(NULL, L"open", L"explorer.exe", args, NULL, 0);
            free(args);
        }
    }
}

/* The clipboard holds UTF-16: the text is widened, emptied into a movable
   global block and handed to CF_UNICODETEXT. */
void copy_to_clipboard(const char* text)
{
    if (!text) return;

#ifndef WITHOUT_TESTS
    if (g_selftest) {
        free(g_last_clipboard);
        g_last_clipboard = heap_strdup(text);
        return;
    }
#endif // !WITHOUT_TESTS

    wchar_t* wide = wide_from_utf8(text);
    if (!wide) {
        util_set_error("the clipboard text is not valid UTF-8");
        return;
    }

    if (!OpenClipboard(NULL)) {
        free(wide);
        util_set_error("could not open the clipboard (error %lu)",
                       (unsigned long)GetLastError());
        return;
    }

    size_t  bytes = (wcslen(wide) + 1) * sizeof(wchar_t);
    HGLOBAL hmem  = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!hmem) {
        CloseClipboard();
        free(wide);
        util_set_error("out of memory for the clipboard text");
        return;
    }

    void* block = GlobalLock(hmem);
    if (block) memcpy(block, wide, bytes);
    GlobalUnlock(hmem);
    free(wide);

    /* SetClipboardData takes ownership of the block; it is freed only when
       the write failed. */
    if (!block || !SetClipboardData(CF_UNICODETEXT, hmem)) {
        GlobalFree(hmem);
        CloseClipboard();
        util_set_error("could not write to the clipboard (error %lu)",
                       (unsigned long)GetLastError());
        return;
    }

    CloseClipboard();
}

/* Re-register the process so the OS starts it again when the session ends.
   The command line names the seed file the view-order is restored from; a
   crash or a hang does not trigger the restart. */
bool register_restart(const char* command_line)
{
    if (!command_line) return false;

#ifndef WITHOUT_TESTS
    if (g_selftest) {
        free(g_last_restart);
        g_last_restart = heap_strdup(command_line);
        ++g_restart_count;
        return true;
    }
#endif // !WITHOUT_TESTS

    wchar_t* wide = wide_from_utf8(command_line);
    if (!wide) return false;
    bool ok = RegisterApplicationRestart(wide, RESTART_NO_CRASH | RESTART_NO_HANG) != FALSE;
    free(wide);
    return ok;
}

#ifndef WITHOUT_TESTS
void stubs_shutdown(void)
{
    free(g_last_open);
    free(g_last_explorer);
    free(g_last_clipboard);
    free(g_last_restart);
    g_last_open     = NULL;
    g_last_explorer = NULL;
    g_last_clipboard = NULL;
    g_last_restart  = NULL;
    g_restart_count = 0;
    g_audio_samples = 0;
    g_audio_peak    = 0;
}

bool stubs_active(void) { return g_selftest; }

void stubs_set_selftest(bool on) { g_selftest = on; }

/* Null audio sink: the decode/resample path still runs, nothing is played. */
void test_audio_sink_write(const short* pcm, int sample_count)
{
    if (!pcm || sample_count <= 0) return;
    for (int i = 0; i < sample_count; ++i) {
        int a = pcm[i] < 0 ? -pcm[i] : pcm[i];
        if (a > g_audio_peak) g_audio_peak = a;
    }
    g_audio_samples += sample_count;
}

const char* test_last_open(void)     { return g_last_open; }
const char* test_last_explorer(void) { return g_last_explorer; }
const char* test_last_clipboard(void){ return g_last_clipboard; }
const char* test_last_restart_command(void) { return g_last_restart; }
int         test_restart_count(void)        { return g_restart_count; }

long        test_audio_sample_count(void) { return g_audio_samples; }
int         test_audio_peak(void)    { return g_audio_peak; }
#endif // !WITHOUT_TESTS
