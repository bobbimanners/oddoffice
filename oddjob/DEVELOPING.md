# Source tour

Oddjob deliberately keeps its implementation in one translation unit, `main.c`,
with shared appearance and keyboard configuration in `../common`. This release
reformats the compressed prototype source without changing its architecture.

- Terminal lifecycle (`enter`, `restore`, `sig`) owns the saved termios state.
- `Meta`, `parse`, `value`, `tagmatch` implement the restricted front matter.
- `scan` owns the filtered index (`names`, `meta`, `count`); `treebuild` derives
  visible rows from this index. A `TreeRow.note` of -1 denotes a category header.
- `draw`, `line`, `art_role` render the main screen; `key` decodes input.
- `load` and `savefile` are the file I/O boundary; `builtin` is the raw editor.
- `item`, `checked`, `indent`, `subtree` and `change` implement checklist changes.
- `confirm_detail`, `prompt`, `box`, `properties` are modal UI routines.
- `prefs`, `picker`, `menu`, `text_view` and the help pages handle UI preferences
  and navigation.
- `write_meta`, `metadata`, `manage_labels` implement metadata updates; global
  label changes walk all regular Markdown files, not just the visible index.
- `create` and `edit` open new or externally edited notes; `main` owns dispatch.

Use GNU89 and keep common interfaces intact. Avoid introducing dependencies
without a concrete need. Preserve the single-file identity of notes even when
represented by several tree rows. Test with a disposable notebook, especially
for operations that rewrite multiple files. The implementation retains its
existing fixed-size metadata buffers and byte-oriented terminal model.
