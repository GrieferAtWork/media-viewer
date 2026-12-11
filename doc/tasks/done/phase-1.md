## Phase 1 — Config subsystem (`.ini`)

**Goal:** the settings model that everything else reads, including the defaults listed in AGENTS.md.

1. `util.c`: heap-allocated string wrappers (`get_module_path()`, `wide_to_heap_utf8()`), dynamic buffer type.
2. `config.c`: defaults struct; parser (`key=value`, `#`/`;` comments, case-insensitive keys); typed setters; validators/clamps; "dirty flag"; write-on-change only.
3. Colour parsing: `#RRGGBB`, `RRGGBB`, and the alias `display-background`.
4. Keyboard binding map parsed from ini with the defaults from AGENTS.md.

**Tests**
- `T1.1 defaults` — every documented key exists with the documented default value (enumerate all of them explicitly).
- `T1.2 typed_parse` — one fixture ini sets every key to a non-default value; all are read back correctly.
- `T1.3 invalid_values` — garbage value ⇒ default, with a recorded warning (assert warning list length, no crash).
- `T1.4 unknown_keys_ignored` — unknown key does not change anything.
- `T1.5 write_only_when_dirty` — load, no change ⇒ file byte-identical and `config_write_count()==0`; change one value ⇒ exactly one write.
- `T1.6 roundtrip_idempotent` — write then reload ⇒ identical config object.
- `T1.7 clamps` — separator 1.7 → 1.0, −3 → 0.0; zoom step 0 → 0.01; negative sizes rejected.
- `T1.8 colour_aliases` — alias resolves to display background; malformed colour falls back.
- `T1.9 bindings_remap` — config binds `J` to prev; internal dispatch resolves `J`→prev and arrow keys still resolve.
- `T1.10 window_position_roundtrip` — remembered geometry survives reload; `remember_position=false` drops it.

**Commit.**
