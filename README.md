# Oddoffice

**A small, native office suite for the terminal.**

Oddoffice is a collection of five independent, keyboard-first applications for doing real
work on everything from a 486 running Linux to a modern computer. They edit
ordinary OpenDocument, iCalendar, Markdown and vCard files directly, without a graphical desktop, an office
suite runtime, or an Internet connection.

- **Oddtext** — a structure-first word processor for OpenDocument Text (ODT),
  with named styles, document structure and native typesetting.
- **Oddsheet** — an OpenDocument Spreadsheet (ODS) editor with formulas, cell
  styles, sorting, filtering, CSV interchange and native printing.
- **Oddcal** — a local iCalendar client with seven views, recurring events,
  timezone selection, event history, undo, advanced search and a scriptable CLI.
  Synchronisation with Google Calendar or other CalDAV services is delegated to vdirsyncer.
- **Oddjob** — a lightweight Markdown notebook and checklist manager, with
  editable notes, metadata, tags and hierarchical tasks.
- **Oddperson** — a local vCard address book with contact search, editing and
  vdirsyncer-compatible storage.

## A little manifesto

The personal computer ought to be personal again.

- Anything that does not intrinsically require graphics should be achievable
  in a terminal or at the command line. A GUI may be a convenience, but it
  need not be a prerequisite.
- Your documents belong to you. They should live in ordinary files on your
  own filesystem, in open formats that other applications can read.
- Software should be small, understandable and responsive. A perfectly
  serviceable old computer should not become obsolete simply because the
  software has grown bloated.
- Write portable, readable C and use standard operating system interfaces.
  Avoid unnecessary libraries, frameworks, runtimes and services.
- Make the structure of a document visible rather than hiding it. Preserve
  unfamiliar document content wherever possible and refuse unsafe edits
  rather than silently destroying it.
- Do a useful job well. Compatibility with open document formats matters
  more than reproducing every feature of a much larger office suite.

*Won't be big and professional like GNU.*

## Documentation

| Application | Technical documentation | User manual |
| --- | --- | --- |
| **Oddtext** | [README](oddtext/README.md) | [Oddtext User's Guide (ODT)](oddtext/Oddtext-0.9.9pl4-User-Manual.odt) |
| **Oddsheet** | [README](oddsheet/README.md) | [Oddsheet User's Guide (ODT)](oddsheet/Oddsheet-Users-Guide.odt) |
| **Oddcal** | [README](oddcal/README.md) | [Oddcal User's Guide (ODT)](oddcal/Oddcal-Users-Guide.odt) |
| **Oddjob** | [README](oddjob/README.md) | [Oddjob Uset's Guide (ODT)](oddjob/Oddjob-Users-Guide.odt) |
| **Oddperson** | [README](oddperson/README.md) | [Oddperson Uset's Guide (ODT)](oddperson/Oddperson-Users-Guide.odt) |

The manuals are themselves native OpenDocument files, and can be read and
edited in Oddtext.

Oddperson: [README and quick start](oddperson/README.md) and [User’s Guide (ODT)](oddperson/Oddperson-Users-Guide.odt).

## Building and installing

Oddoffice uses portable GNU89 C, POSIX interfaces and ANSI terminal escape
sequences. It has no curses, X11 or GUI toolkit dependency. Oddtext links
against libc; Oddsheet also uses libm. The two OpenDocument applications use the standard `zip` and
`unzip` utilities to work with OpenDocument packages.

On Debian or Ubuntu, for example:

```sh
sudo apt install build-essential zip unzip
make
```

From the repository root:

```sh
./oddtext/oddtext document.odt
./oddsheet/oddsheet workbook.ods
./oddcal/oddcal
./oddjob/oddjob
./oddperson/oddperson
```

Use `make oddtext`, `make oddsheet`, `make oddcal`, `make oddjob` or `make oddperson` to build just one application, or build
from its own subdirectory. `make install` installs all five executables under
`/usr/local/bin` by default (`PREFIX` and `DESTDIR` are configurable).

Optional external tools include Ghostscript (`ps2pdf`) for PDF export,
`gv` or another PostScript viewer, and a print spooler such as `lpr`.
An 80×25 ANSI terminal is a good starting point.

## Shared appearance and keyboard configuration

The five programs compile a common palette, line-drawing chooser, mouse
policy and suite preference helper directly into their independent binaries.
The Classic theme uses a yellow application identifier and yellow selected
confirmation buttons. Confirmation dialogs share centred buttons, an uninterrupted border and a
yellow focused Cancel button in the Classic theme. Save/discard dialogs
use explicit Cancel, Discard and Save actions. Oddtext and Oddsheet retain mouse drag selection;
Oddcal, Oddjob and Oddperson use click-only reporting.

Each program starts with built-in defaults, reads `~/.oddofficerc`, then reads
its own `~/.oddtextrc`, `~/.oddsheetrc`, `~/.oddcalrc`, `~/.oddjobrc` or `~/.oddpersonrc`.
The last valid assignment wins. Existing personal configurations remain valid.
`ODDOFFICE_CONFIG` and the five corresponding application variables
(`ODDTEXT_CONFIG`, `ODDSHEET_CONFIG`, `ODDCAL_CONFIG`, `ODDJOB_CONFIG`, `ODDPERSON_CONFIG`)
may select alternative files. Copy [oddofficerc.example](oddofficerc.example)
to get started; no configuration is required to run the programs.

| Common action | Primary shortcut |
| --- | --- |
| New | Ctrl-N |
| Quit | Alt-Q |
| Menu | Alt-; |
| Search | Ctrl-F |
| Help | F1 |
| Refresh display | Ctrl-L |
| Undo (where supported) | Ctrl-Z |
| Cut / Copy / Paste (where supported) | Ctrl-X / Ctrl-C / Ctrl-V |

Use `bind.action = Alt-X, F8` to replace that action's shortcuts, or
`bind.action = none` to unbind it. A newly assigned shortcut removes it from
any other action; later bindings take precedence. Application-specific actions
that are unknown to other applications are ignored in the shared file.
`bind.new` is an alias for Oddsheet's `bind.new-workbook`.
Legacy shortcuts remain available unless explicitly replaced. F10, in
particular, retains its existing application-specific meaning.
Modal dialogs and text entry retain their contextual keyboard controls.
Oddcal also uses its historical single-letter commands, as does Oddjob.
Menu accelerators operate independently of globally bound shortcuts.

Run any executable with `--default-config` to print a template or
`--keybindings` to inspect the effective settings and supported action names.
Application-specific bindings and settings may be placed in the corresponding
local RC file. Oddjob saves appearance changes to its own RC; the other apps'
existing appearance persistence behaviour is preserved. Edit the shared RC
to set a suite-wide preference. Restart the program (or use Reload
preferences where available) after changing it.

## Source organisation

- `oddtext/` — word processing, document structure, styles and typesetting.
- `oddsheet/` — spreadsheet model, formula evaluation, grid and printing.
- `oddcal/` — local iCalendar data, recurrence, timezone and event operations.
- `oddjob/` — local Markdown notes and checklists.
- `common/` — shared XML, ZIP, text, terminal appearance and other small
  utilities.

Each application is a self-contained executable. Common code is compiled
directly into each; there is no general-purpose office framework.

The source targets older Linux systems as well as current ones, with particular
attention to modest memory requirements and responsive terminal redraws.
Use `make test` to run the regression suites (Python 3 and pexpect required).

Oddoffice is not intended to be a complete replacement for LibreOffice or a hosted calendar service.
The individual application documentation describes supported features,
limitations and interoperability in more detail.

---

**Bobbi + GPT6.2**

## Clipboard

All four applications use the same Cut, Copy and Paste commands for local
editing, other Oddoffice windows and ordinary X11 applications. Oddsheet's
normal Copy retains its values-only semantics; Copy formulas and Copy
formatted retain the corresponding richer data. Paste as text discards
formatting and treats spreadsheet input as literal text. Cross-application
transfers use plain text (tab-separated cells for spreadsheets).
Oddcal copies a calendar occurrence with its dates, title, location, notes,
availability, visibility, attendees and supported reminders. Paste creates
a new occurrence at the focused date, not a recurring series. Oddjob
copies a complete Markdown note including front matter and checklist state;
plain text pasted into the notebook creates a note. Text-entry dialogs and
the built-in note editor also use the shared clipboard.

Set `clipboard = auto` in your `.oddofficerc` (the default), or select:

- `x11`: require an X display and either the optional `xclip` or `xsel`
  executable; no X libraries are linked into Oddoffice.
- `file`: share the clipboard via a private, atomic packet in
  `~/.oddoffice-clipboard/`, without X11.
- `local`: keep the clipboard within this running process only.
- `auto`: use X11 when available, otherwise the private file (or local
  memory if that file cannot be written).

Rich data is retained in the private packet; when using X11 it is reused
only if its plain text matches the current X11 clipboard. An external copy
of identical text cannot be distinguished from the original copy by these
helpers. Each text and rich payload is limited to 512 KiB. Deferred cuts in
Oddsheet, Oddcal and Oddjob move items only within the original instance;
pasting elsewhere copies the items without deleting their source.
Oddjob confirms source removal after a successful paste. Older shared clipboard
key-binding names remain accepted.

## Custom theme palettes

All four applications accept palette overrides in `~/.oddofficerc` and their
app-specific RC files. The built-in themes remain selectable; overrides are
associated with a named theme, independent of the order in which it is
selected. For example:

```ini
theme = classic
palette.classic.normal.fg = white
palette.classic.normal.bg = blue
palette.classic.weekday.bg = blue
palette.classic.weekend.bg = black
palette.classic.weekday-head.fg = white
palette.classic.weekend-head.fg = yellow
```

The names are black, red, green, yellow, blue, magenta, cyan, white and
default (terminal default). A full ANSI SGR sequence such as
`palette.classic.accent = 0;1;37;44` replaces the role's foreground,
background and attributes. Only basic ANSI colour and attribute codes are
accepted. The `.fg` and `.bg` forms preserve the other attributes (including
reverse video, if present).

Roles: normal, bar, accent, dim, select, menu, hot, disabled, menu-selected,
dialog-highlight, dialog, dialog-head, dialog-border, button,
button-selected, dialog-accent, dialog-dim, dialog-selected, pull-selected,
pull-hot, pull-hot-selected, pull-border, app-name, weekday, weekday-grid,
weekday-head, weekend, weekend-grid, weekend-head. Oddcal's weekday and
weekend background assignments also set their grid and header backgrounds;
specific subsequent overrides can change those individually. Selected and
today headers retain their highlight colours. Coloured appointments retain
the separately configured per-calendar colours.

App-specific overrides win over the shared RC. Use `--keybindings` to see
the effective overrides in numeric form.


### Status messages

All four applications retain command feedback for at least four seconds.
Mouse release, resize, cursor movement and ordinary redraws no longer
immediately replace it with static help. A newer command message takes
precedence. After the hold period the next normal redraw restores the
usual status information; idle terminals do not need periodic repainting.
Oddjob status feedback is non-blocking. Explicit confirmation dialogs
still require a response.
