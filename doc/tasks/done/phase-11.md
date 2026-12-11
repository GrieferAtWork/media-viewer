## Phase 11 — Text rendering + split-screen pairing

**Goal:** `.txt` as a first-class media, plus the paired split-screen unit.

1. `textview.c`: encoding detection (UTF-8, UTF-16 LE/BE, UTF-32 LE/BE, CP1252), newline normalization (LF/CR/CRLF), monospace font config, word-wrap, line numbers, current-line highlight, scroll state.
2. Use scintilla for rendering and GDI component integration.
3. `split.c`: pairing rule — media + adjacent `.txt` with the same basename in view-order become one unit; layouts LR/RL/TB/BT/disabled; separator ratio from config, draggable.

**Tests**
- `T11.1 line_endings` — LF, CR, CRLF and mixed fixtures each yield the documented line count.
- `T11.2 encodings` — each of the 6 encodings decodes the same text to identical code points.
- `T11.3 word_wrap` — a 500-char line in a 40-column area wraps to the expected line count; wrapped continuation is not counted as a new logical line for line numbers.
- `T11.4 scrollbar` — appears only when content exceeds height; `ui_set_scrollbar(pos)` changes the first visible line index (state + pixel probe on the line-number gutter).
- `T11.5 line_numbers` — gutter shows 1..N; scrolling shifts numbers correctly.
- `T11.6 current_line_highlight` — arrow-up/down moves the current line; the highlighted row's colour changes exactly at that row.
- `T11.7 cursor_navigation` — key navigation produces the expected cursor line/col.
- `T11.8 layouts` — all 5 layout configs place media and text in the expected halves (pixel probes at corners).
- `T11.9 separator_drag` — dragging the separator to x moves the boundary to the computed ratio; config value updates.
- `T11.10 pairing_rule` — pair only when adjacent in view-order and basenames match; non-adjacent `.txt` is not paired; disabled split ⇒ no pairing.
- `T11.11 split_delayed_until_neighbors_known` — split activates exactly when both neighbours are resolved (assert state transitions, no premature split).
- `T11.12 mixed_encoding_invalid` — invalid UTF-8 byte sequence ⇒ documented fallback (CP1252), no crash.

**Commit.**
