# Key bindings

There is a default binding of keys to commands that is defined in the Scintilla source in the file `KeyMap.cxx` by the constant `KeyMap::MapDefault[]`. This table maps key definitions to `SCI_*` messages with no parameters (mostly the [keyboard commands](KeyboardCommands.md#KeyboardCommands) discussed above, but any Scintilla command that has no arguments can be mapped). You can change the mapping to suit your own requirements.

[`SCI_ASSIGNCMDKEY(int keyDefinition, int sciCommand)`](#SCI_ASSIGNCMDKEY) \
[`SCI_CLEARCMDKEY(int keyDefinition)`](#SCI_CLEARCMDKEY) \
[`SCI_CLEARALLCMDKEYS`](#SCI_CLEARALLCMDKEYS) \
[`SCI_NULL`](#SCI_NULL)

**keyDefinition** \
A key definition contains the key code in the low 16-bits and the key modifiers in the high 16-bits. To combine `keyCode` and `keyMod` set: \
\
`keyDefinition = keyCode + (keyMod << 16)`

The key code is a visible or control character or a key from the `SCK_*` enumeration, which contains: \
`SCK_ADD`, `SCK_BACK`, `SCK_DELETE`, `SCK_DIVIDE`, `SCK_DOWN`, `SCK_END`, `SCK_ESCAPE`, `SCK_HOME`, `SCK_INSERT`, `SCK_LEFT`, `SCK_MENU`, `SCK_NEXT` (Page Down), `SCK_PRIOR` (Page Up), `SCK_RETURN`, `SCK_RIGHT`, `SCK_RWIN`, `SCK_SUBTRACT`, `SCK_TAB`, `SCK_UP`, and `SCK_WIN`.

The modifiers are a combination of zero or more of `SCMOD_ALT`, `SCMOD_CTRL`, `SCMOD_SHIFT`, `SCMOD_META`, and `SCMOD_SUPER`. On macOS, the Command key is mapped to `SCMOD_CTRL` and the Control key to `SCMOD_META`. `SCMOD_SUPER` is only available on GTK which is commonly the Windows key. If you are building a table, you might want to use `SCMOD_NORM`, which has the value 0, to mean no modifiers.

On Win32, the numeric keypad with Alt pressed can be used to enter characters by number. This can produce unexpected results in non-numlock mode when function keys are assigned so potentially problematic keys are ignored. For example, setting `SCMOD_ALT`,`SCK_UP` will only be active for the Up key on the main cursor keys, not the numeric keypad.

**SCI_ASSIGNCMDKEY(int [keyDefinition](#keyDefinition), int sciCommand)** \
This assigns the given key definition to a Scintilla command identified by `sciCommand`. `sciCommand` can be any `SCI_*` command that has no arguments.

**SCI_CLEARCMDKEY(int [keyDefinition](#keyDefinition))** \
This makes the given key definition do nothing by assigning the action `SCI_NULL` to it.

**SCI_CLEARALLCMDKEYS** \
This command removes all keyboard command mapping by setting an empty mapping table.

**SCI_NULL** \
The `SCI_NULL` does nothing and is the value assigned to keys that perform no action. SCI_NULL ensures that keys do not propagate to the parent window as that may cause focus to move. If you want the standard platform behaviour use the constant 0 instead.
