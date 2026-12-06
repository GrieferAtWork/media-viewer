# Media view-order (`src/app/vieworder.c`, `src/app/vieworder.h`)

The ordered list of files the viewer walks through, plus one current position.
The module holds a list and a cursor; whoever supplies the files seeds it.

## State and API

| entry point | behaviour |
|---|---|
| `vo_seed(paths, count, initial)` | replaces the list with heap copies of `paths`; the cursor lands on `initial` (or index 0 when it is not in the list); returns that index, -1 on failure |
| `vo_index` | current position (-1 when the list is empty) |
| `vo_current_path()` | path under the cursor |
| `vo_find(path)` | index of a path, -1 when absent |
| `vo_set_index(i)` | move the cursor; false when `i` is out of range |
| `vo_has_prev` / `vo_has_next` | true when a neighbour exists. With **loop view-order** on, the ends wrap onto the opposite end. A list of one file has no neighbour: both are false whatever the config says |
| `vo_move(delta)` | advances by `delta`; returns the new path, NULL when there is no step to take |
| `vo_clear` / `vo_shutdown` | release the list, cursor becomes -1 |

Wrapping is one step past either end onto the opposite end. Entries are heap
strings owned by the module; callers keep their own copies.

## Filtering

`vo_name_matches(name)` is the only filter in the app: a candidate name has to
match the `;`-separated wildcard list of the `view-order-pattern` config
(`*` any run of characters, `?` exactly one, case-insensitive, whitespace
between items ignored). It is applied only while the order is being built - a
file that is opened is displayed whatever its name. The config is read under
`config_lock()`/`config_unlock()`.

## Tests

T3.5 exercises the wildcards and asserts that the default pattern lists every
extension the format table supports (`src/app/tests/test_phase3.c`).
T5.5 and T5.8 navigate with `vo_move` through a seeded list; `vo_has_prev` and
`vo_has_next` answer whether a neighbour exists at all.
