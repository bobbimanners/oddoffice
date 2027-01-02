# Oddperson 0.1pl7

A small, keyboard-first address book for Oddoffice. GNU89 C, POSIX, ANSI
terminal, no external library or networking dependencies.

    make oddperson                  # from Oddoffice root
    ./oddperson/oddperson
    ./oddperson/oddperson --path ~/.local/share/contacts

The default is ~/.local/share/contacts, or set `path = /some/directory`
in ~/.oddpersonrc. A flat directory of .vcf files is supported, as are
one-level vdirsyncer collections. A collection's displayname file is used
when present. All collections are shown initially; B selects an address
book. New contacts go into the selected book or a chosen destination.
A missing root is created on interactive startup.

See [the User’s Guide](Oddperson-Users-Guide.odt) for a full walkthrough.

## Commands

| Key | Action |
| --- | --- |
| Ctrl-N | New |
| Enter | Edit |
| D | Duplicate (new UID) |
| Delete | Delete (confirmation defaults to Cancel) |
| Ctrl-F | Focus live contact filter (or click the bar) |
| Ctrl-G | Clear the contact filter |
| B | Address book filter |
| I / E | Import single vCard / export selected card |
| Ctrl-C | Copy name, phones and emails as shared text |
| Ctrl-R | Reload from disk after synchronisation |
| Up/Down, PageUp/PageDown, Home/End | Navigate contacts |
| Left/Right | Scroll contact details |
| F10 / Alt-; | Menus |
| F1 | Using Oddperson (scrollable help) |
| Alt-H, K | Effective key bindings |
| Alt-H, A | About Oddperson |
| Alt-Q | Quit |

The filter bar is always present below the menus. Type to filter by name,
organisation or other editable values. Matches update as you type.
Enter, Esc or Tab returns focus to the contact list, retaining the filter.
The bar says Filter ON when active; use Ctrl-G, the clickable Clear
button, or Ctrl-U while typing to clear it. The B address-book selector
is independent of the text filter.

Names in the list use FN, a formatted structured name, organisation,
nickname, email or phone, in that order. Empty name/address placeholders
are omitted in the preview. Addresses are formatted as readable
multi-line blocks; telephone and email types have readable labels.
The preview groups identity, organisation, addresses, phones, email,
online details, notes and preserved properties, with one blank row
between populated groups (and between separate addresses). The file
property order is not changed.

The contact editor is a centred, line-drawn popup with yellow focus in Classic mode and separate action buttons. List navigation repaints only changed rows; scrolling repaints the viewport without clearing the popup. Enter edits a field,
A or Insert adds one (including common home/work/mobile types), Delete
removes an editable optional field, Ctrl-S saves, Esc cancels. Names,
addresses and organisations have separately labelled component editors;
select the desired component, edit it, then select Save. Semicolons,
commas and backslashes entered into components are escaped automatically.
Existing unedited components retain their original escaping.
In ordinary input fields Home/End, arrows, Backspace, Delete, Ctrl-U and
the suite clipboard work; non-structured fields retain vCard text escape
syntax (e.g. backslash-n for a line break).
FN and N are independently editable; for new contacts FN initially seeds
N, or FN can be derived from the entered organisation or structured name. Press R in the editor to regenerate the formatted name explicitly; redundant whitespace is collapsed and the original structured components remain untouched. Confirm the proposed name, then save normally.

Shared configuration: ~/.oddofficerc then ~/.oddpersonrc (or
ODDPERSON_CONFIG). Theme, borders, mouse, palette, clipboard and
bind.* keys follow suite conventions. --keybindings prints effective
configuration; --default-config prints default bindings.

## Command-line lookup

    oddperson --search Smith
    oddperson --email Smith
    oddperson --phone Smith
    oddperson --path /path/to/vdir --search Acme

Search prints matching formatted names and address book names separated by
a tab; email and phone print one value per line. Commands do not create
or modify contacts.

### Interactive email picker

    oddperson --pick-email
    oddperson --path /path/to/vdir --pick-email

This is a read-only contact chooser for other applications. It starts with
the live filter focused; type a name and press Enter, or press Down/Tab to
navigate the results first. Ctrl-F focuses the filter again, Ctrl-G clears it,
and B selects a book when the list has focus. Escape cancels the picker.
Contacts without a usable email cannot be selected. If a contact has multiple
distinct email addresses, choose the required address in a second dialog.

On successful selection the command prints one UTF-8 record consisting of
formatted contact name, a tab, email address and a newline to stdout, and
returns zero. It draws its UI on the terminal separately from stdout, so
a caller can capture the record through a pipe or redirected file. On
cancellation or failure it returns nonzero and emits no selection. A
terminal is required; no contacts are created or changed.

Oddcal uses this mode for **Attendees > Address Book (F2)** by default.

## Storage and safety

New cards are vCard 3.0 with random UUIDs. Single vCard 3.0 or 4.0
files can be opened; untouched properties retain their original bytes,
including unknown extensions, binary photos, parameter spelling and
folding. Encoded and unknown properties are shown as preserved rather
than editable. New/changed lines use CRLF and fold at 75 octets without
splitting UTF-8 sequences. Import and duplicate create new UIDs; export
writes a byte-for-byte copy to a new file (no overwrite). Only regular
files are indexed. Unreadable, malformed or unsupported cards are skipped
with a warning; maximum accepted file size is 16 MiB. Cards are indexed
without keeping image data resident for each contact.

Edits use a temporary file, fsync and atomic replacement; the original
bytes are compared before saving to detect concurrent modification.
There is no shared lock with vdirsyncer, so avoid synchronising during
an active edit or deletion (a small check-to-rename race remains). A
deletion is permanent locally and may propagate to the server. Use
backups before enabling two-way synchronisation.

This is a first release, not a full vCard conformance implementation.
Multi-card import, vCard 2.1, editing arbitrary parameters, Google label
mapping, photo display, automatic file watching and undo are not yet
implemented. The search is case-insensitive for ASCII; full Unicode
case folding is not implemented.

## Google Contacts

Use vdirsyncer with google_contacts and filesystem storage (.vcf).
Oddperson requires no OAuth credentials and does not connect to Google
itself. Back up Google Contacts before allowing vdirsyncer to push local
changes; Google's CardDAV mapping may omit some Google-specific fields.
