## Phase 41 — Complete PSD/PSB layer support

**Goal:** Any `.psd` or `.psb` file opens, whatever its colour mode, bit depth or layer
kind, and every layer it holds can be toggled on and off.

**Extra requirements**

- The features listed as not handled in `doc/decoders/psd.md` are implemented.
- An embedded thumbnail is shown while the file is loading when no full pre-raster is
  present.
- The pre-built raster (the flattened composite) is shown as the thumbnail while loading,
  and as the final picture when the file carries no layer information.
- The per-layer composite supports every format and kind a layer can take, including the
  per-layer visibility toggles.
- `libopenpsd` may be patched where it cannot do this, but such patches stay minimal.
- Functionality the app cannot use, and that does not affect the final composite, can be
  ignored.

**Tests**

- `T41.1 <name>` — <observable assertion>. <!-- TODO: Implementer must fill -->

**Commit.**
