#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "test_phase18_fallback.h"

#include "../window.h"
#include "../config.h"
#include "../vieworder.h"
#include "../vieworder_explorer.h"
#include "../vieworder_fallback.h"
#include "../ui_bar.h"
#include "../util.h"

#include <stdio.h>
#include <string.h>
#include <windows.h>

/* --------------------------------------------------------------------------
 * Phase 18: the view order built from the folder that holds the launched file
 * when no Explorer view order is available, and the switch that turns the
 * Explorer read off.

 * Every file these tests touch lives in the running test's own private
 * directory, so the walk sees exactly what the test wrote.
 * -------------------------------------------------------------------------- */

/* The entries a fallback walk hands over, in the order they arrive. */
typedef struct SinkProbe {
    char* paths[64];   /* [owned] [0..64] [owned] the entries recorded */
    int   count;       /* sink calls; past 64 they are counted but not recorded */
} SinkProbe;

/* An order filled through the sink, with the count taken after each entry. */
typedef struct GrowthProbe {
    ViewOrder* order;           /* [1..1] the order the sink fills */
    int        count_after[64]; /* vo_count right after each sink call */
    int        calls;
} GrowthProbe;

static void probe_sink(const char* path, void* ctx)
{
    SinkProbe* p = (SinkProbe*)ctx;
    if (p->count < (int)countof(p->paths)) p->paths[p->count] = heap_strdup(path);
    ++p->count;
}

static void probe_free(SinkProbe* p)
{
    for (int i = 0; i < p->count && i < (int)countof(p->paths); ++i) free(p->paths[i]);
    p->count = 0;
}

static void growth_sink(const char* path, void* ctx)
{
    GrowthProbe* p = (GrowthProbe*)ctx;
    vo_append(p->order, path);
    if (p->calls < (int)countof(p->count_after)) p->count_after[p->calls] = vo_count(p->order);
    ++p->calls;
}

static bool probe_never_stopped(void* ctx) { (void)ctx; return false; }

/* Walk the running test's own directory, starting from `launched`. */
static bool p18_walk(Config* cfg, const char* launched, SinkProbe* probe)
{
    memset(probe, 0, sizeof(*probe));
    return vo_fallback_order(cfg, launched, probe_sink, probe, probe_never_stopped, NULL);
}

/* The entries against a comma-separated list of expected basenames. */
static void expect_names(const SinkProbe* p, const char* expected)
{
    int total = 1;
    for (const char* s = expected; *s; ++s) if (*s == ',') ++total;

    expect(p->count == total, "the walk handed over %d entries, expected %d", p->count, total);

    const char* scan = expected;
    for (int i = 0; i < total; ++i) {
        const char* comma = strchr(scan, ',');
        size_t len = comma ? (size_t)(comma - scan) : strlen(scan);
        const char* got = p->paths[i] ? path_basename(p->paths[i]) : "(null)";
        expect(strlen(got) == len && _strnicmp(got, scan, len) == 0,
               "entry %d is '%s', expected '%.*s'", i, got, (int)len, scan);
        scan = comma ? comma + 1 : scan + len;
    }
}

/* The names FindFirstFileW/FindNextFileW report for the running test's directory:
 * files only, those matching `pattern`, in the order the directory gives them. */
static int p18_raw_order(const char* pattern, char* out[], int cap)
{
    int n = 0;
    char* dir    = test_private_dir();
    char* joined = heap_join_path(dir, "*");
    wchar_t* wide = joined ? wide_from_utf8(joined) : NULL;
    free(joined);
    free(dir);
    if (!wide) return 0;

    WIN32_FIND_DATAW found;
    HANDLE walk = FindFirstFileW(wide, &found);
    if (walk == INVALID_HANDLE_VALUE) { free(wide); return 0; }

    do {
        if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        char* name = heap_dup_w(found.cFileName);
        if (!name) continue;
        if (name_matches_patterns(pattern, name)) {
            if (n < cap) out[n] = name; else free(name);
            ++n;
        } else {
            free(name);
        }
    } while (FindNextFileW(walk, &found) != FALSE);

    FindClose(walk);
    free(wide);
    return n;
}

/* Creation and last-write times of a private file, given in ms since the epoch. */
static void p18_set_times(const char* name, long long created_ms, long long modified_ms)
{
    const long long epoch_100ns = 116444736000000000LL;   /* 1970-01-01 in 100 ns units */
    long long created_units  = epoch_100ns + created_ms  * 10000;
    long long modified_units = epoch_100ns + modified_ms * 10000;

    FILETIME created, modified;
    created.dwLowDateTime   = (DWORD)(created_units  & 0xFFFFFFFF);
    created.dwHighDateTime  = (DWORD)(created_units  >> 32);
    modified.dwLowDateTime  = (DWORD)(modified_units  & 0xFFFFFFFF);
    modified.dwHighDateTime = (DWORD)(modified_units  >> 32);

    char* path  = test_private_path(name);
    wchar_t* wide = wide_from_utf8(path);
    HANDLE handle = CreateFileW(wide, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ,
                                NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (handle == INVALID_HANDLE_VALUE) {
        char* why = win_error_text(GetLastError());
        expect(handle != INVALID_HANDLE_VALUE, "the times of '%s' could not be opened (error %s)",
               name, why);
        free(why);
    } else {
        bool set = SetFileTime(handle, &created, NULL, &modified) != FALSE;
        if (!set) {
            char* why = win_error_text(GetLastError());
            expect(set, "the times of '%s' could not be set (error %s)", name, why);
            free(why);
        }
        gle_warnif(!CloseHandle(handle));
    }
    free(wide);
    free(path);
}

static void p18_close_order(ViewOrder* order)
{
    vo_shutdown(order);
    vieworder_fini(order);
}

/* --------------------------------------------------------------- T18.1 */

/* The documented defaults, and the override every self-test attempt runs under. */
static void t18_1_defaults(void)
{
    Config* cfg = app_config(test_app());

    expect(test_config_key_exists("view-order-fallback"), "view-order-fallback is not a config key");
    expect(test_config_key_exists("view-order-explorer"), "view-order-explorer is not a config key");
    expect(strcmp(test_config_default_text("view-order-fallback"), "modified-desc") == 0,
           "view-order-fallback defaults to '%s', expected 'modified-desc'",
           test_config_default_text("view-order-fallback"));
    expect(strcmp(test_config_default_text("view-order-explorer"), "true") == 0,
           "view-order-explorer defaults to '%s', expected 'true'",
           test_config_default_text("view-order-explorer"));

    /* Every attempt runs with the fallback off, so a test that expects a lone
     * file is unaffected by the directory it sits in. */
    expect(cfg->view_order_fallback == VO_FALLBACK_NONE,
           "the self-test run does not force the fallback mode to none");
    expect(cfg->view_order_explorer, "reading the order from Explorer is off by default");

    expect(config_set(cfg, "view-order-fallback", "size-desc"), "size-desc was rejected");
    expect(cfg->view_order_fallback == VO_FALLBACK_SIZE_DESC, "size-desc did not select the descending size mode");
    expect(config_set(cfg, "view-order-fallback", "VERSION-ASC"), "VERSION-ASC was rejected");
    expect(cfg->view_order_fallback == VO_FALLBACK_VERSION_ASC, "the fallback name is not case-insensitive");
    expect(config_set(cfg, "view-order-explorer", "false"), "view-order-explorer=false was rejected");
    expect(!cfg->view_order_explorer, "view-order-explorer=false did not turn the Explorer read off");
}

/* --------------------------------------------------------------- T18.2 */

/* A value outside the list is rejected and the old mode keeps its place. */
static void t18_2_invalid_value(void)
{
    Config* cfg = app_config(test_app());
    config_set(cfg, "view-order-fallback", "created-asc");
    int warnings_before = test_config_warning_count(cfg);

    expect(!config_set(cfg, "view-order-fallback", "banana"), "an invalid fallback name was accepted");
    expect(cfg->view_order_fallback == VO_FALLBACK_CREATED_ASC, "the rejected value moved the fallback mode");
    expect(test_config_warning_count(cfg) == warnings_before + 1,
           "the rejected fallback value produced no warning");

    /* An enum whose first entry is "none" doubles as a switch: false selects none. */
    expect(config_set(cfg, "view-order-fallback", "false"), "'false' was rejected as a fallback value");
    expect(cfg->view_order_fallback == VO_FALLBACK_NONE, "'false' did not select the none mode");
    char* written = test_config_value_text(cfg, "view-order-fallback");
    expect(strcmp(written, "none") == 0, "the none mode serialises as '%s'", written);
    free(written);
}

/* --------------------------------------------------------------- T18.3 */

/* "none" builds no order: nothing is handed over. Any other mode does. */
static void t18_3_none_walks_nothing(void)
{
    Config* cfg = app_config(test_app());
    test_write_png("none-alone.png", 8, 8, 71);
    test_write_png("none-sibling.png", 8, 8, 72);
    p18_set_times("none-alone.png",   1000, 2000);
    p18_set_times("none-sibling.png", 1000, 1000);

    char* launched = test_private_path("none-alone.png");
    SinkProbe probe;

    config_set(cfg, "view-order-fallback", "none");
    expect(!p18_walk(cfg, launched, &probe), "the none fallback produced entries");
    expect(probe.count == 0, "the none fallback handed over %d entries", probe.count);

    config_set(cfg, "view-order-fallback", "modified-desc");
    expect(p18_walk(cfg, launched, &probe), "the modified-desc fallback produced nothing");
    expect_names(&probe, "none-alone.png,none-sibling.png");
    probe_free(&probe);
    free(launched);
}

/* --------------------------------------------------------------- T18.4 */

/* alpha-asc is the order the directory reports the files in, handed over one
 * entry at a time into an order the walk does not close. */
static void t18_4_alpha_asc_streams(Window* win)
{
    require_fixture_notes_txt();
    Config* cfg = window_config(win);
    config_set(cfg, "view-order-fallback", "alpha-asc");
    config_set(cfg, "view-order-pattern", "*.png");

    test_write_png("zeta.png",  8, 8, 81);
    test_write_png("mid.png",   8, 8, 82);
    test_write_png("alpha.png", 8, 8, 83);
    test_write_raw("notes.txt", "x", 1);   /* outside the pattern */

    char* launched = test_private_path("mid.png");
    char* raw[32];
    int raw_count = p18_raw_order("*.png", raw, 32);
    expect(raw_count == 3, "the directory reports %d matching files, expected 3", raw_count);

    ViewOrder order;
    expect(vieworder_init(&order, win), "the probe order could not be initialised");
    GrowthProbe growth;
    memset(&growth, 0, sizeof(growth));
    growth.order = &order;

    expect(vo_fallback_order(cfg, launched, growth_sink, &growth, probe_never_stopped, NULL),
           "the alpha-asc walk produced nothing");
    expect(growth.calls == raw_count, "the walk handed over %d entries, expected %d",
           growth.calls, raw_count);

    for (int i = 0; i < growth.calls; ++i) {
        expect(growth.count_after[i] == i + 1, "entry %d did not join the order on its own", i);
        expect(!test_vo_is_complete(&order), "the fallback walk closed the order");
        expect(_stricmp(path_basename(vo_path_at(&order, i)), path_basename(raw[i])) == 0,
               "entry %d is '%s'; the directory reports '%s' first", i,
               vo_path_at(&order, i), raw[i]);
    }

    for (int i = 0; i < raw_count; ++i) free(raw[i]);
    p18_close_order(&order);
    free(launched);
}

/* --------------------------------------------------------------- T18.5 */

/* alpha-desc is that directory order reversed. */
static void t18_5_alpha_desc_reversed(void)
{
    Config* cfg = app_config(test_app());
    config_set(cfg, "view-order-fallback", "alpha-desc");
    config_set(cfg, "view-order-pattern", "*.png");

    test_write_png("zeta.png",  8, 8, 91);
    test_write_png("mid.png",   8, 8, 92);
    test_write_png("alpha.png", 8, 8, 93);

    char* launched = test_private_path("mid.png");
    char* raw[32];
    int raw_count = p18_raw_order("*.png", raw, 32);

    SinkProbe probe;
    expect(p18_walk(cfg, launched, &probe), "the alpha-desc walk produced nothing");
    expect(probe.count == raw_count, "the walk handed over %d entries, expected %d",
           probe.count, raw_count);
    for (int i = 0; i < raw_count; ++i)
        expect(_stricmp(path_basename(probe.paths[i]), path_basename(raw[raw_count - 1 - i])) == 0,
               "entry %d is '%s', expected the directory order reversed", i,
               path_basename(probe.paths[i]));

    for (int i = 0; i < raw_count; ++i) free(raw[i]);
    probe_free(&probe);
    free(launched);
}

/* --------------------------------------------------------------- T18.6 */

/* version-asc reads digits as numbers; version-desc is it reversed. */
static void t18_6_version_sort(void)
{
    Config* cfg = app_config(test_app());
    config_set(cfg, "view-order-pattern", "*.png");

    test_write_png("img10.png",  8, 8, 101);
    test_write_png("img2.png",   8, 8, 102);
    test_write_png("img1.png",   8, 8, 103);
    test_write_png("img100.png", 8, 8, 104);

    char* launched = test_private_path("img2.png");
    SinkProbe probe;

    config_set(cfg, "view-order-fallback", "version-asc");
    expect(p18_walk(cfg, launched, &probe), "the version-asc walk produced nothing");
    expect_names(&probe, "img1.png,img2.png,img10.png,img100.png");
    probe_free(&probe);

    config_set(cfg, "view-order-fallback", "version-desc");
    expect(p18_walk(cfg, launched, &probe), "the version-desc walk produced nothing");
    expect_names(&probe, "img100.png,img10.png,img2.png,img1.png");
    probe_free(&probe);
    free(launched);
}

/* --------------------------------------------------------------- T18.7 */

/* created-asc / created-desc sort by the file's creation time. */
static void t18_7_created_sort(void)
{
    Config* cfg = app_config(test_app());
    config_set(cfg, "view-order-pattern", "*.png");

    test_write_png("late.png",   8, 8, 111);
    test_write_png("early.png",  8, 8, 112);
    test_write_png("middle.png", 8, 8, 113);
    p18_set_times("late.png",   3000, 9000);
    p18_set_times("early.png",  1000, 8000);
    p18_set_times("middle.png", 2000, 7000);

    char* launched = test_private_path("late.png");
    SinkProbe probe;

    config_set(cfg, "view-order-fallback", "created-asc");
    expect(p18_walk(cfg, launched, &probe), "the created-asc walk produced nothing");
    expect_names(&probe, "early.png,middle.png,late.png");
    probe_free(&probe);

    config_set(cfg, "view-order-fallback", "created-desc");
    expect(p18_walk(cfg, launched, &probe), "the created-desc walk produced nothing");
    expect_names(&probe, "late.png,middle.png,early.png");
    probe_free(&probe);
    free(launched);
}

/* --------------------------------------------------------------- T18.8 */

/* modified-asc / modified-desc sort by the last write; equal times fall back to
 * the version-ascending name. */
static void t18_8_modified_sort(void)
{
    Config* cfg = app_config(test_app());
    config_set(cfg, "view-order-pattern", "*.png");

    test_write_png("same-a.png", 8, 8, 121);
    test_write_png("same-b.png", 8, 8, 122);
    test_write_png("recent.png", 8, 8, 123);
    p18_set_times("same-a.png", 1000, 5000);
    p18_set_times("same-b.png", 1000, 5000);
    p18_set_times("recent.png", 1000, 8000);

    char* launched = test_private_path("recent.png");
    SinkProbe probe;

    config_set(cfg, "view-order-fallback", "modified-asc");
    expect(p18_walk(cfg, launched, &probe), "the modified-asc walk produced nothing");
    expect_names(&probe, "same-a.png,same-b.png,recent.png");
    probe_free(&probe);

    config_set(cfg, "view-order-fallback", "modified-desc");
    expect(p18_walk(cfg, launched, &probe), "the modified-desc walk produced nothing");
    expect_names(&probe, "recent.png,same-a.png,same-b.png");
    probe_free(&probe);
    free(launched);
}

/* --------------------------------------------------------------- T18.9 */

/* size-asc / size-desc sort by the file's byte count. */
static void t18_9_size_sort(void)
{
    Config* cfg = app_config(test_app());
    config_set(cfg, "view-order-pattern", "*.dat");

    static char bytes[300];
    for (int i = 0; i < (int)countof(bytes); ++i) bytes[i] = (char)i;

    test_write_raw("big.dat",   bytes, 200);
    test_write_raw("small.dat", bytes, 10);
    test_write_raw("huge.dat",  bytes, 280);

    char* launched = test_private_path("big.dat");
    SinkProbe probe;

    config_set(cfg, "view-order-fallback", "size-asc");
    expect(p18_walk(cfg, launched, &probe), "the size-asc walk produced nothing");
    expect_names(&probe, "small.dat,big.dat,huge.dat");
    probe_free(&probe);

    config_set(cfg, "view-order-fallback", "size-desc");
    expect(p18_walk(cfg, launched, &probe), "the size-desc walk produced nothing");
    expect_names(&probe, "huge.dat,big.dat,small.dat");
    probe_free(&probe);
    free(launched);
}

/* --------------------------------------------------------------- T18.10 */

/* The name filter decides who joins the fallback order; the launched file joins
 * whatever its name, and every entry is a path under its folder. */
static void t18_10_filter_and_launched(void)
{
    Config* cfg = app_config(test_app());
    config_set(cfg, "view-order-fallback", "version-asc");
    config_set(cfg, "view-order-pattern", "*.png");

    test_write_png("ok-one.png", 8, 8, 131);
    test_write_png("ok-two.png", 8, 8, 132);
    test_write_raw("ignored.txt", "x", 1);
    test_write_raw("ignored.exe", "MZ\0\0", 4);
    test_write_raw("launch.dat", "x", 1);   /* the launched file, outside the pattern */

    char* launched = test_private_path("launch.dat");
    char* dir = test_private_dir();
    SinkProbe probe;

    expect(p18_walk(cfg, launched, &probe), "the walk produced nothing");
    expect_names(&probe, "launch.dat,ok-one.png,ok-two.png");
    for (int i = 0; i < probe.count; ++i)
        expect(probe.paths[i] && strncmp(probe.paths[i], dir, strlen(dir)) == 0,
               "entry %d is not in the launched file's folder", i);

    probe_free(&probe);
    free(dir);
    free(launched);
}

/* --------------------------------------------------------------- T18.11 */

/* A subdirectory of the folder is not an entry. */
static void t18_11_directories_skipped(void)
{
    Config* cfg = app_config(test_app());
    config_set(cfg, "view-order-fallback", "version-asc");
    config_set(cfg, "view-order-pattern", "*");

    char* dir  = test_private_dir();
    char* sub  = heap_join_path(dir, "nested");
    wchar_t* sub_w = wide_from_utf8(sub);
    expect(CreateDirectoryW(sub_w, NULL) != FALSE || GetLastError() == ERROR_ALREADY_EXISTS,
           "the test could not create its subdirectory");
    free(sub_w);

    test_write_png("plain.png", 8, 8, 141);

    char* launched = test_private_path("plain.png");
    SinkProbe probe;
    expect(p18_walk(cfg, launched, &probe), "the walk produced nothing");
    expect_names(&probe, "plain.png");

    probe_free(&probe);
    free(sub);
    free(dir);
    free(launched);
}

/* --------------------------------------------------------------- T18.12 */

/* With view-order-explorer off the injected list is not used: the folder walk
 * decides the order instead. */
static void t18_12_explorer_off(Window* win)
{
    Config* cfg = window_config(win);
    config_set(cfg, "view-order-fallback", "version-asc");
    config_set(cfg, "view-order-pattern", "*.png");
    config_set(cfg, "view-order-explorer", "false");

    test_write_png("off-2.png",  8, 8, 151);
    test_write_png("off-10.png", 8, 8, 152);
    test_write_png("off-1.png",  8, 8, 153);

    char* a = test_private_path("off-2.png");
    char* b = test_private_path("off-10.png");

    ViewOrder* order = window_view_order(win);
    const char* source[2] = { b, a };   /* the order the walk would use without the switch */

    expect(vo_start(order, a, NULL, source, 2), "the view-order thread did not start");
    expect(test_vo_wait_complete(order, 1000), "the walk did not finish");

    expect(vo_count(order) == 3, "the order holds %d entries, expected the 3 files in the folder",
           vo_count(order));
    expect(strcmp(path_basename(vo_path_at(order, 0)), "off-1.png") == 0,
           "the fallback order starts with '%s'", vo_path_at(order, 0));
    expect(strcmp(path_basename(vo_path_at(order, 2)), "off-10.png") == 0,
           "the fallback order ends with '%s'", vo_path_at(order, 2));
    expect(vo_index(order) == 1, "the cursor is not on the launched file");

    vo_shutdown(order);
    free(a);
    free(b);
}

/* --------------------------------------------------------------- T18.13 */

/* End to end: a folder walk through vo_start puts the cursor on the launched
 * file and navigates in the sorted order. */
static void t18_13_walk_navigation(Window* win)
{
    Config* cfg = window_config(win);
    config_set(cfg, "view-order-fallback", "modified-asc");
    config_set(cfg, "view-order-pattern", "*.png");
    config_set(cfg, "control-bar-visibility", "always");

    test_write_png("walk-a.png", 8, 8, 161);
    test_write_png("walk-b.png", 8, 8, 162);
    test_write_png("walk-c.png", 8, 8, 163);
    p18_set_times("walk-a.png", 1000, 1000);
    p18_set_times("walk-b.png", 1000, 2000);
    p18_set_times("walk-c.png", 1000, 3000);

    char* middle = test_private_path("walk-b.png");
    ViewOrder* order = window_view_order(win);

    expect(vo_start(order, middle, NULL, NULL, 0), "the view-order thread did not start");
    expect(test_vo_wait_complete(order, 1000), "the walk did not finish");

    expect(vo_count(order) == 3, "the order holds %d entries, expected 3", vo_count(order));
    expect(vo_index(order) == 1, "the cursor is not on the launched file");
    expect(strcmp(path_basename(vo_current_path(order)), "walk-b.png") == 0,
           "the item on screen is '%s'", vo_current_path(order));
    expect(vo_has_prev(order) && vo_has_next(order), "the middle entry has no neighbours");
    expect(strcmp(path_basename(vo_move(order, -1)), "walk-a.png") == 0, "stepping back left the order");
    expect(strcmp(path_basename(vo_move(order, +1)), "walk-b.png") == 0, "stepping forward left the order");

    ui_invalidate(window_render(win));
    expect(test_ui_bar_control_enabled(window_bar(win), SLOT_PREV) &&
           test_ui_bar_control_enabled(window_bar(win), SLOT_NEXT),
           "the bar's Prev/Next do not match the walk");

    vo_shutdown(order);
    free(middle);
}

const Test phase18_fallback_tests[] = {
    UNIT_TEST        ("T18.1",  "fallback config defaults, and the self-test override",    t18_1_defaults),
    UNIT_TEST        ("T18.2",  "an invalid fallback value is rejected",                   t18_2_invalid_value),
    UNIT_TEST        ("T18.3",  "none builds no order",                                    t18_3_none_walks_nothing),
    INTEGRATION_TEST ("T18.4",  "alpha-asc streams the directory order entry by entry",    t18_4_alpha_asc_streams),
    UNIT_TEST        ("T18.5",  "alpha-desc reverses the directory order",                 t18_5_alpha_desc_reversed),
    UNIT_TEST        ("T18.6",  "version sort reads digits as numbers",                    t18_6_version_sort),
    UNIT_TEST        ("T18.7",  "created sort by creation time",                           t18_7_created_sort),
    UNIT_TEST        ("T18.8",  "modified sort by last write, ties by name",               t18_8_modified_sort),
    UNIT_TEST        ("T18.9",  "size sort by byte count",                                 t18_9_size_sort),
    UNIT_TEST        ("T18.10", "the name filter and the always-included launched file",   t18_10_filter_and_launched),
    UNIT_TEST        ("T18.11", "subdirectories are not entries",                          t18_11_directories_skipped),
    INTEGRATION_TEST ("T18.12", "view-order-explorer off consults the fallback",           t18_12_explorer_off),
    INTEGRATION_TEST ("T18.13", "the fallback walk navigates in the sorted order",         t18_13_walk_navigation),
    TEST_TABLE_END
};
