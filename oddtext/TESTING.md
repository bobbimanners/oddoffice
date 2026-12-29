# Oddtext 0.9.9pl5 — notes for testers

Thank you for trying Oddtext! It is a structure-first terminal word
processor which edits ODT directly. It is not intended to be a graphical
WYSIWYG editor. Please start on disposable copies of documents.

## Build and run

    make
    ./oddtext examples/demo.odt
    ./oddtext examples/finishing-demo.odt

GNU89 C and a POSIX environment are sufficient to build (no additional
linked libraries). Info-ZIP's zip and unzip are used for ODT packaging.
Print preview, PDF conversion and actual printing use external tools if
configured. The test suite requires Python 3 and pexpect; neither is
needed to run Oddtext. Run it with `make test`.

## Things to try in pl4

- Open Print preview (Alt-F, V), then keep typing while the viewer is
  open. Open another preview and check each shows its own snapshot.
  Quit the editor while a preview is open; the viewer should still work.
  Close it and verify its private temporary PostScript file is removed.
- Configure a non-existent viewer and check that Oddtext reports the
  launch error without leaving a temporary file. Print and PDF export
  should still wait for their commands to finish.

## Things to try in pl3

- Create two numbered lists separated by an ordinary paragraph. Select
  an item in the second, choose Format > List numbering, select Continue
  previous list with Right twice or F4. Check numbering in the terminal
  and PostScript. Restart at 1, set a custom item number, then restore
  automatic numbering for that item. Save/reopen and undo/redo; Enter
  should create an ordinary subsequent item, not repeat a custom number.
- Insert Contents before a multi-page document with several heading
  levels. Edit a heading without refreshing the cache, then preview or
  export PostScript/PDF. Check the updated title, leaders and actual page
  numbers (including a heading after the contents itself spans pages).
  The ODT cache is deliberately unpaginated; Writer can update its index.
- Insert a standalone image, then Insert > Figure caption (or Picture > C).
  Enter text including an ampersand and repeated spaces. Edit from the
  caption paragraph, change its shared Figure Caption style, save/reopen,
  print, clear the caption, and undo/redo. Try a picture at the bottom
  of a page: its simple caption should follow on the same page if both fit.
- Search for "cat" in "Cat cat CATCH scatter CAT_ CAT." with Ignore case
  and Whole words; try Find next and Find previous wrapping in both
  directions. Replace All should touch only the three independent words.
  Cancel a changed dialog and confirm the previous search/options persist.
- Open examples/imported-table.odt, or create a two-column table. Alt-G,
  navigate to a column, F then C, set e.g. 1in or 5cm. Export PostScript,
  checking the changed width and the other columns; undo, redo and reopen.
  Test with a merged header (column widths are properties of the logical
  column, not the merged cell). Try a Writer table with repeated column
  declarations, ensuring unrelated column styles survive.
- Try all new dialogs over SSH in a small terminal. Report any protected
  markup that prevents a reasonable edit, as well as incorrect output.

## Regression checks from pl2

- Mark several paragraphs (Ctrl-A marks the whole document). Use Format >
  Alignment to justify them together. Open Properties (Alt-P), select
  Alignment, press R to inherit the original style's alignment. Undo and
  redo both changes; try different paragraph styles in the selected range.
  A mark ending at the start of a paragraph should not affect that paragraph.
- Apply a font or weight locally on top of a named style. Select the
  relevant property in Character scope (Tab in Properties) and press R.
  Check that unrelated formatting survives; change the underlying named
  style and verify the inherited property follows it. Also try R on a
  shared named style and cancel its confirmation.
- In Named styles (Alt-=), create a style, rename it with R, and delete
  it with Delete or D before applying it. Undo and redo the deletion.
  Try deleting a style already used by the document, or used as the
  parent of another style: deletion must be refused. Rename a style
  currently used by several paragraphs; save/reopen and ensure they all
  show the new display name and retain formatting. Try a duplicate name.

## Regression checks from pl1

- Create a document, type two paragraphs, and put a page break before the
  second (Insert > Page break before). Choose Insert > Page footer, type
  "Page " in Footer text, Tab to Page number, choose Current page with
  Right, optionally Tab to the suffix, and accept. Save and reopen.
  Print preview or export PostScript and check that both pages have
  the correct number. Also open the ODT in another ODF application.
- Try a footer containing only the page-number field. Reopen its dialog,
  remove the field, undo, then redo. Cancel a subsequent edit and check
  the file is intact. Imported rich/complex running text is protected.
- Type H, choose Format > Subscript, type 2, toggle Subscript off, type O.
  Try x squared similarly, or mark existing text before choosing the
  Format command. Check the Sup/Sub status indicators, save, reopen and
  print. Try switching from one to the other, and copying/pasting.
- Insert > Special character: try a degree sign, pi, infinity, em dash,
  and a custom Unicode code point. Try an invalid value (U+110000).
  Unicode display depends on the terminal; PostScript is confined to its
  supported encodings, unlike ODT. Unsupported characters are reported.
- Open a copy of examples/imported-table.odt. Edit a table cell, use a
  named style, then save/reopen and export PostScript. Test on a narrow
  terminal or an SSH session; resize a dialog before accepting.
- Try some normal writing, selection, undo/redo, search, file browsing,
  and shared clipboard between two instances. Actual documents are more
  valuable than elaborate synthetic tests.

## Reporting a problem

Please include:

- Output of `oddtext --version`, your OS and architecture, terminal
  (including `TERM`), and approximate rows/columns.
- The steps and keys that reproduce the problem, what you expected, and
  what actually happened. A screenshot or a small anonymised sample
  ODT is useful (please do not share private documents).
- For file/print problems, whether the ODT also opens in another
  application, and any terminal diagnostic from `oddtext --check FILE`
  or `oddtext --postscript FILE > output.ps`.

Suggestions for missing features are very welcome, especially when they
arise from a specific task you are trying to accomplish.
