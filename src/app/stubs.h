#ifndef APP_STUBS_H
#define APP_STUBS_H

#include "definc.h"
//

#include <stdbool.h>
#include <windows.h>

/* --------------------------------------------------------------------------
   stubs.c - external side effects, routed through a single indirection so
   the self-test binary can record them instead of performing them.

   In --selftest mode nothing touches the shell, Explorer, the clipboard or the
   sound card; the calls are recorded and asserted on.
   -------------------------------------------------------------------------- */

void open_externally(const char* path);       /* default program for `path` */
void show_in_explorer(const char* file, HWND origin_window);
                                              /* focus the view that launched us
                                                 if it is still open, otherwise
                                                 open the folder and select `file` */
void copy_to_clipboard(const char* text);     /* CF_UNICODETEXT onto the clipboard */
bool register_restart(const char* command_line);
                                               /* RegisterApplicationRestart for
                                                  the next session start */

#ifdef WITHOUT_TESTS
#define stubs_active() false
#else // WITHOUT_TESTS
bool stubs_active(void);
void stubs_shutdown(void);

void stubs_set_selftest(bool on);
void test_audio_sink_write(const short* pcm, int sample_count);

/* Recorded side effects (self-test mode) */
const char* test_last_open(void);
const char* test_last_explorer(void);
const char* test_last_clipboard(void);
long        test_audio_sample_count(void);
int         test_audio_peak(void);
const char* test_last_restart_command(void);  /* NULL when nothing was registered */
int         test_restart_count(void);
#endif // !WITHOUT_TESTS
#endif
