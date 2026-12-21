#ifndef APP_STUBS_H
#define APP_STUBS_H

#include "definc.h"

#include <stdbool.h>
#include <windows.h>

#include "application.h"

/* --------------------------------------------------------------------------
   stubs.c - external side effects through one indirection, so the self-test
   records them instead of performing them (shell, Explorer, clipboard, sound).
   `app` is the application that asked: in self-test mode the side effect is
   recorded on it instead of happening. A normal run ignores the argument.
   -------------------------------------------------------------------------- */

void open_externally(Application* app, const char* path);
                                               /* default program for `path` */
void show_in_explorer(Application* app, const char* file, HWND origin_window);
                                               /* focus the view that launched us
                                                  if it is still open, otherwise
                                                  open the folder and select `file` */
void copy_to_clipboard(Application* app, const char* text);
                                               /* CF_UNICODETEXT onto the clipboard */
bool confirm_yes_no(Application* app, HWND owner, const char* title, const char* text);
                                               /* the modal yes/no popup the user answers */
bool move_to_trash(Application* app, const char* path);
                                               /* `path` into the shell's Recycle Bin */
bool register_restart(Application* app, const char* command_line);
                                               /* RegisterApplicationRestart for
                                                  the next session start */
bool unregister_restart(Application* app);
                                               /* drop that registration again */

#ifdef WITHOUT_TESTS
#define stubs_active() false
#else // WITHOUT_TESTS
extern bool _g_selftest; /* From test_context.c */
#define stubs_active() (!!_g_selftest)

void stubs_set_selftest(bool on);
void test_audio_sink_write(const short* pcm, int sample_count);

/* Recorded side effects (self-test mode) */
const char* test_last_open(void);
const char* test_last_explorer(void);
const char* test_last_clipboard(void);
long        test_audio_sample_count(void);
int         test_audio_peak(void);
short       test_audio_sample_at(long index);   /* the sample the null sink recorded there */
const char* test_last_restart_command(void);  /* NULL when nothing was registered */
int         test_restart_count(void);         /* register_restart calls recorded */
int         test_unregister_count(void);      /* unregister_restart calls recorded */
bool        test_restart_armed(void);         /* which of the two was the last one */
int         test_confirm_count(void);         /* yes/no popups the code asked about */
const char* test_last_confirm_text(void);     /* "title: text" of the last one */
size_t      test_trash_count(void);           /* paths move_to_trash was asked for */
const char* test_trash_path(size_t index);    /* them, in the order they were asked */
void        test_stubs_set_confirm_answer(bool answer);
                                             /* what the recorded popup answers */
#endif // !WITHOUT_TESTS
#endif
