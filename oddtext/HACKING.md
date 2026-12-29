# Hacking on Oddtext

Oddtext is a structure-first OpenDocument word processor. The ODT package is
not an import format that we translate into a private file format: it is the
source of truth. Preserve what we cannot safely edit.

## Where to start

- `main.c` parses arguments and dispatches either the interactive editor or a
  command-line operation. The program uses the POSIX/ANSI terminal interface
  directly; the application does not link to ncurses or a GUI toolkit.
- `oddtext.h` describes the document, glyph, inline path, style, XML index and
  logical table structures. `../common/buffer.c` implements allocation,
  buffer and UTF-8 primitives; `util.c` retains document-specific helpers.
- `package.c` loads and saves the ODT ZIP package using Info-ZIP tools, and
  handles text import/export. `../common/zip.c` contains shared ZIP helpers. `recovery.c` manages recovery session files.
- `../common/xmlparse.c` implements the bounded native XML scanner. `tree.c` constructs
  the index and performs lexical XML replacements; `structure.c` implements
  guarded list, table and XML-tree operations. `table.c` maps logical cells.
  Merge/split validates explicit grid occupancy and patches only cell
  containers; the table formatting dialog clones local table-family styles
  through tree.c, leaving all unrelated cell and style references intact.
  Column widths isolate the logical selected column in a repeated
  declaration (or insert missing declarations) before cloning its style.
  Numbering changes patch native list attributes and assign an XML ID to
  a predecessor when necessary; projection tracks completed list counters.
- `document.c` projects the XML into blocks and glyphs for interactive editing
  and assembles content.xml when saving. `format.c` resolves named/default/
  automatic styles and constructs style changes.
- `editor.c` contains terminal input and painting, navigation, editing,
  revision history and dialogs. Its section comments identify the main areas.
  Multi-field forms use FormField (owned staged Buf, UTF-8 caret, optional
  choice list or protected flag), form_run and caller-specific validators.
  Changes are committed by callers as a single document/style revision;
  most validators do not mutate document state. Style creation validates
  by creating a revision only on success, then records its undo entry.
  `ui.c` and `ui.h` define commands, bindings, themes and preferences.
  `filelist.c` implements bounded directory listings for the file chooser.
- `postscript.c` performs independent, proportional-font page layout and emits
  Level 2 PostScript (Level 3 for embedded PNGs). `psmetrics.h` contains
  the standard font width tables. It is independent of terminal wrapping.
  Paragraphs use a temporary line plan for widow/orphan, keep and footnote
  constraints; page furniture and table cell layout remain nonpaginating.
  Its table renderer validates the logical `TableMap`, measures anchor
  cells with the paragraph engine, and paginates groups of rows connected
  by vertical spans. Covered slots never paint their own borders.
  Oddtext's own contents index is rendered by a two-pass body layout:
  heading page positions are collected during a sink pass, and the
  fixed-width page-number reserve keeps wrapping stable on the real pass.
  Tables and notes therefore participate in the same pagination.
- `psimage.c` inspects and forwards bounded embedded PNG/JPEG data to
  native PostScript image filters; it never invokes a decoder or network tool.
  It accepts both Pictures/ package members and native inline binary-data.
  `imageedit.c` writes bounded base64 data, edits simple frame attributes
  lexically, and reuses the ordinary XML revision path for image undo/recovery.
  The heading lookahead calls the same table/picture planning paths as
  printing, but without emitting output. Figure captions are ordinary
  adjacent paragraphs using a named style; creating the style and inserting
  the caption shares one history transaction. Picture planning includes
  the caption height when both can fit on a page.
- `clipboard.c` serializes a bounded flat native ODF text fragment, publishes
  it atomically inside a private directory, validates before projection,
  and recreates styles through `style_transfer` in format.c. No Doc-local
  glyph path or style identity crosses the process boundary. The editor
  reuses its normal paste, deletion and undo mechanisms.
- `tabs.c` parses and emits the supported native ODF tab-stop subset. The
  style index retains a synthetic property for inspector display; its value
  is always serialized as nested ODF elements, never as a private attribute.
- `spell.c` loads bounded local word lists into a packed dictionary and builds
  sorted lookup indexes. The editor owns the spell session and reuses its
  ordinary style-preserving replace and undo mechanisms.
- `print.c` provides optional external printing, preview and PDF conversion
  using a private temporary file and argv-based child execution, not a shell.
  Preview uses a detached helper and a close-on-exec launch-status pipe:
  the editor returns after exec, the helper reaps the viewer and unlinks
  the temporary snapshot. Print and PDF conversion remain synchronous.

## Data and lifetime conventions

A `Buf` owns its dynamically allocated byte array `s`; `n` is the number of
bytes, excluding the NUL terminator, and `cap` is allocated capacity. A zeroed
buffer can be passed to `add`, `str` and `fmt`. Free the buffer when finished,
unless an operation explicitly takes ownership. `xn` and `xs` return allocated
copies. The `xmalloc`/`xrealloc` helpers terminate on allocation failure.

`Doc` owns the source and style revision lists, the projected `Block` array,
the inline path table and the style/font indexes. Many compact count/capacity
pairs (`n`/`cap`, `np`/`cp`, `ns`/`cs`, etc.) remain in these internal structs.
Do not retain pointers into arrays across operations that may reallocate them.

A `Block` represents a projected part of the document, usually a paragraph.
Its glyph offsets count Unicode code points, not UTF-8 bytes or screen columns.
A `Glyph` contains a code point and an inline `Path` index. Paths encode
nested markup; path zero is the empty path, and an atomic path represents an
opaque original XML object. Do not split the glyph projection of an atom or
serialize its placeholder as actual document text.

`XmlTree` indexes expanded XML names and original lexical byte ranges. XML
node indices are valid for the tree that produced them, not necessarily for
another tree or a later source revision. `NO_NODE` is the absent-index sentinel.
`tree_free` frees the index and its storage. The source revision must be
preserved separately from temporary working trees.

In the editor, `Pos.b` is a block index and `Pos.p` is a glyph offset.
`Line` describes visual wrapping only. Screen folds and the outline pane are
view state, not document structure. Undo snapshots own copies of projected
blocks and retain source, style and metadata revision indices.

## Editing rules

Ordinary text changes update the projection and mark affected blocks dirty.
The serializer retains original source ranges wherever possible. Structural
operations build a replacement XML buffer rather than rewriting every node.
Use `commit_structure` for interactive structural changes; it captures an
undo snapshot and dispatches to the appropriate revision operation. A successful
`doc_rebase`, `doc_style_revision` or `doc_meta_revision` takes ownership of the
replacement buffer. On failure the caller must dispose of it.

Paragraph formatting of a selection uses a preflight snapshot: apply the
property once per distinct source style, reuse the resulting automatic style
within the range, and restore the projection on failure. Generated but unused
definitions do not serialize. Reset passes a NULL value to style edits: the
selected local attribute (or tab-set child) is removed lexically, not set to a
default. Inline reset remaps automatic layers without discarding named layers.
For shared styles, display-name edits preserve the XML identifier; deletion
adds a versioned tombstone in the style index. Lookup must stop at the newest
active record, including a tombstone, and never revive an older definition
unless history is undone. Deletion checks the assembled XML, including
references from other definitions, not merely the visible paragraph projection.

Do not confuse the source XML, projected glyphs, terminal rows and printable
lines. A display-only change must not affect the saved document. A lossy
text or PostScript export must not change the active document identity or
saved revision. Save As must not silently overwrite an unrelated file.

Preserve unfamiliar namespaces, attributes, styles and ZIP members. If a
structural edit cannot be proved safe within the supported subset, refuse it
with a diagnostic. Canonicalization is an explicit operation, not a side
effect of loading a document.

## Coding conventions

Use portable C with GNU89 compiler mode, keeping the 486/GCC 2.95 target in
mind. Declare local variables at the start of their scope, use `/* ... */`
comments, and do not introduce new dependencies without a clear reason. The
existing code uses a small number of GNU/POSIX extensions; GNU89 is not strict
ISO C90. Use four spaces for indentation, function opening braces on their
own line, and names that express the role of a value. Conventional short loop
indices and coordinates are fine. Comment ownership, invariants, limits and
non-obvious behaviour rather than narrating every line.

## Building and testing

```
make
make test
make clean
make LDFLAGS=-static
```

The tests require Python 3 and pexpect on the development machine. The native
XML probe is compared with Expat as a development-only reference; neither is
linked into the application. For a printable smoke test:

```
./oddtext --check DESIGN.odt
./oddtext --postscript DESIGN.odt > /tmp/design.ps
gs -q -dBATCH -dNOPAUSE -sDEVICE=nullpage /tmp/design.ps
```

Keep behaviour-changing fixes separate from readability-only changes. Test
ordinary documents, deliberately complicated ODT files, and real terminal
interaction before relaxing any structural guard. Modern builds do not replace
actual testing on the target 486 or visual round-trip testing in LibreOffice.

`export.c` builds semantic HTML/Markdown from live projected blocks. It never mutates the document; use explicit escaping, a link-scheme allowlist and table-map validation. Keep unsupported structures visible through warnings.

`diagnostics.c` examines serialized live content/styles; reference counts are heuristic review candidates, never deletion proofs. `struct_canonicalize` accepts NULL output for a read-only dry run. Automatic clone reuse is lexical and restricted to simple local definitions.
