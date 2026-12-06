# Multiple views

A Scintilla window and the document that it displays are separate entities. When you create a new window, you also create a new, empty document. Each document has a reference count that is initially set to 1. The document also has a list of the Scintilla windows that are linked to it so when any window changes the document, all other windows in which it appears are notified to cause them to update. The system is arranged in this way so that you can work with many documents in a single Scintilla window and so you can display a single document in multiple windows (for use with splitter windows).

These messages use `pointer` returns and arguments to refer to documents. They point to [IDocumentEditable](#IDocumentEditable) objects inside Scintilla. The `IDocumentEditable` interface is provisional and may change. Client code can call `IDocumentEditable` methods. Clients may just treat these as opaque `void*` values that are received from and passed to Scintilla without dereferencing.

[`SCI_GETDOCPOINTER → pointer`](#SCI_GETDOCPOINTER) \
[`SCI_SETDOCPOINTER(<unused>, pointer doc)`](#SCI_SETDOCPOINTER) \
[`SCI_CREATEDOCUMENT(position bytes, int documentOptions) → pointer`](#SCI_CREATEDOCUMENT) \
[`SCI_ADDREFDOCUMENT(<unused>, pointer doc)`](#SCI_ADDREFDOCUMENT) \
[`SCI_RELEASEDOCUMENT(<unused>, pointer doc)`](#SCI_RELEASEDOCUMENT) \
[`SCI_GETDOCUMENTOPTIONS → int`](#SCI_GETDOCUMENTOPTIONS)

**SCI_GETDOCPOINTER → pointer** \
This returns a pointer to the document currently in use by the window. It has no other effect.

**SCI_SETDOCPOINTER(<unused>, pointer doc)** \
This message does the following: \
1. It removes the current window from the list held by the current document. \
2. It reduces the reference count of the current document by 1. \
3. If the reference count reaches 0, the document is deleted. \
4. `doc` is set as the new document for the window. \
5. If `doc` was 0, a new, empty document is created and attached to the window. \
6. If `doc` was not 0, its reference count is increased by 1.

**SCI_CREATEDOCUMENT(position bytes, int documentOptions) → pointer** \
This message creates a new, empty document and returns a pointer to it. This document is not selected into the editor and starts with a reference count of 1. This means that you have ownership of it and must either reduce its reference count by 1 after using `SCI_SETDOCPOINTER` so that the Scintilla window owns it or you must make sure that you reduce the reference count by 1 with `SCI_RELEASEDOCUMENT` before you close the application to avoid memory leaks. The `bytes` argument determines the initial memory allocation for the document as it is more efficient to allocate once rather than rely on the buffer growing as data is added. If `SCI_CREATEDOCUMENT` fails then 0 is returned.

The `documentOptions` argument chooses between different document capabilities which affect memory allocation and performance with `SC_DOCUMENTOPTION_DEFAULT` (0) choosing standard options. `SC_DOCUMENTOPTION_STYLES_NONE` (0x1) stops allocation of memory to style characters which saves significant memory, often 40% with the whole document treated as being style 0. Lexers may still produce visual styling by using indicators. `SC_DOCUMENTOPTION_TEXT_LARGE` (0x100) accommodates documents larger than 2 GigaBytes in 64-bit executables.

With `SC_DOCUMENTOPTION_STYLES_NONE`, lexers are still active and may display indicators. Some may produce folding information although most require lexical styles to correctly determine folding. Its often more efficient to set the null lexer `NULL` so no lexer is run.

For many applications lexing documents larger than 4GB will be too sluggish so `SC_DOCUMENTOPTION_STYLES_NONE` and the null lexer `"null"` can be used. Another approach is to turn on idle styling with [`SCI_SETIDLESTYLING`](Styling.md#SCI_SETIDLESTYLING).

| Symbol | Value | Effect |
|---|---|---|
| SC_DOCUMENTOPTION_DEFAULT | 0 | Standard behaviour |
| SC_DOCUMENTOPTION_STYLES_NONE | 0x1 | Stop allocation of memory for styles and treat all text as style 0. |
| SC_DOCUMENTOPTION_TEXT_LARGE | 0x100 | Allow document to be larger than 2 GB. |

**SCI_ADDREFDOCUMENT(<unused>, pointer doc)** \
This increases the reference count of a document by 1. If you want to replace the current document in the Scintilla window and take ownership of the current document, for example if you are editing many documents in one window, do the following: \
1. Use `SCI_GETDOCPOINTER` to get a pointer to the document, `doc`. \
2. Use `SCI_ADDREFDOCUMENT(0, doc)` to increment the reference count. \
3. Use `SCI_SETDOCPOINTER(0, docNew)` to set a different document or `SCI_SETDOCPOINTER(0, 0)` to set a new, empty document.

**SCI_RELEASEDOCUMENT(<unused>, pointer doc)** \
This message reduces the reference count of the document identified by `doc`. doc must be the result of `SCI_GETDOCPOINTER` or `SCI_CREATEDOCUMENT` and must point at a document that still exists. If you call this on a document with a reference count of 1 that is still attached to a Scintilla window, bad things will happen. To keep the world spinning in its orbit you must balance each call to `SCI_CREATEDOCUMENT` or `SCI_ADDREFDOCUMENT` with a call to `SCI_RELEASEDOCUMENT`.

**SCI_GETDOCUMENTOPTIONS → int** \
Returns the options that were used to create the document.
