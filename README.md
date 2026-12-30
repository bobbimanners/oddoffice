# Oddoffice

**A small, native OpenDocument office suite for the terminal.**

Oddoffice is a pair of independent, keyboard-first applications for doing real
work on everything from a 486 running Linux to a modern computer. They edit
ordinary OpenDocument files directly, without a graphical desktop, an office
suite runtime, or an Internet connection.

- **Oddtext** — a structure-first word processor for OpenDocument Text (ODT),
  with named styles, document structure and native typesetting.
- **Oddsheet** — an OpenDocument Spreadsheet (ODS) editor with formulas, cell
  styles, sorting, filtering, CSV interchange and native printing.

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

The manuals are themselves native OpenDocument files, and can be read and
edited in Oddtext.

## Building and installing

Oddoffice uses portable GNU89 C, POSIX interfaces and ANSI terminal escape
sequences. It has no curses, X11 or GUI toolkit dependency. Oddtext links
against libc; Oddsheet also uses libm. Both use the standard `zip` and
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
```

Use `make oddtext` or `make oddsheet` to build just one application, or build
from its own subdirectory. `make install` installs both executables under
`/usr/local/bin` by default (`PREFIX` and `DESTDIR` are configurable).

Optional external tools include Ghostscript (`ps2pdf`) for PDF export,
`gv` or another PostScript viewer, and a print spooler such as `lpr`.
An 80×25 ANSI terminal is a good starting point.

## Source organisation

- `oddtext/` — word processing, document structure, styles and typesetting.
- `oddsheet/` — spreadsheet model, formula evaluation, grid and printing.
- `common/` — shared XML, ZIP, text, terminal appearance and other small
  utilities.

Each application is a self-contained executable. Common code is compiled
directly into each; there is no general-purpose office framework.

The source targets older Linux systems as well as current ones, with particular
attention to modest memory requirements and responsive terminal redraws.
Use `make test` to run the regression suites (Python 3 and pexpect required).

Oddoffice is not intended to be a complete replacement for LibreOffice.
The individual application documentation describes supported features,
limitations and interoperability in more detail.

---

**Bobbi + GPT6.2**
