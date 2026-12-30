# Objects

Every subsystem that holds state is an object: one struct, one set of functions
named after it, one owner of its storage.

## Naming

| what | name | storage |
|---|---|---|
| type | `Render`, `MediaSplit`, `LoaderThread` | the struct the object is |
| prepare | `<name>_init(<Name>* self, …)` | caller-supplied storage |
| prepare, heap | `<name>_create(…)` → `<Name>*` | heap, returned |
| end | `<name>_fini(<Name>* self)` | caller-supplied storage |
| end, heap | `<name>_destroy(<Name>* self)` | `free`s the object itself |
| anything else | `<name>_…` | `anim_tick`, `media_kind` |
| harness only | `test_<name>_…` | exists solely for the self-test suite |

- The instance is always the first argument.
- `<name>_fini`/`<name>_destroy` is the last call on the instance and is called
  exactly once; reuse needs a fresh init/create. A failing prepare does not
  `fini` itself — it leaves the storage releasable by the owner's single `fini`.
- Releasing what an object owns while it keeps living is `<name>_clear`
  (`split_clear`, `media_clear`, `image_clear`), never `<name>_fini`.

## Fields

Every private field of an object starts with `_`. Nobody outside the source file
that defines the object may read or write one (the self-test suite is the
exception). Where applicable, a field carries a data-design comment stating what
holds for its whole lifetime.

A comment that is not true for the whole lifetime is not a design comment:
states before `init`, during `fini` and after it do not count.

## The self argument

No object function is ever called with a `NULL` instance; every entry point
asserts it up front. Deciding whether an object exists at all is the caller's job,
done before the call, never inside the object.

## Lifetime

`<name>_fini`/`<name>_destroy` releases every `[owned]` resource and ends the
instance. An object embedded in another (`Render::_pipeline`, `Media::_loader`)
is prepared by the enclosing object's init and finished by its fini.

## Locks

A lock owned by an object is initialized in its prepare call, never left to the
zero fill. A lock shared by a whole module is a static `SRWLOCK` set to
`SRWLOCK_INIT`.

`[lock]` on a function: all locking happens inside it, so it is safe to call from
any thread at any time. It never applies to `init`/`fini`, to a function with no
lock, or to one that is not thread-safe for another reason - a decode round
belongs to the item's loader thread, a pump pass to the thread running it. A field
keeps `[lock(LOCK)]` or `[lock(PRIVATE("THREAD"))]` to name what guards it.

## Conditional fields

`[valid_if(EXPR)]` marks a field that carries a meaning only while `EXPR` holds.
Every read of it is guarded by that same condition, and every place `EXPR` turns
false fills the field with `DBG_memset(&field, sizeof(field))` - not `= 0`,
`= NULL` or `memset`. A field's own value is never its condition:
`[valid_if(field != 0)]` says nothing, so such a field is written in prose instead.

## Debug enforcement

- `app_assert` on the instance argument: a call on an unowned object trips
  immediately.
- `DBG_memset` at the end of every `<name>_fini` fills the instance with `0xCC`
  (no-op in non-test builds), so a later read of a pointer, `BOOL`, handle or
  size crashes or yields an obviously wrong value instead of quietly working.

Because of that fill, a `fini` need not zero or `NULL` out fields it released —
releasing is enough; the garbage is the end state. Storage reused after a `fini`
must be re-initialized.
