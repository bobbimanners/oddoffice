# Oddsheet 0.9pl9

Oddsheet is a small native OpenDocument Spreadsheet (ODS) editor for the
terminal. This is an early native editor, rather than a finished Calc
replacement. It uses ordinary ODS workbooks, including their stored formulas,
not an internal spreadsheet format or an import/export conversion.

## Getting started

From the repository root, `make oddsheet`, then:

```sh
./oddsheet/oddsheet budget.ods
# Or start with an untitled workbook:
./oddsheet/oddsheet
```

If the file doesn't exist, it starts a blank workbook. With no filename,
the first save asks for one. Nothing is written
until you save. Use a copy of any important existing workbook while evaluating
this early release.

| Key | Action |
| --- | --- |
| Arrow keys, Tab | Move around the grid |
| Printable text | Replace the selected cell (Enter commits, Esc cancels) |
| F2 or Enter | Edit the selected cell's current input |
| Delete | Clear the active cell |
| Alt-; / Alt-F/E/N/M/V/A/O/H | Menu bar (arrows, mnemonics, Enter, Esc) |
| F1 / Alt-? | Using Oddsheet |
| Ctrl+K, then arrows / Shift+arrows | Select a rectangular range; Esc cancels |
| Ctrl+C | Copy values (not formulas or formatting) |
| Ctrl+F / F3 | Find text (Edit > Copy formulas copies formulas) |
| Alt+J / F6 | Find next |
| Ctrl+V | Paste at active cell; undo as one operation |
| Ctrl+W | Resize active column (3–200 terminal characters) |
| Ctrl+L | Refresh display |
| Ctrl+G | Go to a cell address, e.g. `D25` |
| PgUp / PgDn | Previous / next worksheet |
| Ctrl+N | New workbook (Insert/Sheet > New worksheet adds a sheet) |
| Ctrl+O | Open workbook |
| Alt+W / F8 | Save as a new file |
| Alt+Y | Choose worksheet |
| Ctrl+A | Select used cell rectangle |
| Ctrl+Z / Ctrl+Y | Undo / redo (bounded XML snapshots) |
| Ctrl+S | Save the ODS file |
| Ctrl+Q | Quit, with a save/discard/cancel prompt when dirty |

The third line displays the address and underlying input of the selected
cell. Formula results appear in the grid. A `~` before a result means Oddsheet
cannot evaluate that formula and is displaying the old cached value. **That
value may be stale; do not use it for decisions without recalculating in a
fully capable spreadsheet application.**

Numeric inputs are stored as actual numeric cells, text as string cells. A
leading apostrophe forces text (e.g. `'001`). Begin an expression with `=`.

### Formulas

The initial numeric subset understands local A1 references, absolute
references such as `$A$1`, rectangular ranges, parentheses, unary signs,
`+ - * / ^ %`, and `SUM`, `AVERAGE`, `MIN`, `MAX`, `COUNT`, `IF`, `ABS`, and `ROUND`. Numeric comparisons (`=`, `<>`, `<`, `>`, `<=`, `>=`) return 0 or 1; IF evaluates only its selected branch. Arguments may be
separated by commas or semicolons; numeric input uses a decimal point.
For example:

```
=A1*B1
=SUM(B2:B12)
=AVERAGE(B2:B12)
=($A$1+2)*10
=IF(A1>0;ROUND(A1/3;2);0)
=[$Sheet1.A1]*2
=SUM([$Sheet1.A1:.A10])
=[$'Other sheet'.B2]
```

Explicit cross-sheet references use bracketed OpenFormula notation; quote sheet names containing spaces, and double embedded apostrophes. Three-dimensional ranges are not supported.

Formula dependencies are evaluated lazily and memoised until the next edit.
Cycles and division by zero are reported. Oddsheet stores A1 input as proper
OpenFormula references in the ODS XML and refreshes supported numeric caches
before saving. Unsupported imported formulas remain in their original form;
saving reports a warning if unsupported caches may be stale. The formula
language is deliberately a subset, not a complete OpenFormula implementation.

### Batch mode

The same native model is accessible without a terminal. For example, create a
small workbook from a shell (choose a new filename):

```sh
./oddsheet/oddsheet demo.ods \
  --set A1 Item --set B1 Cost \
  --set A2 Electricity --set B2 85 \
  --set A3 Internet --set B3 70 \
  --set A4 Total --set B4 '=SUM(B2:B3)' \
  --get B4 --save
```

This prints `155` and saves an ordinary ODS file. Open it interactively or in
Calc. Other batch commands include `--add-sheet NAME`, `--sheet NAME`,
`--list-sheets`, and `--get A1`. Commands are executed left to right. A batch
invocation does not save changes unless `--save` is supplied.

## Interoperability and limitations

The original package is copied and `content.xml` is replaced. `styles.xml`
is also replaced if common named styles have been edited. Other package
members are retained. Inside
`content.xml`, edits patch the selected row/cell and preserve unrelated lexical
XML. Repeated blank rows and cells are split only when needed; a blank region
is represented as a run, not a rectangular array. The XML index is rebuilt
following an edit; performance on very large occupied sheets has not been
optimised. The prototype accepts coordinates up to XFD1048576 without
preallocating the grid, subject to the shared XML parser's limits.

Complex cells (rich paragraphs, merges, percentages, currencies,
protected cells, etc.) are displayed where possible but are read-only. Repeated
formula rows/cells are not evaluated or split. Cell-level bold, italic, approximate ANSI colours and horizontal alignment
are read from ODF styles (including parent styles and row/column defaults).
Column widths are mapped to terminal cells at seven points per character;
left-aligned plain text can overflow into empty, uncoloured cells. Row heights,
wrapping, merged display, inline rich-text rendering and number formats remain
limited or unimplemented. Ctrl+W creates a native automatic column style,
leaving other columns sharing the old style unchanged. Resizing columns
with non-local styles or no explicit width in an existing style is refused.
The clipboard accepts at most 256 cells. Ctrl+C copies values; Edit > Copy formulas
copies supported formulas and relocates relative row and column references
on paste, respecting absolute coordinates. Formatting is not copied. Formula
copy requires a successfully evaluated source formula; out-of-grid references
and cross-sheet pastes involving explicitly relative named-sheet references
are refused rather than silently altered. Complex destination cells are
protected and a failed paste is rolled back. Charts and a comprehensive style editor are not implemented. Later releases below describe number-format editing and printing. Some unsupported
formulas can be entered for another application to calculate, but Oddsheet
cannot validate the complete grammar or recalculate them. See later releases below for recovery-file support; save regularly. Signed packages are refused, symlinks are not followed,
and externally modified originals are not overwritten.

Native ODS creation and round-trip editing have been checked with LibreOffice
Calc on current Linux. Build with `make`; tests with `make test` (Python 3 and
pexpect). The 486 remains a target, but has not yet been tested.

### Version 0.4

The menu bar follows Oddtext mnemonics (Alt-A opens Sheet). The bottom bar lists the active sheet and other sheets as space permits. Sheet > Choose sheet accepts a name or a one-based index. Imported simple numeric, currency and percentage data styles are rendered in the grid, including calculated values, fixed decimals and grouping. Complex formats fall back to the existing display. Dates, format editing, structural editing and freeze panes are not yet implemented. Batch --get continues to report the underlying result.

### Version 0.5

Native ODF dates, local date-times, time durations and Boolean values can be
used in numeric expressions. Dates honour the workbook null-date (default
1899-12-30). Enter ISO dates (YYYY-MM-DD) or local ISO date-times; prefix an
apostrophe to keep them as text. Simple date cells can be edited or copied.
DATE, TODAY, YEAR, MONTH, DAY, AND, OR, NOT, TRUE and FALSE are supported
for scalar arguments. Simple date/time styles are displayed in English;
locale-specific, timezone, fractional-second and elaborate elapsed-time
formats are not implemented. Formula results remain numeric serials unless
formatted. Existing typed date formula caches and numeric caches for failed
calculations are preserved on save with a warning. TODAY is evaluated on
recalculation, not continuously. Structural editing remains outstanding.

### Version 0.5pl1

- Accept imported infix `AND` and `OR` expressions, with comparison precedence.
- Support `ISBLANK` for individual cell references, including styled empty cells.
- Regression test for nested date-range conditions and long whitespace runs.

### Version 0.6

Use Insert > Insert row or Insert column to insert before the cursor. Edit >
Delete row or Delete column removes the current row or column after a
confirmation. Each operation is a single undoable edit. Selection is cleared
and the clipboard discarded after a structural change so old formula offsets
cannot accidentally be reused. Batch mode accepts `--insert-row A1`,
`--delete-row A1`, `--insert-column A1` and `--delete-column A1` (the
address supplies the row or column on the active worksheet).

All recognised cell references across the workbook are relocated, even if
absolute. Insertions inside ranges expand them; deletions contract them;
references to removed individual cells become #REF!. Repeated row and cell
runs remain compressed. The edit is transactional and refuses unsupported
formula syntax (including dynamic references), repeated formulas, merged or
matrix cells on the affected sheet, protected sheets, and unsupported
address-bearing metadata in content.xml. Simple database ranges can be
relocated for row operations; changes to database column ranges are refused
to protect sort/filter fields. Column definitions move with cells. Inserted
rows and cells use default formatting. At the sheet boundary, nonempty
cells are protected from truncation. Interactive edits are limited to
workbooks within the existing 4 MiB undo budget.

The editor does not yet support shifting individual cells, sheet rename,
deletion or reordering, arbitrary embedded charts or external references,
or adjustment of application-specific settings stored outside content.xml.
Continue to work on copies of important workbooks. Matching cached numerical
results no longer cause an unnecessary stale-cache warning just because the
cell is read-only; unmatched complex caches still generate a warning.

### Version 0.7 — cell styles and formatting

Use Alt-M to open Format. Select a rectangular range with Ctrl-K or
Shift+arrows before applying formatting, or leave the cursor on a single
cell. Bold and italic toggle according to the active cell; the resulting
property is applied throughout the range. Formatting is one undoable edit.

The Alignment, Number format, Colour and Properties commands accept
these specifications (also usable in batch mode):

| Specification | Effect |
| --- | --- |
| `bold`, `normal`, `italic`, `roman` | Font weight and slant |
| `left`, `right`, `center` | Horizontal alignment |
| `fg=#RRGGBB`, `bg=#RRGGBB`, `bg=transparent` | Colours |
| `number=2`, `currency=2`, `percent=1` | Fixed decimal precision (0–15); currency is CAD/$ |
| `date` | ISO date display |
| `wrap`, `nowrap`, `border`, `no-border` | Native wrap and border properties (not fully rendered in the terminal) |
| `style=NAME` | Apply an existing cell style by its internal ODF name |
| `style=` | Remove the explicit cell style and inherit row/column/default formatting |

`--list-styles` lists the internal cell style names; `--format A1:B4 bold`
formats a range in batch mode. Use `--save` to persist it. Existing styles
are not globally changed: direct formatting clones a local automatic style
or derives from a named style, preserving other properties. Cells sharing
an effective style within a range share the generated definition. The
range limit was 256 cells before 0.8pl2; see compressed range formatting below.
Conditional styles, unusual non-local automatic styles, and full named-style
creation/editing are not supported. Old automatic definitions are retained.

Edit > Copy formatted cells copies simple values and supported formulas
with their effective cell style references, within the same workbook.
Paste adjusts relative formula references as usual. For unstyled source
cells, the destination inherits its own defaults. Rich text and unsupported
formula values are refused in this mode. This is not a byte-for-byte copy
of all cell metadata or typed currency attributes. Undo/redo clears this
clipboard to avoid stale style references. Plain currency and percentage
cells can now be edited, retaining their native value type for numeric edits.

### Version 0.7pl1 — row heights, wrapping and named styles

Format > Row height sets the current row to `auto` or 1–100 terminal lines.
Oddsheet approximates physical row height using 15 points per terminal line.
Imported row styles are honoured; optimal-height rows grow to fit wrapped
text and explicit paragraph/line breaks (up to 100 terminal lines). Fixed
height rows clip their contents. A row taller than the viewport is shown
from its top; scrolling within such a cell is not yet implemented.
Resizing one row splits repeated runs without changing other rows. Unusual
non-local row styles and repeated complex/formula rows are protected.
Use Format > Properties > `wrap` or `nowrap` to change wrapping.
Complex imported multiline cells are still protected from text editing.

Format > New named style creates a common ODF cell style. Enter an internal
name (letters, digits, underscores and hyphens; start with a letter or
underscore) and optionally a named parent. Format > Edit named style lets
you choose a style and change one formatting property using the same
specifications as direct cell formatting (including number formats).
All cells inheriting the changed property update immediately; local
overrides still take precedence. Format > Choose named style applies a
style to the active cell or selection. The older Apply existing style
command accepts an internal name, including automatic styles.

Named style definitions and their number styles reside in `styles.xml`
and are included in undo/redo and atomic saving. Style renaming, deletion,
reparenting and conditional style editing are not implemented. Undo history
now counts both XML parts towards the existing 4 MiB per-history budget.

Batch example (use a new workbook filename):

```sh
oddsheet budget.ods --new-style Money - --edit-style Money currency=2 \
  --new-style Total Money --edit-style Total bold \
  --set B2 1234.5 --format B2 style=Total --row-height B2 2 --save
oddsheet budget.ods --list-named-styles
```

`--row-height A1 auto` restores automatic height. Native cell border
rendering, merged-cell presentation and a full rich-text cell editor
remain outstanding.

### Version 0.8 — navigation and editing ergonomics

Mouse reporting is enabled automatically for xterm-like, screen, tmux and
rxvt terminals. View > Toggle mouse enables or disables it manually. Click
cells, drag to select a rectangle, Shift-click to extend a selection, click
visible worksheet names to switch sheets, or click a menu and then an item.
The wheel moves the active row by three rows. Terminal-native text selection
may require Shift or temporarily disabling mouse reporting. The terminal
mouse mode is restored on exit. Keyboard commands remain available.

Each worksheet remembers its active cell and scroll origin while the workbook
is open. Undo/redo resets these remembered positions. The active worksheet
is always listed first, followed by as many other sheet names as fit.

View > Freeze panes freezes the rows above and columns to the left of the
active cell (choose B2 to freeze row 1 and column A). View > Unfreeze panes
clears this setting. Frozen columns have a vertical separator. If the pane
would leave insufficient screen space, it is temporarily suppressed. Panes
are per sheet, and cleared on structural edits to that sheet
or undo/redo; since 0.9pl2 they persist in a private view-state file.

Edit > Fill down copies the top row of a selected rectangle into its other
rows; Fill right copies the leftmost column into its other columns. Both
relocate supported relative formulas, preserve absolute references and apply
the source cell styles. The operation is undoable as one step, leaves the
clipboard alone, and is cancelled if any cell cannot safely be edited.
The 256-cell and 4 MiB undo limits apply. As with formatted clipboard paste,
this does not clone arbitrary XML metadata or all typed currency attributes.

Edit > Find... searches the stored cell text of the current sheet, starting
after the active cell and wrapping around. Find next repeats the last search.
Search is literal and case-sensitive, works over compressed cell/row runs,
and does not search formula source or freshly recalculated display values.
Edit > Replace... replaces all occurrences of the last search term in
the active plain-text cell. It is undoable and refuses formulas, typed
numbers, dates and complex rich text. There is no workbook-wide Replace All.

Sorting and a shared inter-process clipboard were added in 0.8pl1 (below).

### Version 0.8pl1 — preferences, recovery, sort and shared clipboard

Generate a commented preferences template with:

```sh
oddsheet --default-config > ~/.oddsheetrc
```

`ODDSHEET_CONFIG` can select another file. The syntax follows Oddtext:
`theme = classic` (or `terminal`, `light`/`white`, `amber`, `mono`/`black`),
`mouse = auto` (or `on`, `off`), `autosave = 60` (seconds; 0 disables),
and `bind.save = Ctrl-S, F9`, for example. A binding replaces the default
aliases for that command; the last assignment wins if keys conflict.
Options > Colour theme previews the palettes; Options > Reload preferences
reads the RC file again. The theme does not change document formatting.

Autosave creates private recovery packages under `~/.oddsheet-recovery/`,
not automatic saves to the original workbook. `oddsheet --recoveries` lists
copies and the corresponding original path. Open the recovery package directly
and copy it to a new filename before replacing an original manually. Recovery
copies are removed on successful explicit save or intentional discard; a crash
can leave a copy. Since 0.9pl2 eligible copies trigger a recovery prompt.
Uncommitted text in an active editing prompt is not included in recovery.

Edit > Copy shared values and Paste shared values transfer a rectangle between
Oddsheet processes via a private file under `~/.oddsheet-clipboard/`. Initially values
only (not formula source or style definitions) and at most 256 cells; see 0.9pl2. This
clipboard is distinct from Oddtext's document-fragment clipboard.

Edit > Sort range accepts a one-based key column within the selection,
ascending or descending order and an optional header row. The stable sort
moves simple literal text, numbers and dates together with their effective
cell style, leaving blank keys last. It refuses formula-containing or complex
cells, extra cell metadata and ranges larger than 256 cells. Formula references
outside the selection retain their addresses. The action is undoable.
Batch equivalent: `oddsheet file.ods --sort A1:D20 2 asc header --save`.

### Version 0.8pl2 — whole-axis selection, compressed formatting, database tools

Select a complete row with Alt-R or click its heading. Select a complete
column with Ctrl-Space (Alt-U is an alternative) or click its heading.
Move the cursor, Shift-click, or drag along the headings to extend the
selection; Esc cancels. The status line identifies the selection type.
The new `bind.select-row` and `bind.select-column` settings may be remapped.

Formatting operates on compressed ODF row and cell runs rather than visiting
individual cells. Whole rows and columns, including currently empty cells,
can be styled. Inherited column defaults and existing explicit cell styles
are respected when generating a direct override. Complex repeated structures
that cannot safely be split, merged and matrix cells are protected. XML size,
tree node and undo-memory limits still apply. Copy, paste and fill still have
their existing bounded-area limits.

The sort command now accepts up to eight keys, each with ascending (`a`) or
descending (`d`) order. For example, `2a,1d` sorts on the second column and
then the first. The sort limit is now 8192 cells; sorting is stable and moves
literal currency and percentage values along with their styles. Formulas,
merged cells, complex rich text and additional cell metadata remain protected.
The old `--sort` command still works. New batch syntax:

```sh
oddsheet file.ods --sort-keys A1:D200 2a,1d header --save
```

View > Filter selection applies a single condition to a selected rectangle,
with an optional header row. Operators: `=`, `!=`, `<`, `<=`, `>`, `>=`,
`contains`. Numeric and ISO-date criteria compare typed values; other
criteria compare case-sensitive text. Up to 100000 rows may be filtered.
Non-matching rows are hidden in the terminal view only; this does not create
an ODF database-range filter or change the saved workbook. It is a snapshot,
not automatically reapplied after cell edits. Switching worksheets, undo/redo,
structural edits or View > Clear filter clears it. Filtering clears freeze
panes; multi-row clipboard operations, formatting, sorting and fill are
restricted while filtered, to avoid inadvertently changing hidden records.

### Version 0.8pl3 — typed formulas and function library

The evaluator now distinguishes numeric, text, logical and blank values.
Text results are cached natively in ODS. New functions cover scalar maths,
statistics, text, lookups, conditional aggregates, financial calculations,
date/time extraction and database aggregates. See `functions.c` for the
supported names. Function coverage is a subset, not full OpenFormula.
Criteria support literal comparisons and wildcard equality when explicitly enabled in the workbook (regular expressions remain unsupported).
Case conversion/search is ASCII-oriented; text positions count UTF-8 code
points. Ranges and evaluation work are bounded (100,000 cell visits per
formula); arrays, dynamic references and advanced coercions are not supported.
Use copies of important workbooks while testing the new evaluator.

### Version 0.8pl4 — sister-application interface

Dropdown menus now use box-drawing borders, group separators, padding and
right-aligned configured shortcuts. Menu-bar mnemonics are underlined when
an applicable Alt binding exists. Long menus scroll on short terminals;
separators are not selectable. Mouse hit testing accounts for borders and
separators. Use `borders = auto`, `vt100`, `unicode` or `ascii` in
`~/.oddsheetrc`, matching Oddtext's convention. Options > Line drawing
previews these modes; Enter applies for the session, Esc restores the old
setting. Auto uses DEC graphics on recognised ANSI terminals, and Unicode
or DEC graphics on the Linux console depending on the locale.

Deleting a row or column and quitting a modified workbook now use boxed
confirmation dialogues with Cancel selected by default. Tab/Shift-Tab or
arrows move between buttons; Enter chooses, Esc cancels. O accepts OK,
S saves on quit, and the previous Y (delete) and D (discard) shortcuts
remain available. On exit the application clears its alternate screen
before restoring the original shell screen. Ordinary text-entry prompts
and the existing style picker have not been redesigned in this release.

### Version 0.9 — native PostScript printing

File > Print to PostScript (Ctrl+P, configurable as `bind.print`) exports
 the active worksheet or selection to a new `.ps` file. The default `auto`
 range uses a single native print range if present, otherwise the bounding
 rectangle of nonempty/typed cells. An explicit range overrides it. Printing
 is read-only, includes unsaved edits, and will not overwrite existing files.

Batch mode uses the same renderer:

```sh
oddsheet budget.ods --print-ps budget.ps auto native
oddsheet budget.ods --sheet Expenses --print-ps expenses.ps A1:H60 landscape,fit,grid,repeat-rows=1
```

Print options are comma-separated: `native`, `portrait`, `landscape`,
`fit` (shrink to one page wide, subject to explicit page breaks), `scale=100`
(1–400 percent), `grid`, `headings` (row/column labels), `plain` (no grid or
labels), `repeat-rows=N`, `repeat-cols=N` (leading rows/columns of the print
range). The latter override native contiguous leading print titles. Options
are per export, not saved back into the workbook. Native dimensions, margins,
percentage scaling, manual page breaks, hidden rows/columns, leading print
titles, and simple master-page headers and footers are honoured. Paper defaults
to Letter if no native dimensions exist. Output is paginated vertically and
horizontally. PostScript uses the same base-font width tables as Oddtext,
with Western/WinAnsi encoding, and honours physical cell dimensions, common
number formats, colour, bold/italic, alignment, wrapping and simple borders.
Unrecognised font families fall back to Helvetica; rich-text runs are flattened.

Use `gv file.ps`, `gs file.ps`, `lpr file.ps` or `ps2pdf file.ps` separately
if available. None is needed to generate PostScript. Unsupported print fields,
missing glyphs, clipped text, and too-wide numeric cells (shown as `###`) can
produce warnings. Merged cells, drawings, complex border styles, alternative
first/left page furniture, dynamic date/time/title fields, native fit-to-page
counts and disjoint print ranges are not fully supported. Headers/footers are
single-line projections. Session-local filters are not used by printing;
only native hidden axes are excluded. Export limits: 250,000 cells and 1,000
pages; use an explicit smaller range for huge sparse workbooks. Individual
rows/columns must fit a page. No direct spooler/preview UI, full-workbook batch
print or persistent print-setup editor yet.

### Version 0.9pl1 — formatting completion

Format > Merge cells merges a selection of 2–256 cells, retaining the
upper-left cell as the anchor. The remaining cells must be empty: Oddsheet
will not silently erase populated cells. Format > Unmerge cells operates
on the upper-left anchor. Both commands are undoable. The anchor of a
simple merged range can be edited; covered cells are protected. Native
ODF span attributes and covered cells are retained. Horizontal merged
cells are displayed across contiguous visible columns and printed across
contiguous columns in the same page band. Vertical spanning geometry,
merged-cell borders, and merges crossing viewport or page boundaries
remain partial. Structural insertion/deletion on merged sheets is still
protected. Batch equivalents:

```sh
oddsheet budget.ods --merge A1:C1 --save
oddsheet budget.ods --unmerge A1 --save
```

Plain cells containing a single paragraph with explicit line breaks can
be edited. In the cell input prompt, Ctrl+O inserts a line break (shown as
`|` in the single-line prompt); Enter commits. Multiple styled paragraphs
and rich inline runs remain protected. Format > Properties accepts
`top`, `middle` and `bottom` as native vertical alignment properties,
used in terminal display and PostScript. Basic solid cell borders are
shown with the selected line-drawing character set; horizontal edges
occupy separate display lines without changing the document row height.
Border weights, colours, complex intersections and merged-cell borders
are not fully represented by the terminal.

Format > Rename named style, Reparent named style, and Delete unused
style operate on native common cell styles. Renaming updates supported
references in content.xml and styles.xml; ambiguous style names or unknown
style references are refused. Deletion is allowed only when no recognised
references remain; reparenting rejects inheritance cycles. Both XML parts
participate in undo. Equivalent batch commands:

```sh
oddsheet budget.ods --rename-style Money Amount --save
oddsheet budget.ods --reparent-style Total Amount --save
oddsheet budget.ods --reparent-style Total - --save
oddsheet budget.ods --delete-style Amount --save
```

Menu commands may be bound with `bind.merge`, `bind.unmerge`,
`bind.rename-style`, `bind.reparent-style`, `bind.delete-style`.

### Version 0.9pl2 — workbook management and recovery

Sheet > Rename sheet, Delete sheet and Move sheet manage the current sheet.
The move destination is a one-based position. Renaming rewrites supported
explicit sheet references; deleting turns references to the deleted sheet
into #REF! errors. Unsupported address-bearing structures or formulas may
prevent an operation rather than risk a broken workbook. The final sheet
cannot be deleted. All three operations are undoable.

```sh
oddsheet budget.ods --sheet Expenses --rename-sheet Spending --save
oddsheet budget.ods --sheet Spending --move-sheet 1 --save
oddsheet budget.ods --sheet Spending --delete-sheet --save
```

Bindings: `bind.rename-sheet`, `bind.delete-sheet`, `bind.move-sheet`.

The active worksheet, per-sheet cursor, scroll origin and frozen panes are
saved on normal exit in private files under `~/.oddsheet-views/`. These are
local preferences keyed by workbook path, not changes to the ODS package.
Filters and selections are not persisted.

On opening a workbook, Oddsheet offers to recover the newest eligible
abandoned autosave, with Cancel selected by default. It does not offer
copies from live processes or copies whose original has changed externally.
Accepting recovery restores an unsaved editing session; the original file
is not replaced until an explicit save. Older recovery files remain
accessible via `--recoveries`. Uncommitted input is not autosaved.

Edit > Copy shared formulas and Copy shared formatted cells extend the
private inter-process clipboard; Paste shared cells accepts all three modes,
including the original values-only format. Relative local-sheet references
relocate on paste; absolute references remain fixed. Cross-sheet and external
references are refused in the portable formula modes. Formatted copying
transfers supported effective style properties and number format definitions
with fresh destination style names, not links to source named styles.
Destination defaults may still affect unspecified properties. Complex rich
text and unsupported styles are refused. The 256-cell and 512 KiB clipboard
limits apply. Paste is a single undoable operation.

Bindings: `bind.shared-copy`, `bind.shared-copy-formulas`,
`bind.shared-copy-formatted`, `bind.shared-paste`.

Ordinary command input now uses centred, themed, bordered dialogues on
normal-sized terminals, with a compact footer fallback on small screens.
Cell editing retains the existing input bar.

### Version 0.9pl3 — formula and database extensions

Filter selection accepts up to eight comma-separated relative column indices (e.g. `1,3`), with a separate operator and value for each; all criteria must match. Filters remain session-local. Sorting also accepts simple literal Boolean and time cells, preserving their typed values; formula-containing sorts remain protected.

New functions: EDATE, EOMONTH (1900–9999), DATEVALUE (ISO dates), TIMEVALUE (clock text), ATAN2, GCD, LCM (scalar arguments), EVEN, ODD, ISODD, ISEVEN, CHAR and CODE (printable ASCII), REPLACE, MINIFS, MAXIFS, SUMPRODUCT (equal-sized ranges). Explicit ODF wildcard mode supports `*`, `?`, and `~` escapes in equality criteria and exact lookups, with ASCII case folding. Regex mode remains unsupported for pattern syntax.

### Version 0.9pl4 — merged-cell rendering

The terminal renders text and vertical alignment across vertical merges of
up to 256 rows, using the anchor's style. Horizontal merged widths are
used for automatic row sizing. Adjacent bordered cells have tee junctions
on their horizontal edges. PostScript draws a merge contained within one
page band as a single rectangle, with alignment over the combined height;
covered cells do not paint over the anchor. Selections or page bands cutting
through a merge generate a warning; they do not repeat its contents.
Complex merged borders, viewport clipping, rich-text editing and persistent
page setup remain incomplete.

### Version 0.9pl5 — database tools and terminal responsiveness

- Start Oddsheet with no filename for a new **Untitled** workbook. Save
  (Ctrl-S or Save on exit) prompts for a path, suggesting `untitled.ods`.
  The first save is create-only; an existing file will not be overwritten.
  Cancel or failure leaves the untitled workbook open. Recovery snapshots
  require a filename, so save a new untitled workbook before relying on
  autosave. Existing command-line filenames and batch commands still work.
- Dropdown menus no longer restore the worksheet on each Up/Down key:
  just the old and new highlighted entries are painted. Opening a menu
  highlights its tab without erasing the bar. Changing groups or shrinking
  an overlay restores the grid once; scrolling repaints the overlay.
  Confirmation buttons no longer repaint the worksheet on Tab.
- Stable sorting accepts simple local, evaluatable formulas as keys or
  data cells. Keys use their results before sorting. Formula references
  relocate by the difference in row positions, respecting dollar signs;
  formulas outside the selected rectangle are not rewritten. Complex,
  repeated, unsupported, cross-sheet, error-valued or out-of-bounds
  formula sorts are refused before applying changes. Formula-result order
  can change after relocation if calculations depend on other rows.
- View > Quick filter by cell (`bind.quick-filter`) compares the active
  cell's value with rows in the selection; without a selection it infers
  the contiguous block in that column, retaining the first row as a header.
  Numeric values compare numerically; text compares exactly. Use Clear
  filter to restore all rows. This is not the Calc-style distinct-value
  drop-down.
- An active filter snapshot on the last active worksheet now survives
  closing and reopening a saved workbook, in the private per-workbook
  view state. The saved file identity and content checksum must match.
  Clear filter, sheet switches and structural edits still clear the
  snapshot. Filters remain view-only, not embedded ODF database ranges,
  and are not automatically recalculated as cells change.
- Explicit ODF regular-expression mode now supports POSIX extended
  regex criteria and exact lookups, with case-insensitive matching,
  whole-cell matching by default (respecting the workbook setting),
  a 256-byte pattern limit, and a small compiled-pattern cache.
  Backreferences and ICU-specific extensions are not supported.
- Database statistics: DVAR, DVARP, DSTDEV and DSTDEVP.

### Version 0.9pl6 — File operations, native settings and sister-app polish

- File > New / Open / Save as: same-session workbook switching with
  Save/Discard/Cancel when dirty. Open takes a path to an existing ODS;
  command-line nonexistent filenames still start a new workbook.
  Save as is create-only, retains original package members and switches
  to the saved copy without overwriting another file.
- File > Import CSV imports into a new, undoable worksheet. UTF-8
  comma/semicolon/tab files, BOM, CRLF, quoted multiline fields and doubled
  quotes are supported. Unquoted numeric literals become numbers; quoted
  values, leading zero identifiers and formula-looking text stay text.
  Import is bounded to 4 MiB, 100000 cells and 64 KiB per field.
- Persistent native page setup (paper, orientation, margins, scale,
  grid/headings) and print area. Shared page styles are cloned rather than
  silently changed for other sheets. Fit remains an export option.
- View > Native ODF filter stores a single text or numeric criterion and
  row visibility; Clear native filter removes Oddsheet's own filter.
  Foreign database ranges, preexisting hidden rows and unsafe repeated
  rows or vertical merges are protected. Like session-only filters, native
  filters are snapshots, not live queries. Clear before structural editing.
- Format > Format text span applies bold, italic or underline to part
  of a simple cell; F2 or Edit rich text runs replaces individual safe
  text runs without flattening other spans. Nested/complex markup remains
  protected. Grid and print output still project inline text as plain runs.
- Menus now use underlined command mnemonics and actual configured shortcuts
  with Oddtext's Ctrl-/Alt-/F-key notation. Help offers a scrollable
  Using Oddsheet page, current key bindings and About. Ctrl-A selects the
  used data rectangle; Edit > Find previous searches backwards.
- Default shortcuts aligned with Oddtext: Ctrl-N New workbook, Ctrl-O Open,
  Alt-W/F8 Save as, Ctrl-F/F3 Find, Alt-J/F6 Find next, Alt-= Named styles,
  F1/Alt-? Help and Alt-; menu bar. Choose sheet moves to Alt-Y; Copy
  formulas and New worksheet are menu commands, also bindable in the RC
  file. F2 edits a cell, Ctrl-G goes to a cell, and Ctrl-Space/Alt-U still
  selects columns. Existing custom bindings keep their named actions.
- Oddtext's About page also carries the project credit.

Batch examples:

```sh
oddsheet data.ods --import-csv data.csv comma Imported --save
oddsheet data.ods --sheet Imported --native-filter A1:C30 2 '>' number 10 header --save
oddsheet data.ods --sheet Imported --page-setup A1:C30 a4 landscape 0.5in 100 grid,headings --save
oddsheet data.ods --save-as copy.ods
```

### Proposed 1.0 release checklist

1. File/dialog parity: directory/file picker, CSV export, print preview,
   optional PDF/export or print command; consistent dirty-state and recovery
   behaviour. A simple path prompt is currently used for Open.
2. Editing polish: safe range Cut/move (including reference semantics),
   clear selected cells, better multi-run rich editing and visible inline
   formatting, sensible whole-cell underline and clear direct formatting.
3. Formula and data coverage: audit common remaining statistical, financial,
   lookup and text/date functions; improve filter UI and native criteria
   handling, especially clear/reapply and interoperability with Calc.
4. Round-trip verification: representative ODS workbooks with mixed styles,
   row/column repetitions, pagination, filters and formulas. Check native
   output in LibreOffice and ensure unsupported content survives faithfully.
5. Release hardening: old GCC / Slackware 8.1 build, 486 latency and memory
   profiling, terminal keyboard/line drawing/mouse parity, recovery and
   undo tests, manual and consistent command descriptions.

Macros, embedded chart editing, pivot-table editing and exact Calc visual
emulation are not 1.0 requirements; preserve such content or decline
unsafe edits. Full ODF and formula compatibility is a longer-term goal.

### Version 0.9pl7 — usability and editing

- File picker shared with Oddtext's directory-list implementation; directory,
  typed filename, all/hidden filters, refresh and mouse navigation.
- CSV export (evaluated values, selection or used rectangle, up to 100000 cells
  and 4 MiB), optional PDF/print/preview using shared Oddtext command launcher.
  Print commands are argument vectors, not shell commands; configure
  print_command and preview_command in .oddsheetrc. Export paths are create-only.
- Ctrl-X then Ctrl-V moves up to 256 simple cells within the same worksheet,
  adjusting supported external references including absolute references.
  Pending Cut does not clear anything until successful Paste; Esc cancels.
  Unsupported metadata or partially intersected reference ranges are refused.
- Delete on a selection clears contents while retaining formatting. Sparse
  repeated runs stay sparse. Ctrl-U toggles whole-cell underline; Clear direct
  formatting retains the inherited named style.
- Format text span supports multiple flat runs, including overlapping styles;
  single-line unwrapped rich cells show mixed emphasis in the grid and PS/PDF.
  Complex or wrapped rich rendering remains incomplete.
- Filter by values offers a view-only checklist (256 distinct typed values).
  Reapply native filter refreshes the stored simple ODF criterion atomically.

Batch: --export-csv PATH DELIMITER RANGE, --export-pdf PATH RANGE OPTIONS,
--clear RANGE, --move-range RANGE DEST, --reapply-native-filter.


### Version 0.9pl8 — function library and formula interoperability

- Reference and information: ROW, COLUMN, ROWS, COLUMNS, CHOOSE, NA,
  ISERROR, ISERR, ISNA, ERROR.TYPE, XOR.
- Maths: CEILING, FLOOR (including the legacy sign/mode convention),
  MROUND, FACTDOUBLE, COMBINA, PERMUTATIONA, COT, ACOT, SEC, CSC.
- Statistics: QUARTILE, RANK, GEOMEAN, HARMEAN, AVEDEV, DEVSQ, MODE,
  CORREL, COVAR, SLOPE, INTERCEPT, RSQ, FORECAST.
- Finance: IRR (bounded iterative solver), SLN, SYD, EFFECT, NOMINAL.
- Dates and text: NOW, NETWORKDAYS, WORKDAY (Monday–Friday with optional
  holidays), CLEAN, PROPER, UNICHAR, UNICODE. CHAR accepts XML-safe
  whitespace in addition to printable ASCII.
- SUBTOTAL: codes 1–11 and 101–111; ignores native filtered rows and
  nested subtotals, and codes 101–111 also ignore manually hidden rows.
  The view-only quick filter is not part of ODS formula semantics.
- IF accepts an omitted false branch. Boolean formula caches use the
  native ODF boolean type; supported actual calculation errors replace
  numeric caches with an error marker compatible with Calc. Unknown,
  cyclic, resource-limited and complex formulas retain conservative
  cache behaviour. The grid continues to display formula booleans as
  1/0. Arrays, macros, dynamic references and arbitrary external
  functions are not implemented; range calculations remain bounded.
- Oddtext's native PDF export remains available via File > Export PDF
  (Alt-F, E) or `oddtext --pdf file.odt > file.pdf`. Like Oddsheet PDF
  export, it uses optional Ghostscript/ps2pdf, not LibreOffice.

### Version 0.9pl9 — final pre-1.0 consistency pass

- Both apps use a shared full-screen colour and line drawing picker. Up/Down,
  Left/Right, mouse clicks and wheel select; Enter applies; Esc cancels.
  The border preview uses the chosen terminal convention, with no worksheet
  redraw while navigating it. Appearance changes are session-local unless
  saved in the respective RC file.
- Named cell style lists are full-screen, with keyboard/mouse selection.
  Alt-D/F9 and Alt-= open the list; Cell style remains a direct name entry.
  Alt-P/F11 opens Properties.
- File, Edit, Format, Help and Options conventions are closer to Oddtext.
  Edit starts with Undo/Redo; Find/Find next/Find previous/Replace are
  grouped. The established spreadsheet-specific shortcuts F2 (edit cell),
  Ctrl-G (go to cell), Ctrl-Space/Alt-U (select column) and Ctrl-P
  (PostScript export) are retained. In particular menu accelerators V
  (Find previous), B (Copy values to shared clipboard), H (Paste shared)
  now follow Oddtext; Format C clears direct formatting, N picks named
  styles, F selects Number format, O Colour, T Format text span.
- `--keybindings` prints effective preferences, like Oddtext.
  Shared action aliases include new, clear-mark, clear-format, copy-shared,
  paste-shared, pdf, preview, postscript, and menu.table. Existing Oddsheet
  action names retain their meanings. Both apps understand the same palette,
  borders, mouse, autosave, print_command and preview_command settings.
- No new document features or runtime dependencies.
