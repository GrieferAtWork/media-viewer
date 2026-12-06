#include "definc.h"
//

#include "stubs.h"

#include <windows.h>
#include <shellapi.h>
#include <stdlib.h>
#include "util.h"

static int    g_selftest = 0;
static char*  g_last_open = NULL;
static char*  g_last_explorer = NULL;
static long   g_audio_samples = 0;
static int    g_audio_peak = 0;

void stubs_set_selftest(int on) { g_selftest = on ? 1 : 0; }

int selftest_mode(void) { return g_selftest; }

void open_externally(const char* path)
{
    if (!path) return;
    if (g_selftest) {
        free(g_last_open);
        g_last_open = heap_strdup(path);
        return;
    }
    wchar_t* w = wide_from_utf8(path);
    if (w) {
        ShellExecuteW(NULL, L"open", w, NULL, NULL, 0);
        free(w);
    }
}

void show_in_explorer(const char* folder)
{
    if (g_selftest) {
        free(g_last_explorer);
        g_last_explorer = heap_strdup(folder ? folder : "");
        return;
    }
    /* Opening the folder in Explorer is how the originating view is reached. */
    if (folder) {
        wchar_t* w = wide_from_utf8(folder);
        if (w) {
            ShellExecuteW(NULL, L"open", w, NULL, NULL, 0);
            free(w);
        }
    }
}

/* Null audio sink: the decode/resample path still runs, nothing is played. */
void audio_sink_write(const short* pcm, int sample_count)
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
long        test_audio_sample_count(void) { return g_audio_samples; }
int         test_audio_peak(void)    { return g_audio_peak; }

void stubs_shutdown(void)
{
    free(g_last_open);
    free(g_last_explorer);
    g_last_open     = NULL;
    g_last_explorer = NULL;
    g_audio_samples = 0;
    g_audio_peak    = 0;
}
