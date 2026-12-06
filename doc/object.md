# Objects

Every subsystem that holds state is an object: one struct, one set of functions
named after it, one owner of its storage.

## Naming

| what | name | storage |
|---|---|---|
| type | `Clock`, `Render`, `MediaSplit` | the struct the object is |
| prepare | `<name>_init(<Name>* self, …)` | caller-supplied storage |
| prepare, heap | `<name>_create(…)` → `<Name>*` | heap, returned |
| end | `<name>_fini(<Name>* self)` | caller-supplied storage |
| end, heap | `<name>_destroy(<Name>* self)` | `free`s the object itself |
| anything else | `<name>_…` | `clock_resume`, `media_kind` |
| harness only | `test_<name>_…` | exists solely for the self-test suite |

- The instance is always the first argument.
- A release that happens in the middle of a lifetime is `<name>_clear`
  (`split_clear`, `media_clear`): the object goes on living.
- A `<name>_fini`/`<name>_destroy` is the last call on that instance. Reuse
  requires a fresh `<name>_init`/`<name>_create`.
- An instance is finished exactly once. A prepare call that fails does not
  `fini` itself; it leaves the storage in a state the owner's single `fini` can
  release.
- Releasing what an object owns while it goes on living is `<name>_clear`
  (`split_clear`, `media_refine_release`, `image_clear`), never `<name>_fini`.

## Fields

Every private field of an object starts with `_`. Nobody outside the source file
that defines the object may read or write one (the self-test suite is the
exception). Where applicable, a field carries a data-design comment stating what
holds for its whole lifetime.

A comment that is not true for the whole lifetime is not a design comment:
states before `init`, during `fini` and after it do not count.

## The self argument

No object function is ever called with a `NULL` instance. Every entry point
states it up front:

```c
void clock_resume(Clock* clock)
{
    app_assert(clock != NULL);
    …
}
```

Deciding whether an object exists at all is the caller's job, done before the
call (`if (item && media_is_animated(item)) …`), never inside the object.

## Lifetime

1. `<name>_init`/`<name>_create` prepares the instance.
2. Every other call works on it.
3. `<name>_fini`/`<name>_destroy` releases every `[owned]` resource and ends the
   instance. Nothing touches it afterwards.

An object embedded in another one (`Render::_pipeline`, `Media::_loader`) is
prepared by the enclosing object's init and finished by its fini.

## Locks

A lock an object owns is initialized where the object is prepared, never left to
the zero fill:

```c
bool vieworder_init(ViewOrder* order, Window* owner_window)
{
    memset(order, 0, sizeof(ViewOrder));
    InitializeSRWLock(&order->_lock);
    ...
}
```

A lock shared by a whole module is a static `SRWLOCK` set to `SRWLOCK_INIT`.

## Debug enforcement

Two mechanisms make a broken lifetime fail loudly in the test build:

- **`app_assert`** on the instance argument: a call on an object nobody owns
  trips immediately.
- **`DBG_memset`** at the very end of every `<name>_fini`:

  ```c
  void clock_fini(Clock* clock)
  {
      clock_pause(clock);
      DBG_memset(clock, sizeof(Clock));
  }
  ```

  It fills the instance with `0xCC` (a no-op in builds without the test suite),
  so any later read of a pointer field, a `BOOL`, a handle or a size crashes or
  produces an obviously wrong value instead of quietly carrying on.

Because of that fill, a `fini` has no reason to zero or `NULL`-out fields it
has released: releasing is enough, the garbage is the end state. A `fini` that
is followed by a reuse of the same storage must be followed by a fresh
`<name>_init`.
