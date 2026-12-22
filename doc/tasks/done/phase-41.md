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

- `T41.1` — a raster mask trims its layer
- `T41.2` — a mask default fills outside its rectangle
- `T41.3` — an inverted mask keeps the outside
- `T41.4` — a disabled mask paints the whole layer
- `T41.5` — a vector mask clips its layer
- `T41.6` — a clipped layer covers only its base
- `T41.7` — blending ranges remap the red channel
- `T41.8` — a group opacity dims the layers inside it
- `T41.9` — a solid-colour record paints and toggles
- `T41.10` — a 16-bit layer decodes
- `T41.11` — a 32-bit layer decodes
- `T41.12` — grayscale and bitmap files decode
- `T41.13` — indexed, CMYK, Lab and multichannel decode
- `T41.14` — a masked psb layer toggles
- `T41.15` — the embedded thumbnail is the preview
- `T41.16` — the flattened composite wins the thumbnail
- `T41.17` — the band toggles a masked psd layer

**Commit.**
