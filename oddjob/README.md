# Oddjob 1.0pl2

A local-first terminal notebook and checklist manager. Oddjob is part of
[Oddoffice](../README.md), a family of small, keyboard-first productivity
applications for Linux. Notes are ordinary Markdown files, not a database.

## Getting started

Build with `make` in this directory, keeping the sibling `common` directory
alongside it. Run `./oddjob [notes-directory]`; the default is `~/.oddjob`.
`make install` installs into `/usr/local/bin` by default. Override `PREFIX`
for a private installation. No linked application dependencies beyond libc.

See the [User's Guide and Reference (ODT)](Oddjob-Users-Guide.odt) for a full
introduction, metadata format, workflows, configuration and keyboard reference.

## Features

- Markdown notes and hierarchical checklists with independent checkboxes.
- A collapsible label tree; a note can belong to several categories.
- Note Properties with multiple labels, colour, pinning and archival.
- Global label rename, merge and removal, including archived notes.
- Search, label filters, optional completion counts and resizable panes.
- Built-in editor, or use your preferred external editor via `$EDITOR`.
- Shared Oddoffice appearance, menu behaviour and configurable keybindings.

## Essential keys

Ctrl-N creates a note; Enter edits; Ctrl-S saves and closes the editor.
Tab switches panes. Up/Down navigates. Space toggles a checkbox or a category.
M opens Note Properties or Rename/Merge on a category. F2 renames a category;
uppercase L opens Manage Labels. Ctrl-F opens search with title/content scope, case sensitivity and Clear search. Home/End and Page Up/Down navigate the tree or preview. G opens the label picker;
choose All labels to clear the filter. An asterisk in a menu marks an active
setting, such as the label filter, archived view, or hide-completed setting. Alt-Q quits. F1 opens Help.
J/K move checklist subtrees, and `>`/`<` indent/outdent. Show completed items
before rearranging checklists. Edit > Checklist commands exposes these operations in a picker. `[` and `]` adjust the pane width.

## Files and configuration

Optional YAML-style front matter is a restricted subset, not general YAML.
Use the properties dialog for metadata. Unknown header lines are preserved
when writing recognised metadata. Files are saved by temporary file and rename;
there is no concurrent-edit conflict detection or notebook-wide transaction.
Use backups and external synchronisation tools as appropriate.

Shared settings are read from `~/.oddofficerc`, then `~/.oddjobrc`.
`ODDOFFICE_CONFIG` and `ODDJOB_CONFIG` override these locations.
`--keybindings` prints effective settings; `--default-config` prints default
appearance and keybinding settings. The built-in editor is byte-oriented,
limited to 4 MiB and soft-wraps long lines without changing the file. Full Unicode-aware editing, general
YAML parsing, automatic synchronisation and reminders are outside this release.

## Copy to Calendar

Select a note and press **Y**, click **Copy to Calendar**, or use the Edit
menu. Oddcal opens its event editor with the note title and Markdown body.
Choose a date/time and save (Ctrl-S), or cancel with Esc. After a successful
local save, Oddjob records `calendar_event: true` in the note's front matter;
the note and all its checkboxes remain unchanged. The tree shows ▦ (C on
ASCII terminals). Note Properties can clear or set the flag manually.
Copying a flagged note asks for confirmation; the flag is not a live link
to the appointment and does not track edits or deletions in Oddcal.

The default command can be overridden in `~/.oddjobrc`:

    calendar-command = oddcal new --calendar ToDo --title "$ODDJOB_TITLE" --notes "$ODDJOB_BODY"

Set it to an empty value to disable the integration. The configured command
runs via /bin/sh with the note title, body (excluding front matter) and
filename in ODDJOB_TITLE, ODDJOB_BODY and ODDJOB_FILE, respectively.
Keep variable expansions quoted; exit zero only after saving the event.
A nonzero exit or interrupted command leaves the flag unchanged. Oddcal
must be on PATH and the destination calendar must exist and be writable.
Run vdirsyncer separately if remote synchronisation is desired. The existing
Oddcal editor limits the description to 16383 bytes; long notes are rejected
rather than silently truncated.

## Development

Version 1.0 is a source readability and documentation release of 0.9pl2.
The formatting pass produced a byte-identical executable before the version
change. Built with GNU89 on modern Linux; GCC 2.95 and a physical 486 have
not been tested for this release. `make test` checks the command-line binding
output. See [DEVELOPING.md](DEVELOPING.md) for source navigation.
