#include "definc.h"

#include "stubs.h"

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <stdlib.h>
#include <string.h>
#include "util.h"
#include "vieworder_explorer.h"

#ifndef WITHOUT_TESTS
static bool   g_selftest = false;
static char*  g_last_open = NULL;        /* [0..1] [owned] the last external-open request   */
static char*  g_last_explorer = NULL;    /* [0..1] [owned] the last "show in Explorer" call */
static char*  g_last_clipboard = NULL;   /* [0..1] [owned] the last reference copied       */
static char*  g_last_restart   = NULL;   /* [0..1] [owned] the last restart request        */
static int    g_restart_count  = 0;
static long   g_audio_samples = 0;
static int    g_audio_peak = 0;
static Buf    g_audio_pcm;    // [owned] every sample the null sink was handed
static char** g_trash_paths   = NULL;    /* [1..1] [owned] [0..g_trash_count] [owned]
                                         every path move_to_trash was asked for */
static size_t g_trash_count   = 0;
static size_t g_trash_space   = 0;      /* slots allocated for that array    */
static char*  g_last_confirm  = NULL;    /* [0..1] [owned] title and text of the last popup */
static int    g_confirm_count = 0;
static bool   g_confirm_answer = false; /* what the test answers the popup with */
#endif // !WITHOUT_TESTS

/* ShellExecuteW takes UTF-16, so every open goes through here. */
static void shell_open(const char* path)
{
    wchar_t* w = wide_from_utf8(path);
    if (!w) return;
    gle_warnif((INT_PTR)ShellExecuteW(NULL, L"open", w, NULL, NULL, 0) <= 32);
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
    if (!file)
        return;

    /* The shell calls need an apartment-threaded COM context on this thread.
       S_OK means the apartment was opened here and has to be closed again;
       S_FALSE means it was already there. */
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (hr != S_OK && hr != S_FALSE)
        return;

    wchar_t* wpath = wide_from_utf8(file);
    PIDLIST_ABSOLUTE pidl = wpath ? ILCreateFromPathW(wpath) : NULL;
    free(wpath);

    if (pidl) {
        // Passing the item's full PIDL makes the shell open its
        // containing folder (reusing the existing Explorer) and
        // select the item in it.
        SHOpenFolderAndSelectItems(pidl, 0, NULL, 0);
        ILFree(pidl);
    }

    if (hr == S_OK) CoUninitialize();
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
        char* why = win_error_text(GetLastError());
        util_set_error("could not open the clipboard (error %s)", why);
        free(why);
        return;
    }

    size_t  bytes = (wcslen(wide) + 1) * sizeof(wchar_t);
    HGLOBAL hmem  = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!hmem) {
        gle_warnif(!CloseClipboard());
        free(wide);
        util_set_error("out of memory for the clipboard text");
        return;
    }

    void* block = GlobalLock(hmem);
    if (block) memcpy(block, wide, bytes);
    gle_warnif(!GlobalUnlock(hmem));
    free(wide);

    /* SetClipboardData takes ownership of the block; it is freed only when
       the write failed. */
    if (!block || !SetClipboardData(CF_UNICODETEXT, hmem)) {
        GlobalFree(hmem);
        gle_warnif(!CloseClipboard());
        char* why = win_error_text(GetLastError());
        util_set_error("could not write to the clipboard (error %s)", why);
        free(why);
        return;
    }

    gle_warnif(!CloseClipboard());
}

/* The modal yes/no popup. The answer is what the popup returns: IDYES is yes. */
bool confirm_yes_no(HWND owner, const char* title, const char* text)
{
#ifndef WITHOUT_TESTS
    if (g_selftest) {
        free(g_last_confirm);
        g_last_confirm = heap_format("%s: %s", title ? title : "", text ? text : "");
        ++g_confirm_count;
        return g_confirm_answer;
    }
#endif // !WITHOUT_TESTS

    wchar_t* wtitle = wide_from_utf8(title ? title : "");
    wchar_t* wtext  = wide_from_utf8(text ? text : "");
    int answer = MessageBoxW(owner, wtext ? wtext : L"", wtitle ? wtitle : L"",
                             MB_YESNO | MB_ICONQUESTION);
    free(wtitle);
    free(wtext);
    return answer == IDYES;
}

/* The shell's Recycle Bin: FO_DELETE with FOF_ALLOWUNDO hands the file to it,
   so it can be restored from there. pFrom wants a double-null terminated path. */
bool move_to_trash(const char* path)
{
    if (!path || !path[0]) return false;

#ifndef WITHOUT_TESTS
    if (g_selftest) {
        if (g_trash_count == g_trash_space) {
            size_t space = g_trash_space ? g_trash_space * 2 : 8;
            char** paths = (char**)realloc(g_trash_paths, space * sizeof(char*));
            if (!paths) return false;
            g_trash_paths = paths;
            g_trash_space = space;
        }
        g_trash_paths[g_trash_count++] = heap_strdup(path);
        return true;
    }
#endif // !WITHOUT_TESTS

    wchar_t* wide = wide_from_utf8(path);
    if (!wide) {
        util_set_error("the file name \"%s\" is not valid UTF-8", path);
        return false;
    }

    size_t chars = wcslen(wide) + 2;
    wchar_t* from = (wchar_t*)heap_alloc_zero(chars * sizeof(wchar_t));
    if (!from) { free(wide); return false; }
    memcpy(from, wide, (wcslen(wide) + 1) * sizeof(wchar_t));

    SHFILEOPSTRUCTW op;
    memset(&op, 0, sizeof(op));
    op.wFunc  = FO_DELETE;
    op.pFrom  = from;
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;

    int code = SHFileOperationW(&op);
    bool ok  = code == 0;
    if (!ok) util_set_error("could not move \"%s\" to the Recycle Bin (error %d)",
                            path, code);

    free(from);
    free(wide);
    return ok;
}

/* Re-register the process so the OS starts it again when the session ends; the
   command line names the seed file the view-order is restored from. A crash or
   hang does not trigger the restart. */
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
    for (size_t i = 0; i < g_trash_count; ++i) free(g_trash_paths[i]);
    free(g_trash_paths);
    free(g_last_confirm);
    g_last_open     = NULL;
    g_last_explorer = NULL;
    g_last_clipboard = NULL;
    g_last_restart  = NULL;
    g_trash_paths   = NULL;
    g_trash_count   = 0;
    g_trash_space   = 0;
    g_last_confirm  = NULL;
    g_confirm_count = 0;
    g_confirm_answer = false;
    g_restart_count = 0;
    g_audio_samples = 0;
    g_audio_peak    = 0;
    buf_free(&g_audio_pcm);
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
    buf_append(&g_audio_pcm, pcm, (size_t)sample_count * sizeof(short));
    g_audio_samples += sample_count;
}

const char* test_last_open(void)     { return g_last_open; }
const char* test_last_explorer(void) { return g_last_explorer; }
const char* test_last_clipboard(void){ return g_last_clipboard; }
const char* test_last_restart_command(void) { return g_last_restart; }
int         test_restart_count(void)        { return g_restart_count; }

/* The yes/no popup and the Recycle Bin: how often they were asked, what they
   were asked about, and in which order paths were moved. */
void test_stubs_set_confirm_answer(bool answer) { g_confirm_answer = answer; }
int  test_confirm_count(void)                   { return g_confirm_count; }
const char* test_last_confirm_text(void)        { return g_last_confirm; }
size_t test_trash_count(void)                   { return g_trash_count; }
const char* test_trash_path(size_t index)       { return index < g_trash_count ? g_trash_paths[index] : NULL; }

long        test_audio_sample_count(void) { return g_audio_samples; }
int         test_audio_peak(void)    { return g_audio_peak; }

/* The sample the null sink recorded at position `index` (0 for the first one
   ever submitted); 0 outside the recording. */
short       test_audio_sample_at(long index)
{
    if (index < 0 || (size_t)index * sizeof(short) >= g_audio_pcm.len) return 0;
    return ((const short*)g_audio_pcm.data)[index];
}
#endif // !WITHOUT_TESTS
