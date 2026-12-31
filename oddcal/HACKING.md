# Hacking Oddcal

Oddcal is a local iCalendar client. The calendar directory is the source of
truth; synchronization (e.g. vdirsyncer) is deliberately outside the app.
The production code uses C89/GNU89 and POSIX facilities, without external
libraries beyond the system C library.

## Source map

| File | Responsibility |
| --- | --- |
| `cal.h`, `cal.c` | Calendar store, civil dates, iCalendar parsing, recurrence expansion, serialization and atomic writes |
| `vtimezone.inc` | Embedded VTIMEZONE observances and offset transitions |
| `mutate.inc` | Event creation/editing/deletion, recurrence scopes and exception management |
| `journal.inc` | Persistent mutation history, transaction snapshots and undo |
| `main.c` | TUI state, input, responsive views, dialogs, menus and startup |
| `screen.inc` | Retained terminal cells, semantic styles and differential redraw |
| `editor.inc`, `repeat.inc` | Event editor, field/history pickers and recurrence form |
| `actions.inc`, `templates.inc` | Clipboard, search, bulk operations and event templates |
| `cli.inc` | Scriptable calendar operations |
| `layout.c` | Overlapping time-block lane assignment, independent of terminal drawing |
| `query.c`, `zones.c` | Keyword matching and timezone/city lookup |
| `../common/` | Shared Oddoffice appearance, key bindings and supporting utilities |

The .inc files are private implementation units included by the corresponding
C source, not standalone translation units. This keeps internal helpers
private and avoids exposing incidental UI or mutation state through headers.
The Makefile explicitly tracks these dependencies.

## Important invariants

- A source file (`File`) retains the original iCalendar data. A parsed
  `Event` describes a VEVENT within that file. An `Occ` represents one
  occurrence in the current display range; it is not a separate stored event.
- Recurrence identity is the original RECURRENCE-ID slot, not a moved
  occurrence's displayed start time. Do not identify an exception by the
  selected screen date alone.
- Reloading rebuilds the store, so event and occurrence indices and borrowed
  pointers must not survive a reload. Use stable selection identity instead.
- Prefer canonical RRULE/RDATE/EXDATE and exception components over expanding a
  series into independent events. Preserve unfamiliar properties when editing.
- Route mutations through the existing save/mutation and journal helpers so
  atomic replacement, conflict checks and undo remain effective.
- The screen renderer composes a complete frame in memory and emits changed
  cells only. Avoid direct terminal output from individual widgets; it defeats
  differential redraw and is particularly costly on slow hardware.

## Style and checks

Use four spaces for indentation, one statement per line, a separate line for
the opening brace of a function, and braces on the same line as control
statements. Put declarations at the beginning of their block for older
compilers. Prefer comments that explain invariants or portability constraints.

Build and test from the repository root:

```sh
make -C oddcal
make -C oddcal test
```

For stricter development builds on a modern GCC:

```sh
make -C oddcal clean
make -C oddcal CFLAGS='-O2 -Wall -Wextra -Werror -Wdeclaration-after-statement'
```

The regression tests use a shell and Python 3 (including a PTY terminal
observer); Python is not a build or runtime dependency of Oddcal. Test with
temporary vdir data rather than a real synchronized calendar.
