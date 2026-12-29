# Exit codes

Codes `out\media-viewer-d.exe` / `out\media-viewer-r.exe` return. `test.bat` forwards
the code of the self-test run unchanged (`exit /b %errorlevel%`).

| Code | Meaning |
|---|---|
| 0 | Clean finish: every selected test passed, `--list` printed the test table, or a GUI session closed normally (config saved if anything changed). |
| 1 | Self-test: at least one `expect()` failed. A test whose every attempt (up to `TEST_BUDGET_ATTEMPTS`, 3) runs past `TEST_BUDGET_MS` (1000 ms) is reported as `TIME`, not as an assertion failure (`doc/harness.md`). GUI: the viewer window could not be created. `--test-decode`: a step of the walkthrough returned a status other than `LOAD_OK` (`doc/decodetest.md`). |
| 2 | The command line was refused: unknown option, `--only` with no id, `--phase` with no number or a negative/non-numeric one, `--times` with no number or a zero/negative/non-numeric one, a `--phase=`/`--only=` list continued by further arguments, `--vo-seed=` or `--restore-session=` with no file name, or the wide command line could not be read. Also: the `--only`/`--phase` filter matched nothing (`no test matched the filter`). |
| 3 | An unhandled exception unwound out of a `TRACE_THREAD_CRASHES_BEGIN` guard during a self-test run; the filter prints `self-test aborted at <ID>: exception 0x… (<name>)` and the process exits there. |
| 4 | `_CrtCheckMemory()` reported heap corruption at the end of the self-test run. |
| 5 | `_CrtDumpMemoryLeaks()` found blocks still allocated at the end of the self-test run. |
| 6 | An `app_assert()` invariant failed: the expression, file, line, function and the running test are printed, the remaining tests are skipped, the process exits. |
| 7 | A multi-threaded self-test run (`--threads <N>`) stalled: no test was handed out for 20 s (`TEST_JOIN_TIMEOUT_MS`) while workers were still inside a test. The stalled tests are printed as `still running: <ID> <name>`, the process exits immediately. |
| 8 | Self-test: no `expect()` failed, but at least one test ran past `TEST_BUDGET_MS` on every attempt (`TEST_BUDGET_ATTEMPTS`, 3) and was reported as `TIME`. |

## Which code wins

- `3`, `6` and `7` are reached through `exit()` inside the harness: nothing afterwards
  runs, so the summary and the heap checks are never reached.
- `4` and `5` are checked after the tests and replace the result of
  `test_run_all()` (`src/app/main.c`, `run_selftest`); if both fail, the leak check
  is the one reported.
- `1` covers an assertion failure whatever else happened, so a run with both a real
  failure and a `TIME` test returns `1`, not `8`.
- `4` and `5` require a debug build: in a build without `_DEBUG`
  `test_debug_heap_check()`/`test_debug_dump_leaks()` are macros returning `true`.
- `3` and `6` are only returned when no debugger is attached
  (`IsDebuggerPresent()`); under a debugger the message is printed and the process
  breaks into the debugger instead.
- `3`, `4`, `5`, `6` and `7` come only from a self-test run. A GUI run exits with `0`,
  with `1` when its window fails to open, and with `2` on a bad command line; there
  the main message loop is unguarded, so a crash terminates with the Windows
  exception code (`0xC0000005`, …).

Related: `doc/leak-detection.md` (how `4`/`5` are detected), `doc/harness.md`
(commands and report format).
