# Oddjob 0.9pl2

A terminal notebook using ordinary Markdown files. Build with `make` (requires sibling `common`). Run `./oddjob [notes-directory]`; default `~/.oddjob`.

Tab or left/right switches panes. Up/down selects notes or lines. Space toggles a Markdown checkbox in the right pane, including indented items. J/K moves the selected checklist subtree down/up. Enter opens the built-in editor; arrows, Home/End, Backspace and Delete edit text. Ctrl-S saves and closes; Escape cancels, with confirmation for modified text. E invokes `$EDITOR` (default vi). N creates, D deletes with confirmation, T opens the theme picker, R reloads, Q quits. Page Up/Down scrolls the preview.

Edits use a temporary file and rename. Built-in editing is byte-oriented, limited to 4 MiB, and does not wrap lines. Avoid concurrent editing of the same note; conflict detection is not implemented. Full Unicode-aware editing and rendering remain future work. No sync engine is included. Built and smoke-tested on modern Linux, not on GCC 2.95 or a 486.

## Metadata and filters (0.3)

Optional front matter begins and ends with `---` on separate lines. Supported fields: title, tags (simple inline list or text), colour (red, green, yellow, blue, magenta, cyan), pinned and archived (true/false). Unknown header lines are preserved when editing metadata. This is a restricted YAML subset, not a general YAML parser. Enter edits the raw Markdown including its header.

M edits a metadata field; P toggles pinning; A toggles archive status; V switches between active and archived notes; / searches titles and raw note contents; G filters tags by substring; H hides completed checklist lines. Clear search or tag text to remove its filter. Escape cancels prompts. Pinned notes sort first, then by title. Reordering is disabled while completed lines are hidden. Colours are ANSI foreground accents in the note list. Filters are session-local.

## 0.4
F10 or Escape opens the menu bar; left/right selects menus, up/down selects commands. Mouse support (SGR terminals) is optional in Options. T opens the shared theme picker; Options also provides line drawing and mouse settings, saved in ~/.oddjobrc. Metadata/search prompts are modal. Enter at the end of a checklist line continues its marker and indentation with an unchecked item. Soft wrapping remains unimplemented. Mouse support is limited to main panes and menus; editor mouse positioning is not implemented.

## 0.5

J/K move adjacent sibling checklist subtrees (including indented children).
Use > to indent beneath a preceding sibling and < to outdent two spaces.
Z resets all checkboxes in the selected note after confirmation.
Tag filtering matches complete tags, case-insensitively.
Show completed items before moving or indenting items.

## Oddoffice integration

Ctrl-N, Alt-Q/Ctrl-Q, Ctrl-F, Alt-; and F1 follow the suite defaults.
Legacy note shortcuts still work. `--keybindings` lists effective settings;
`--default-config` prints a template. See [suite configuration](../README.md#shared-appearance-and-keyboard-configuration).

## 0.9

Categories can be selected with Up/Down and expanded or collapsed with Enter
or Space, or by clicking the heading. The state is saved in the application RC.
Use `[` and `]` to resize the note pane in five-percent steps, or drag the
vertical divider with the mouse. View > Checklist progress (uppercase C)
toggles completed/total counts. Counts include hidden completed items.
Click outside an open menu to dismiss it, or click another menu title to switch.
The tree uses the shared line-drawing preference; colour accents use brighter
terminal colours on dark themes. Terminal palette choices affect contrast.

## 0.9pl1

Click a category title to select it; click its +/- marker to toggle it.
F2, M or right-click on a category opens Rename/Merge directly.
Global label changes show a Cancel-default confirmation with source and destination.
Tree connectors and the pane divider use normal or selected row colours.

## 0.9pl2

The divider is redrawn through the header row. Help now has the same
read-only, scrollable Using Oddjob, Key bindings and About pages as Oddcal.
F1 opens Using Oddjob; the key bindings page reflects the effective RC settings.
Menu title accelerators and pull-down borders use shared appearance roles.
The category, label-management, progress and pane-width commands are now
registered with the shared key-binding system. Ctrl-L clears and redraws.
