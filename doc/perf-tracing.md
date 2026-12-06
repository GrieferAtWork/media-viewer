# Performance tracing

`perf_trace(...)` appends a timestamped line to `image-viewer-perf.log`, the file
next to the executable - the same folder as `image-viewer.ini`. Tracing is on
only when the process was started with `--perf-log`; without the flag the macro
expands to nothing, so the arguments are not even evaluated.

## API (`src/app/util.h`, `src/app/util.c`)

| Symbol | What it does |
|---|---|
| `perf_trace_enabled` | set by `main` when `-perf-log` / `--perf-log` is on the command line |
| `perf_trace(fmt, ...)` | macro: nothing when disabled, otherwise `perf_trace_impl(__FILE__, __LINE__, ...)` |
| `perf_trace_impl(file, line, fmt, ...)` | formats the message printf-style and appends one line |
| `perf_span(name)` / `perf_span_end(name, fmt, ...)` | times a section and writes one line whose message ends with `: <duration> us` |
| `perf_trace_start()` | anchors "since the app started"; the first call in `main` |
| `perf_trace_close()` | closes the log; called by `shutdown_all()` |

A span reads the clock twice and emits a single line, so a loop body can be
timed without one trace per boundary. `perf_span_begin_impl()` reads no clock
when tracing is off, so a span costs nothing without `--perf-log`.

## Line format

```
# us-since-start	us-since-previous	file:line: message
12345	0	src/app/render.c:12: paint 800x600
```

- Tab-separated, times in microseconds.
- "Since the app started" is `QueryPerformanceCounter` measured against the value
  taken in `perf_trace_start()`. The scaling is split into whole seconds plus the
  remainder, so the multiplication by 1,000,000 cannot overflow 64 bits.
- "Since the previous trace" is the gap to the last line written by **any**
  thread; the first trace of a run reports `0`.

## Behaviour

- The log opens on the first trace and is truncated, so every run starts with a
  fresh file. A `--perf-log` run that never traces creates nothing.
- Each line is written straight to the file with no buffering, so a crash loses
  nothing already traced.
- The handle carries read sharing, so another process (or a second instance) can
  read the log while the viewer is running.
- Any thread may trace: the handle and the preceding timestamp sit behind an SRW
  lock, so the file holds the traces in the order they were issued.
- If the log cannot be opened, traces are dropped silently - tracing never
  interferes with the application.
