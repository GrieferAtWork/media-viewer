# Media view-order (`src/app/vieworder.c`, `src/app/vieworder.h`)

The ordered list of files the viewer walks through, plus one current position.
Phase 10 fills it from Explorer's sibling order through an STA thread; the
module itself only holds a list and a cursor.

## State and API

| entry point | behaviour |
|---|---|
| `vo_seed(paths, count, initial)` | replaces the list with heap copies of `paths`; the cursor lands on `initial` (or index 0 when it is not in the list); returns that index, -1 on failure |
| `vo_count` / `vo_index` | list length, current position |
| `vo_path(i)` / `vo_current_path()` | path at `i` (NULL out of range), path under the cursor |
| `vo_find(path)` | index of a path, -1 when absent |
| `vo_set_index(i)` | move the cursor; 0 when `i` is out of range |
| `vo_has_prev` / `vo_has_next` | 1 when a neighbour exists - with **loop view-order** on, the ends wrap, so both are 1 for any non-empty list |
| `vo_prev_path` / `vo_next_path` | the neighbour, or NULL at an end when looping is off |
| `vo_move(delta)` | advances by `delta`; returns the new path, NULL when the step runs off an end without looping |
| `vo_clear` / `vo_shutdown` | release the list, cursor becomes -1 |

Wrapping is one step past either end onto the opposite end. Entries are heap
strings owned by the module; callers keep their own copies.

## Tests

T5.5 and T5.8 navigate with `vo_move` through a seeded list; the control-bar
Prev/Next rules (`doc/rendering.md`) read `vo_has_prev`/`vo_has_next`.
