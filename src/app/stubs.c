#include "definc.h"
#include "application_windows.h"

#include "stubs.h"

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <stdlib.h>
#include <string.h>
#include "util.h"
#include "vieworder_explorer.h"
#include "test_context.h"

/* ShellExecuteW takes UTF-16, so every open goes through here. */
static void shell_open(const char* path)
{
    wchar_t* w = wide_from_utf8(path);
    if (!w) return;
    gle_warnif((INT_PTR)ShellExecuteW(NULL, L"open", w, NULL, NULL, 0) <= 32);
    free(w);
}

void open_externally(Application* app, const char* path)
{
    app_assert(app != NULL);
    if (!path) return;
#ifndef WITHOUT_TESTS
    if (stubs_active()) {
        free(app->last_open);
        app->last_open = heap_strdup(path);
        return;
    }
#else // WITHOUT_TESTS
    (void)app;
#endif // !WITHOUT_TESTS
    shell_open(path);
}

/* "Show in Explorer": the view the file came from is still open, select the
   file in it and bring it to the front; otherwise open the containing folder
   with the file selected. */

void show_in_explorer(Application* app, const char* file, HWND origin_window)
{
    app_assert(app != NULL);
#ifndef WITHOUT_TESTS
    if (stubs_active()) {
        free(app->last_explorer);
        app->last_explorer = heap_strdup(file ? file : "");
        return;
    }
#else // WITHOUT_TESTS
    (void)app;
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
void copy_to_clipboard(Application* app, const char* text)
{
    app_assert(app != NULL);
    if (!text) return;

#ifndef WITHOUT_TESTS
    if (stubs_active()) {
        free(app->last_clipboard);
        app->last_clipboard = heap_strdup(text);
        return;
    }
#else // WITHOUT_TESTS
    (void)app;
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
bool confirm_yes_no(Application* app, HWND owner, const char* title, const char* text)
{
    app_assert(app != NULL);
#ifndef WITHOUT_TESTS
    if (stubs_active()) {
        free(app->last_confirm);
        app->last_confirm = heap_format("%s: %s", title ? title : "", text ? text : "");
        ++app->confirm_count;
        return app->confirm_answer;
    }
#else // WITHOUT_TESTS
    (void)app;
#endif // !WITHOUT_TESTS

    wchar_t* wtitle = wide_from_utf8(title ? title : "");
    wchar_t* wtext  = wide_from_utf8(text ? text : "");
    int answer = app_MessageBoxW(app, owner, wtext ? wtext : L"", wtitle ? wtitle : L"",
                             MB_YESNO | MB_ICONQUESTION);
    free(wtitle);
    free(wtext);
    return answer == IDYES;
}

/* The shell's Recycle Bin: FO_DELETE with FOF_ALLOWUNDO hands the file to it,
   so it can be restored from there. pFrom wants a double-null terminated path. */
bool move_to_trash(Application* app, const char* path)
{
    app_assert(app != NULL);
    if (!path || !path[0]) return false;

#ifndef WITHOUT_TESTS
    if (stubs_active()) {
        if (app->trash_count == app->trash_space) {
            size_t space = app->trash_space ? app->trash_space * 2 : 8;
            char** paths = (char**)realloc(app->trash_paths, space * sizeof(char*));
            if (!paths) return false;
            app->trash_paths = paths;
            app->trash_space = space;
        }
        app->trash_paths[app->trash_count++] = heap_strdup(path);
        return true;
    }
#else // WITHOUT_TESTS
    (void)app;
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

/* Ask the OS to start this process again when the session ends: the command
   line names the session file to restore from. A crash or hang does not trigger
   the restart. */
bool register_restart(Application* app, const char* command_line)
{
    app_assert(app != NULL);
    if (!command_line) return false;

#ifndef WITHOUT_TESTS
    if (stubs_active()) {
        free(app->last_restart);
        app->last_restart = heap_strdup(command_line);
        ++app->restart_count;
        app->restart_armed = true;
        return true;
    }
#else // WITHOUT_TESTS
    (void)app;
#endif // !WITHOUT_TESTS

    wchar_t* wide = wide_from_utf8(command_line);
    if (!wide) return false;
    bool ok = RegisterApplicationRestart(wide, RESTART_NO_CRASH | RESTART_NO_HANG) == S_OK;
    free(wide);
    return ok;
}

/* Drop the restart registration made by register_restart. */
bool unregister_restart(Application* app)
{
    app_assert(app != NULL);

#ifndef WITHOUT_TESTS
    if (stubs_active()) {
        ++app->unregister_count;
        app->restart_armed = false;
        return true;
    }
#else // WITHOUT_TESTS
    (void)app;
#endif // !WITHOUT_TESTS

    return UnregisterApplicationRestart() == S_OK;
}

#ifndef WITHOUT_TESTS
/* Null audio sink: the decode/resample path still runs, nothing is played. */
void test_audio_sink_write(const short* pcm, int sample_count)
{
    if (!pcm || sample_count <= 0) return;
    Application* app = test_app();
    for (int i = 0; i < sample_count; ++i) {
        int a = pcm[i] < 0 ? -pcm[i] : pcm[i];
        if (a > app->audio_peak) app->audio_peak = a;
    }
    buf_append(&app->audio_pcm, pcm, (size_t)sample_count * sizeof(short));
    app->audio_samples += sample_count;
}

const char* test_last_open(void)     { return test_app()->last_open; }
const char* test_last_explorer(void) { return test_app()->last_explorer; }
const char* test_last_clipboard(void){ return test_app()->last_clipboard; }
const char* test_last_restart_command(void) { return test_app()->last_restart; }
int         test_restart_count(void)        { return test_app()->restart_count; }
int         test_unregister_count(void)     { return test_app()->unregister_count; }
bool        test_restart_armed(void)        { return test_app()->restart_armed; }

/* The yes/no popup and the Recycle Bin: how often they were asked, what they
   were asked about, and in which order paths were moved. */
void test_stubs_set_confirm_answer(bool answer) { test_app()->confirm_answer = answer; }
int  test_confirm_count(void)                   { return test_app()->confirm_count; }
const char* test_last_confirm_text(void)        { return test_app()->last_confirm; }
size_t test_trash_count(void)                   { return test_app()->trash_count; }
const char* test_trash_path(size_t index)
{
    const Application* app = test_app();
    return index < app->trash_count ? app->trash_paths[index] : NULL;
}

long        test_audio_sample_count(void) { return test_app()->audio_samples; }
int         test_audio_peak(void)    { return test_app()->audio_peak; }

/* The sample the null sink recorded at position `index` (0 for the first one
   ever submitted); 0 outside the recording. */
short       test_audio_sample_at(long index)
{
    const Application* app = test_app();
    if (index < 0 || (size_t)index * sizeof(short) >= app->audio_pcm.len) return 0;
    return ((const short*)app->audio_pcm.data)[index];
}
#endif // !WITHOUT_TESTS
