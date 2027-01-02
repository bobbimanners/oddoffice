# Oddcal 0.9pl9

Oddcal is the local-first iCalendar client in Oddoffice. It runs in a real
terminal, on old or new Linux, uses ANSI escape sequences and POSIX libc
interfaces, and has no dependencies on ncurses, SQLite, Python, libical or a
web browser. Google Calendar synchronization remains vdirsyncer's job.

## Build and install

    make
    make install
    make test

Oddcal lives in the Oddoffice repository. To build independently, cd into
its `oddcal/` directory; the sibling `common/` directory is required.
Use `make CC=gcc CSTD=-std=gnu89` or `make CSTD=` for a compiler without the
language-mode switch. `make PREFIX=$HOME/.local install` installs privately.

This is an early release. Test with a backed-up or disposable vdir before
letting changes sync to an important calendar. Actual Slackware 8.1 and live
Google CalDAV round trips remain to be verified. Build/test tools have been
used on modern Linux, including strict GNU89 compilation.

## Storage and configuration

Find the local filesystem storage in your existing
`~/.config/vdirsyncer/config`:

    [storage google_local]
    type = "filesystem"
    path = "~/.local/share/calendars/"
    fileext = ".ics"

Point Oddcal at the same root:

    oddcal --path ~/.local/share/calendars --read-only

When ready, remove --read-only. Continue to run your own vdirsyncer sync
command or timer. Press Ctrl-R in Oddcal to refresh the full calendar after synchronization. Ordinary appointments reload individually before editing; independent field changes during editing merge on save. Conflicting edits offer a confirmation to reload the appointment and discard the draft. Recurrence or timezone structure changes still require a full reload. Oddcal never modifies discovery/status metadata and does
not access the Google API or credentials. Subdirectories with .ics files
are detected as calendars; empty leaf directories can be calendars too.
A vdir displayname file is used for the displayed calendar name.

Generate a configuration file:

    oddcal --default-config > ~/.oddcalrc

Example:

    path = ~/.local/share/calendars
    timezone = America/Toronto
    theme = classic
    view = Week
    ascii = 0
    borders = auto
    mouse = auto
    default_duration = 0
    default_calendar = Personal
    calendar_colours = 1
    reminders = on
    remember_view = on
    read_only_calendar = Holidays
    read_only_calendar = Birthdays
    colour.Personal = cyan
    colour.Work = green
    colour.Holidays = magenta
    # Directory basename or exact full path also works:
    colour.family@example.com = yellow

Set `default_calendar` to a unique calendar display name, directory basename
or exact path (leading `~/` is expanded). Run `oddcal calendars` to list
the choices. This preselects the calendar for new events regardless of the
active view or last-used calendar, and supplies the destination for CLI
`new` when `--calendar` is omitted. You can override it in the event editor
or with `--calendar`; editing existing events, cut/move, duplication and
templates with their own calendar retain their explicit destinations.
If the default is missing, ambiguous or read-only, Oddcal requires an
explicit choice rather than silently creating the event elsewhere. Leave
the setting blank or omit it for the previous selection behaviour.

Repeat read_only_calendar for each protected calendar (display name, directory
basename or exact path). All mutations and Undo respect this setting.
remember_view = on stores the last TUI view in ~/.oddcal-view. Set off to
use the configured view every time. The last date is not stored.

The duration setting is in minutes, from 0 to 1440. Timed events without an
end time or DURATION default to zero minutes; set default_duration to
override the inferred duration and new-event default. Date-only events
without an end remain one day, following iCalendar semantics.

Themes are classic, terminal, light, amber, and mono (the existing
Oddoffice palettes). All three applications use `common/appearance.c` for
the palette, line-drawing modes, terminal mouse policy and full-screen
appearance picker. Options > Colour theme provides a full-screen live preview and
applies on Enter, or restores on Esc. Options > Line drawing does the same
for auto, vt100 (DEC Special Graphics), unicode and ascii. Set `borders`
in ~/.oddcalrc or use --borders MODE. Unicode falls back to ASCII if the
locale cannot render a single-cell box glyph. Set ascii=1 for ASCII text
transliteration, or --ascii for ASCII text and borders. A single-byte
locale automatically uses ASCII text. VT100 line drawing remains available
even on non-Unicode consoles. Calendar colours are basic
ANSI colours: none, red, green, yellow, blue, magenta, cyan, white. The
default colour is deterministic from the calendar name; Options > Calendar
colour previews each calendar and each available colour using the event
palette. Selecting a colour saves a `colour.<calendar path>` rule in
`~/.oddcalrc` (or the file selected by `ODDCAL_CONFIG`), without replacing
other preferences. Exact calendar paths distinguish identical display names.
The selection checklists also show the configured calendar colours; previews
remain available when event colours are temporarily disabled, except in the
monochrome theme. The colour toggle itself remains session-only.

## Calendar views and navigation

| Key | Action |
| --- | --- |
| 1 | Agenda (next 30 days) |
| 2 | Day timeline |
| 3 | Three-day timeline |
| 4 | Week timeline, Monday–Sunday |
| 5 | Two-week timeline |
| 6 | Month |
| 7 | Year |
| Left / Right | Previous / next focused date |
| Up / Down | Select event in agenda/day; +/- week in calendar grids |
| Tab | Cycle through events on focused date (agenda: list) |
| PgUp / PgDn | Previous / next view period, year for Year view |
| T | Today |
| G | Go to date |
| C | Select Calendars (independent checkboxes) |
| / | Search all stored events, independent of current view/date |
| A | Advanced search (calendar checklist, date bounds, separate fields) |
| B | Duplicate selected occurrence (opens editable copy) |
| J | Recurrence inspector; E manages exceptions |
| Ctrl-Z | Undo most recent local event transaction |
| H | Event change history, including exact before/after resources |
| M | New from saved template |
| I | Read-only event details |
| N | New event |
| Enter | Edit selected event |
| Del or D | Delete selected appointment; series require two confirmations |
| Ctrl-X / Ctrl-C / Ctrl-V | Cut / copy / paste event |
| Ctrl-R | Reload local files |
| F10 / Esc | Menu bar, arrows choose group/item |
| Alt-F/E/V/O/H | File, Event, View, Options, Help |
| F1 / ? | Help |
| Ctrl-L | Force a complete terminal repaint (also works in dialogs) |
| Alt-Q | Exit, Cancel is default |

Day, three-day, week and two-week views have a separate all-day band and a
time axis. Timed blocks are vertically positioned and sized by local start
and end; zero-length events occupy one screen row. Overlapping events
receive separate horizontal lanes. At very narrow widths, excess lanes
have a +N indicator; Tab can still select the hidden event and its details.
The timeline uses the whole day on large terminals and a shorter range
covering events and normal working hours when height is limited. On narrow
terminals it shows a horizontally paged subset of days; arrow navigation
moves the visible subset. Month uses a mini timeline if each cell is large
enough, otherwise a compact event grid. Year shows as many month grids as
fit, paging to the months containing the focused date. The surrounding
previous/current/next months occupy a left-hand navigation rail when there is room, except in Year view, where the year grid uses the full width. On shorter screens the focused month is prioritised. Two-week view labels each timeline header and separates the weeks with a horizontal rule. The compact grid labels the divider instead.

The read-only event inspector uses the editor's fields. In Agenda and Day,
the mini calendars stay on the left, schedule/agenda in the middle, and
event inspector occupies the right-hand pane on wide terminals.
On tall narrow terminals the inspector occupies the bottom; elsewhere
a compact summary is available. I opens the
read-only detail form. Layout is recalculated after terminal resize. Agenda titles wrap at word
boundaries, with continuation lines indented beneath the title and all
rows clickable as the same event. Scrolling accounts for wrapped heights.
Titles larger than the whole pane are marked with an ellipsis; the editor
can display and scroll through the entire title.

View > Select Calendars (C) opens a checklist. Space or a mouse click
toggles one calendar, A selects all, N selects none, Ctrl-S or OK applies,
and Escape or Cancel discards changes. The checked calendars apply to all
views and survive reloads within the current session. Opening a search
result in a hidden calendar checks that calendar without clearing the other
selections. On reload, a newly discovered calendar is checked if all
calendars were previously visible, otherwise it is initially unchecked.

Search (/): type keywords from a title, location or description. All terms
must match, in any order, across those fields. Double quotes require a
contiguous phrase; searches ignore case (including accented text in a
suitable UTF-8 locale). The same matching applies to history and timezone
searches and the command-line list queries. Results cover
all stored calendar dates and calendars rather than just the visible
period. Click a result or select it with arrows and Enter to jump to the
exact event in Day view and immediately open its editor (or read-only details).
For a recurring master, Oddcal prefers its next occurrence within one year
of the current focused date; otherwise it jumps to the master's start.

Advanced Search (A or View menu) lets you select any combination of calendars,
enter optional From and Through dates (inclusive local occurrence start dates),
and independently search Title, Description and Location. All supplied filters
must match. Tab moves through fields; Space opens the calendar checklist;
A selects all, N selects none, Space toggles a calendar and Ctrl-S accepts.
Ctrl-S runs the search. The results contain one row per matching stored event
or detached exception: a series uses its latest matching occurrence with an
upper bound, or its earliest matching occurrence with only a lower bound.
Without dates, the stored event start is displayed. Click or Enter opens the
selected result; Esc returns to the filters.

Menu letters are underlined accelerators; Alt-F/E/V/O/H opens a menu (Alt-; or F10 opens File) and
its underlined letter selects an item. Shortcuts are right-aligned, and
related commands are separated by line-drawing rules when space permits.
Alt-Q quits (with confirmation). In the classic theme, the focused menu item is bold white on blue, with dark borders on cyan;
the focused dialog button is yellow, dialogs have a cyan background with a
dark outline, contrasting buttons and a title row inside a continuous
line-drawing border, and weekends have a dark background. Monochrome and amber themes
retain their limited palette.

## Event editor

N or Enter opens a structured form. On small terminals it fills the screen
and scrolls as you move through the fields; on a large terminal it is a
bordered modal over the calendar. New and Edit use the same form. Title, Location and Description wrap across multiple editable rows and scroll as needed, without inserting line breaks into the saved text. All selection lists and input prompts remain inside the active editor region. Tab/Shift-Tab or Up/Down select fields.
Type directly into text fields. Enter opens a picker for a selector or time field,
inserts a newline in Location or Description, or advances from other text
fields. Space toggles all-day. Ctrl-S saves, Esc cancels. The Save, Cancel
and (for existing appointments) Delete buttons remain visible at the bottom
of the form. They can be clicked or reached with Tab and activated with
Enter; Left/Right moves between action buttons. A single appointment needs
one deletion confirmation; deleting multiple recurring occurrences needs
two, both defaulting to Cancel. Choose a scope before editing or deleting
a recurring event: this occurrence, this and following, or entire series.

Start and end time may be typed as HH:MM[:SS], or selected with Enter,
F2 or the Pick time button. Choose hour and minute with the arrows
or mouse; Tab or Left/Right switches columns; PgUp/PgDn moves five
steps. Enter or OK accepts, Esc or Cancel leaves the original value.
The end-time picker also supports No end (Ctrl-U), using the configured
default duration. Seconds can still be typed directly.

Fields: title, calendar, all-day, start date/time/timezone, end
date/time/timezone, recurrence, location, description, availability
(Busy/Free), visibility (default/public/private/confidential), attendees,
and reminders. Change the Calendar field to move an ordinary event or
whole series, or to choose the destination of a split series.

Date syntax: YYYY-MM-DD. Time syntax: HH:MM or HH:MM:SS (24-hour).
All-day dates in the editor use an **inclusive** end date; the file is
serialized with the required exclusive end. New events show the default
end date and time immediately. These fields follow changes to the start
(with default_duration added) until you edit the respective end field.
Blank timed end uses default_duration. For a timed event, an explicitly entered end time with
a blank end date means the start date. For zero-duration timed events,
Oddcal writes DTEND equal to DTSTART for Google Calendar interoperability.
RFC 5545 normally requires omission for zero-duration events, but Google
Calendar may interpret a missing end as a one-hour event. A blank end
in the editor still uses default_duration (normally zero). Nonzero
configured durations are written with the calculated end, and all-day
events retain their exclusive end-date convention. Timed events imported
without an end acquire one when saved; no existing files are rewritten
merely by opening or syncing the calendar.

Changing a timezone in the form changes the interpretation of the entered
wall-clock time, rather than converting the displayed clock to maintain
the instant. Start and end zones can differ, useful for travel. Timezones
are displayed relative to the configured local timezone in the calendar.
The editor shows the event's original zone and wall-clock values.

In the timezone picker, type a TZID, city, region, or country substring.
For example Newf finds America/St_Johns, Ottawa finds America/Toronto,
and Canberra finds Australia/Sydney. Current offsets for the selected
event date are displayed. The catalogue uses your local zoneinfo/zone.tab,
country names and a curated list of city aliases. Old systems use the
zones actually installed; aliases are not an exhaustive city database.
Eight recently used zones are remembered in ~/.oddcal-zones after saves.
UTC and local floating time are also available. A modern zoneinfo database
is strongly recommended on older Linux.

Repeat opens a dedicated recurrence form with frequency, interval,
individual weekday checkboxes (weekly), same date / ordinal weekday /
last weekday (monthly), and end options (never, occurrence count, date).
Use Ctrl-S to accept the repeat form, then Ctrl-S to save the event.
Existing rules outside the form's representable subset remain custom
RRULEs: they are not simplified without an explicit change. Advanced
rules can still be directly edited. Example:
FREQ=WEEKLY;INTERVAL=2;BYDAY=MO,WE.

### Recurrence relation and scope

The recurrence form shows the actual proposed RRULE. Its iCalendar data
entry displays the stored master RRULE, DTSTART, EXDATE, RDATE and detached
RECURRENCE-ID values (including cancelled exceptions), together with the
selected original slot. Date lists are displayed in normalized form.
Use Event > Edit recurrence to open the recurrence editor directly for an
existing appointment. For a recurring event, select Entire series or This
and following occurrences. The Repeat field in a this-occurrence edit
also offers those scopes, as well as Inspect recurrence relation. A scope
switch asks before discarding unsaved occurrence edits; an individual
occurrence cannot have its own RRULE. Save the recurrence form, then save
the event (Ctrl-S twice) to commit the change.

* This occurrence: a changed instance becomes a detached VEVENT with the
  same UID and the original RECURRENCE-ID, in the same resource. Moving it
  to another date does not change the RECURRENCE-ID. Deleting a generated
  occurrence adds EXDATE to its master. Deleting an existing exception
  marks that exception STATUS:CANCELLED.
* This and following: truncate the existing rule to a COUNT of preceding
  slots, and create a new UID with a rule beginning at the selected slot.
  Finite COUNT is partitioned (including excluded slots). RDATE, EXDATE
  and detached exceptions are partitioned by original identity, with future
  exceptions transferred to the new UID. A split at the very first slot
  is equivalent to editing the entire series.
* Entire series: edit the master; detached exceptions retain their own
  values. A complete same-UID resource can be moved or deleted.

Timing/rule changes to a series with exceptions are protected; split
without changing its recurrence anchor/rule first if future exceptions
exist. Splitting at a non-RRULE RDATE-only slot, editing detached-only
resources without a master, and series spread across multiple files are
protected. Stop sync while doing a split/move: each file write is atomic,
but the pair of file operations is not a filesystem transaction.

### Attendees and reminders

Attendees are a multiline field: one plain email address, friendly
`Full Name <email@example.org>`, or complete ATTENDEE property per line.
Named attendees are written with an iCalendar CN parameter; simple CN-only
properties are displayed in the friendly form on reopen. Properties with
other parameters (ROLE, PARTSTAT, etc.) remain visible and editable in
their original syntax. Unchanged attendees retain their original properties.

Press **F2** in Attendees (or click **Address Book F2**) to select someone
from Oddperson. The picker starts in its live filter; type a name, select a
contact and choose one email address if more than one is available. The
name and email are appended to the existing attendee list. Repeat for more
people. An already-present email is not added again, and cancelling leaves
the existing list unchanged. No contact files are modified.

The integration command is configurable in `~/.oddcalrc`:

    contact_picker = oddperson --pick-email

Oddperson must be on PATH and uses its own normal address-book configuration.
A custom command can replace it; it must run its UI on the terminal (not
stdout), emit exactly one UTF-8 `name<TAB>email<LF>` record on stdout and
exit zero after selection. Nonzero status cancels the operation. An empty
`contact_picker` disables the integration. The terminal is restored and
Oddcal redraws its editor when the child returns.

Oddcal does not deliver invitations or RSVP, and does not manage an
organizer; Google may apply scheduling behaviour when changes are synced.
Review shared events before syncing.

Reminders are comma-separated minutes before start, e.g. 5,30,1440.
0 means at the start. Set the field empty to clear supported alarms.
Oddcal reads/writes standard start-relative DISPLAY VALARM components
(whole minutes, up to 28 days before start). Other imported alarm types
are preserved, but neither edited nor fired.

While the TUI is running, a due reminder causes three terminal BELs,
three reverse-video flashes and a status-line appointment title. It works
in editors too, and uses the next day's reminders rather than continually
re-expanding events. Set reminders = off in ~/.oddcalrc to disable local
alerts without deleting VALARM. All-day alerts are relative to local
midnight. Terminal or SSH client settings determine audible/visual
behaviour. No daemon, missed-alert replay, or desktop notification service.

Title, Location and Description are edited directly in the form.
Enter inserts a real newline in Location and Description; Tab moves to the
next field. Enter on Title advances to the next field. Up/Down move within
wrapped lines where possible, then move between fields. Ctrl-S saves the
entire event; Esc cancels. The text clipboard works in text fields:
Ctrl-A selects all, Shift-Left/Right selects text, Ctrl-C copies, Ctrl-X
cuts, Ctrl-V pastes. If no selection is active, copy/cut acts on the entire
field. It is an in-app clipboard, not system clipboard integration.

### Reuse previous values

On Title, Location, Start zone or End zone, press **Ctrl-F** (or click the
History button where shown). Type a substring to filter previously used
values from all local calendars on or before the appointment's start day.
Results have one entry per distinct value, newest use first; the date is
the latest actual matching occurrence, including supported repeats and
exceptions. The event currently being edited is omitted. Enter or click
a result to replace the field; Esc leaves the field unchanged.
Recurring events use the selected occurrence's date unless the start date
has been changed in the form. Timezone history includes both start and end
zones, supports the same city/region aliases as the catalogue, and uses
the exact original TZID. Enter on a timezone field still opens the full
timezone catalogue.

### Address lookup (optional)

In the event editor's **Location** field, press **F2** or click
**Lookup F2** (where shown). Enter a public place name or address, then
choose a result to insert its full address. The selected result gets a
wrapped preview. Esc at either stage preserves your existing location.
Ctrl-F still opens the separate, offline location history.

The lookup is disabled until you configure a Nominatim-compatible search
endpoint in `~/.oddcalrc`, for example:

    nominatim_url = https://your-nominatim-server/search

Use your own Nominatim installation or an authorised compatible provider.
The optional runtime dependency is `curl` on PATH; nothing is linked into
Oddcal. Normal calendar use and address history remain fully offline.
Lookups send only the search text you explicitly enter (the prompt starts
empty), not the appointment or its existing location. Do not submit private,
personal or confidential data to a public service.

The lookup issues at most one request per second per running Oddcal process,
requests up to ten results, caches the most recent query in memory, and times
out after ten seconds. It does not perform autocomplete, recurring requests,
bulk geocoding or unsolicited network traffic. Responses are bounded to
128 KiB and only the display address is used. Results include OpenStreetMap
attribution; network or parsing errors leave the Location field unchanged.

If you independently choose to use the public OSM Foundation Nominatim
server, first read and comply with its [usage policy](https://operations.osmfoundation.org/policies/nominatim/).
The limit applies to aggregate application traffic, not just a single
process; the operator must ensure compliance across processes and users.
Use a private or authorised provider for larger deployments. The endpoint
can be switched or disabled without rebuilding Oddcal.

### Event clipboard

Ctrl-C copies the selected **occurrence** (title, time, location, description,
availability and visibility), not the entire repeat series. Go to the
destination date and Ctrl-V; choose calendar if necessary. The new event
has a new UID and no repeat rule, attendees, alarms or other ancillary
properties. The original is untouched.

Ctrl-X marks an editable non-recurring, non-detached event for a pending move;
it is not removed from disk. Go to the destination date, Ctrl-V and confirm.
The original event's UID and other original properties are retained, and
the dates are shifted in its original calendar (use Edit > Calendar field for a cross-calendar move). Source changes since the cut are detected and refused.
This makes cut/paste safer with synchronization. The event and text
clipboards are separate, in-memory only.

## Command-line interface

Global options precede the command:

    oddcal --path ~/.local/share/calendars calendars
    oddcal zones Newf
    oddcal --timezone America/Toronto list --from 2027-01-01 --days 14
    oddcal list --query dentist --days 90
    oddcal list --from yesterday --through "next monday" \
        --title-query '"team meeting"' --location-query "north office"

List prints tab-separated UID, calendar, local start, local end, title,
location. The date range selects expanded occurrences, so repeating
events share their master UID. Tabs/newlines/backslashes in text are
escaped. calendars prints display name and directory. zones prints
installed timezone matches and offsets. All CLI operations use the
same calendar engine as the TUI.

To open just the interactive event editor, omit `--start`:

    oddcal new --calendar ToDo --title "Call dentist" --notes "Ask about Thursday"

This requires a terminal. The editor starts with the supplied title, notes
(and optional location) and destination calendar, and supports its usual
date/time pickers. Ctrl-S saves and exits zero, printing the UID; Esc exits
nonzero without creating an appointment. The terminal is restored on return,
so another TUI can invoke this command and redraw itself. With `--start`,
the existing noninteractive CLI works as before.

Create an appointment and capture the newly generated UID:

    uid=$(oddcal new --calendar Personal \
        --title "Call Newfoundland" \
        --start "2027-01-04T09:00" --end "2027-01-04T10:00" \
        --tz America/St_Johns --location "Phone" \
        --notes "Ask about plans" --availability busy --visibility private)

    oddcal show "$uid" --calendar Personal
    oddcal edit "$uid" --calendar Personal --title "Rescheduled call"
    oddcal edit "$uid" --calendar Personal \
        --start "2027-01-05T11:30" --end "2027-01-05T12:00"
    oddcal delete "$uid" --calendar Personal

Relative dates are supported wherever an ISO date is accepted:

    uid=$(oddcal new --calendar Personal --title "Dentist" \
        --start "tomorrow 09:00" --end 10:30)
    oddcal edit "$uid" --calendar Personal --start "next monday 14:00"
    oddcal list --from today --through tomorrow --query "dentist"

Dates: today, tomorrow, yesterday, next/last/this weekday, bare weekday,
next/last week, and ISO dates; append HH:MM[:SS] for a timed event.
Weekday names may be abbreviated. Next/last weekday are strictly future/past;
this weekday refers to the current Monday–Sunday week. Relative dates are
resolved in the relevant timezone, not the focused calendar date. A time-only
end uses the start date; for an overnight event specify the end date explicitly.
List accepts --query (all three fields), --title-query, --description-query
(or --notes-query), --location-query and --calendar; all supplied filters apply.
--through is inclusive (maximum list range 3660 days).

A successful new, edit or delete prints the stable UID. Nonzero exit status
indicates failure. Mutating commands are refused under --read-only.
Calendar may be a unique display name, directory basename or full path;
specify it when multiple calendars are present for new and no default is configured, or when a UID
exists in multiple calendars. Edit changes only supplied fields. Changing
start without end moves the end to preserve the old interval where
possible. --end "" applies default_duration. CLI all-day --end is
exclusive, unlike the TUI. --tz sets the zone for start/end wall times;
--end-tz sets a different end zone. A timestamp ending Z is UTC.
Use --rrule with an RFC RRULE string (or "" to remove it), --location,
--notes (alias --description), --availability busy/free, --visibility default/public/private/
confidential. CLI show/edit/delete target the master, not an individual
generated occurrence; delete is an explicit noninteractive mutation.

The older CLI remains:

    oddcal --date 2027-01-01 --agenda 7

### Scoped CLI operations (0.8)

The UID printed by new/edit is the resulting resource UID. Specify the
original recurrence slot (not a detached instance's modified start).
For timed series, a date alone means the master's original wall-clock
time; use an ISO date/time for an explicit slot. An occurrence without
an explicit scope defaults to one.

    oddcal edit UID --scope one --occurrence 2027-01-15 --title "Changed appointment"
    oddcal delete UID --scope one --occurrence 2027-01-17
    oddcal edit UID --scope following --occurrence 2027-01-19 --title "New series"
    oddcal delete UID --scope following --occurrence 2027-01-19
    oddcal edit UID --calendar Personal --move-to Work
    oddcal edit UID --reminders 5,30 --attendees alice@example.org
    oddcal edit UID --reminders "" --attendees ""

The --calendar option identifies the source; --move-to selects a new
destination. Without a scope, edit/delete act on the entire series.
CLI deletion has no interactive confirmation. show reports attendee
properties, reminders, unsupported alarm count and recurrence date lists.

## Changes in 0.9

### Undo and event history

Ctrl-Z (Event > Undo) reverses the latest successful local mutation.
Repeated Undo walks backwards through the journal, across restarts.
A split series, calendar move or bulk edit is one undoable transaction.
Event > Event history (H) shows actions in newest-first order; Enter on
an action displays the full before/after iCalendar resources. From CLI:

    oddcal history
    oddcal history 1
    oddcal undo

Journal records include exact resource images, operation, time, and status;
they are kept outside the synced vdir in ~/.oddcal-journal, in private
directories (0700) and private files (0600). They are not encrypted, and
contain the old calendar contents, including deleted appointments.
There is no automatic pruning or redo. Back up or securely dispose of
the journal according to your retention needs. Each transaction has a
limit of 1000 resources / 8 MiB snapshot data to bound memory use.

Every mutation first checks calendar permissions and the on-disk version,
stages the intended edits, then writes a pending journal record before
touching resources. Each file is replaced atomically; a multi-file
transaction is not an atomic filesystem operation. A failed write rolls
back changes where the expected snapshots still match. Incomplete
transactions are retained as .pending or .undoing; Oddcal blocks further
writes until they are reviewed. History can display the before/after
images even for these records. Stop vdirsyncer, back up the affected
resource directory and inspect/recover the files before clearing an
incomplete record. Do not blindly delete the journal.

Undo deliberately refuses if an affected file changed since the recorded
operation, even if the difference came from Google/vdirsyncer metadata.
It also refuses when the calendar is now read-only. It never overwrites
a changed file just to make the previous snapshot fit. For the same reason
there is no arbitrary out-of-order undo. Undo is local; only a subsequent
vdirsyncer sync sends changes to the server.

### Embedded timezone definitions

Imported VCALENDAR VTIMEZONE components are read before the events, even
when they follow the VEVENT. STANDARD and DAYLIGHT observances with
DTSTART, TZOFFSETFROM, TZOFFSETTO, common YEARLY RRULEs (including ordinal
weekdays), fixed transitions and local RDATEs are interpreted. Embedded
definitions are scoped to their original resource; different calendars
can legitimately use the same TZID with different definitions. Identical
definitions share a cached transition table. Existing timezone components
are retained on edits, split and move; Duplicate carries its referenced
definitions into the new resource.

Unsupported observance rules or invalid offsets are protected rather than
silently replaced by host timezone data. New IANA-zone events still rely
on the system zoneinfo database; full VTIMEZONE generation for new IANA
zones, subdaily observance rules and historical transitions outside the
platform time range are not implemented. Templates and ordinary
clipboard operations require installed zones rather than embedded ones.

### Recurrence management

Press J on a selected event to inspect the stored recurrence relation.
E opens the management list: add a new RDATE, remove an existing additional
date, restore an EXDATE or remove a detached modification/cancellation to
return to the master-generated occurrence. Every change is journalled.
An additional date with a detached override must have the override
restored first. CLI:

    oddcal restore UID --occurrence 2027-03-15
    oddcal rdate-add UID --occurrence 2027-03-16T09:00
    oddcal rdate-remove UID --occurrence 2027-03-16T09:00

### Interaction and productivity

* An empty time cell in Day, Three day, Week or Two week opens New event
  at the displayed time (rounded down to a quarter-hour). Existing events
  still open Edit; headers and mini-calendars select dates. There is no drag.
* The current time is marked on today's timeline and refreshed each minute.
* B opens a duplicate of the current occurrence; it is a new single event
  with a new UID. Attendees are not copied automatically.
* Event > Save as template stores the event's title, notes, location,
  calendar, timezone, wall-clock times, duration, rule and reminders. M
  opens a selected template at the focused date in the regular editor.
  Templates are named local files in ~/.oddcal-templates, not calendar
  events. Attendees and recurrence exceptions are not copied. Review
  any absolute UNTIL date when reusing a recurring template.
* In Advanced Search, F2 toggles case-insensitive POSIX extended regular
  expression matching for the title, description and location fields.
  The default remains the keyword/quoted-phrase search.
* Advanced results: Space or click the checkbox marks entries; Ctrl-A
  marks all; B opens bulk operations (replace title, location, description,
  reminders, move calendar, delete). The selection is explicit and
  confirmed. Recurring masters are treated as entire series; detached
  results, protected calendars and unsupported events are refused rather
  than silently altered. A successful batch is one journal entry.
* Slow loading, recurrence expansion and bulk work display a throttled
  activity spinner only after a short delay.

## Data integrity and iCalendar support

- Unfolds iCalendar lines, reads/writes escaped text, date-only, UTC, floating
  time and known IANA TZIDs. Supports DTSTART, DTEND, DURATION, UID,
  SUMMARY, DESCRIPTION, LOCATION, DTSTAMP, SEQUENCE, STATUS:CANCELLED,
  TRANSP and CLASS.
- Recurrence: DAILY/WEEKLY/MONTHLY/YEARLY, INTERVAL, COUNT, UNTIL, WKST,
  BYDAY (ordinal weekdays included), BYMONTH, BYMONTHDAY, BYSETPOS,
  ordinary RDATE/EXDATE, detached RECURRENCE-ID.
- Preserves untouched properties and nested components, e.g. VALARM and
  Google extension metadata, in existing resources. Detects disk changes
  before editing/deletion. Writes temporary file then atomic rename
  (or no-clobber link for new resources).
- Attendee properties and start-relative DISPLAY reminders can be edited;
  other alarms and unknown properties are preserved. Unsupported temporal
  properties remain protected.
- Scoped occurrence editing/deletion and splitting preserve the recurrence
  set subject to the protection rules above. Whole-resource move is supported.
- Not yet implemented: arbitrary VTIMEZONE observance recurrence or generation for new IANA zones, subdaily frequencies, BYHOUR/BYMINUTE/BYSECOND/
  BYWEEKNO/BYYEARDAY, EXRULE, period-valued RDATE, RANGE=THISANDFUTURE,
  invitations/RSVP, conferencing, attachments, VTODO, filesystem watching,
  calendar creation/deletion, system clipboard.
- Unknown zones are skipped with import warning; unsupported rules show
  the base occurrence with warning. Traditional 32-bit time_t parsing
  is limited to 1902–2037. 486 speed/memory are still unmeasured; data
  is loaded in memory and zones come from the system's installed files.

## Shared Oddoffice source layout

Build from the `oddcal/` directory with `make` as before. The package
includes sibling `common/` files so it also builds without Oddtext or
Oddsheet installed. In the Oddoffice monorepo keep only one copy of the
common files alongside the three application directories. The existing
ODF buffer interface has been moved to `common/bytebuf.h` without changing
its layout or functions. The shared appearance module no longer depends
on an ODF header or any ODF parsing code.

The companion integration patch is based on Oddtext 0.9.9pl7, the
corresponding Oddsheet tree, and Oddcal 0.7pl2. It also switches the other
two apps' mouse wrappers to the common functions, retaining drag reporting
for their text and cell selection, and adds Oddcal to the top-level build, test,
install and clean targets. Apply from the Oddoffice root with
`patch -p1`. For a standalone installation use the source archive instead.

## Regression tests

    make test
    python3 tests/test_tui.py
    python3 tests/test_edit_tui.py
    python3 tests/test_zone_tui.py
    python3 tests/test_mouse_repeat.py
    python3 tests/test_popup_tui.py
    python3 tests/test_history_tui.py
    python3 tests/test_redraw_actions_tui.py
    python3 tests/test_search_cli.py
    python3 tests/test_advanced_search_tui.py
    python3 tests/test_agenda_selection_tui.py
    python3 tests/test_appearance_tui.py
    python3 tests/test_recurrence_mutations.py
    python3 tests/test_reminder_tui.py
    python3 tests/test_scope_tui.py
    python3 tests/test_journal_tz.py
    python3 tests/test_productivity_tui.py

The optional Python PTY tests are developer-only, not runtime dependencies.
They exercise all seven views, live resize, interactive UID-preserving
title edit, event copy/cut/paste, global search, text clipboard and timezone
picker on a 40x18 terminal, multiline editing and event history reuse. The C/shell tests cover recurrence and DST,
exceptions, preserved metadata, CLI create/edit/delete/list/show, timezone
matching, zero-duration events and overlap-lane allocation. The new search
regressions exercise relative dates, case-insensitive queries, exact phrases,
independent field filters, calendar selection and recurring occurrence dates.

## Terminal redraws

All UI primitives paint into a RAM surface; only final changed cells are
sent to the terminal at each input wait. Calendar backgrounds are cached
while editing and opening menus. This avoids blanking and repainting the
underlying calendar, including with VT100 graphics and UTF-8 wide characters.
Ctrl-L invalidates the sent-screen cache and forces a complete repaint.
Terminal resizing and theme changes refresh the necessary cells.
Typical 80x25 screen buffers consume about 141 KiB. No extra runtime
libraries are needed. In a development PTY benchmark at 101x78,
typing one character in an appointment title generated 23 bytes in 0.6
versus 23,192 in 0.5; a cursor-only move generated 8 bytes. Actual old
hardware performance depends on the terminal and machine.

## Mouse support

Options > Mouse support immediately toggles reporting on/off, as in Oddtext and Oddsheet; persist via `mouse = auto` (or on/off)
in ~/.oddcalrc. --mouse and --no-mouse override the preference. Auto detects
common xterm-compatible terminals. Oddcal understands xterm SGR coordinates
and classic X10 mouse reports, with no ncurses or gpm dependency. Click
mini-calendar dates and day headers to navigate. A single click on an
event opens its editor, or read-only details for protected events.
Pull-down menus use the selected line drawing style.
Click menu tabs and menu choices, form fields, selectors, search/timezone
results and recurrence weekdays. Wheel scrolls events or navigates dates
according to the active view; in lists it moves the selection. Keyboard
commands continue to work. Terminal mouse reporting is disabled at exit.
Native Linux console mouse requires a terminal that supplies compatible
reports (there is no direct gpm device handling).

Selection restoration now uses the resource path, UID and occurrence
identity rather than the row index when reloading or resizing. A save
selects the saved occurrence/resource when possible. This prevents a
reordered list from silently editing an adjacent event.

## Oddoffice integration

Ctrl-N, Alt-Q, Ctrl-F, Alt-;, F1 and Ctrl-Z follow the suite defaults.
Existing single-letter commands remain available. `--keybindings` lists
effective bindings; `--default-config` prints a template. See
[suite configuration](../README.md#shared-appearance-and-keyboard-configuration).

Help > Using Oddcal (F1), Key bindings and About Oddcal open scrollable
read-only full-screen pages. Key bindings shows the actual configured shortcuts.

A pip (asterisk on non-Unicode terminals) in View marks the current view; Options marks active mouse reporting and calendar colours. Recurring events use a circular arrow where supported, or [R] otherwise.

## Calendar UI refinements

Options > Manage calendars groups visibility, colour and the default destination.
Visibility is session-local; colour and default destination are saved in the local
configuration. Automatic default clears the explicit destination. Read-only
calendars cannot be selected as the default. Changes take effect individually.
The appointment editor summarises supported recurrence rules; custom rules
remain available in the recurrence editor. Advanced Search provides a visible
search-mode selector (F2 also works) and Clear criteria. Conflicting edits
show excerpts of the draft and disk values for the first conflicting field;
Cancel retains your draft and OK reloads the appointment.


### Custom day backgrounds

The shared palette settings can also be placed in `~/.oddcalrc`:

```ini
palette.classic.weekday.bg = blue
palette.classic.weekend.bg = black
palette.classic.weekday-head.fg = white
palette.classic.weekend-head.fg = yellow
```

Day background overrides cover calendar body, grid and date headings; explicit
`weekday-grid`, `weekday-head`, `weekend-grid` and `weekend-head` overrides
can refine them. Selection and today retain highlight colours, and coloured
appointments retain their calendar colours. See the suite README for the
complete list of palette roles.


### Date and time pickers

Appointment start and end date fields accept ISO dates, relative dates or
the shared calendar picker (Enter, F2, or **Pick date**). The calendar
picker uses arrow keys to move by day/week, PageUp/PageDown to change
month, y/Y to change year, T to select today, and Enter to accept.
Click a day and OK to accept with the mouse. Esc cancels. Where an empty
date is permitted, Ctrl-U clears it. Time fields still accept direct
typing or the hour/minute picker (Enter or F2).

Go to Date, recurrence end dates and Add RDATE prompts offer F2 or a
Pick date button while preserving ordinary typed input and Enter to
accept. Timed RDATE prompts also offer F3 / Pick time; leaving the time
unspecified retains the master event's time. In Advanced Search, Enter,
F3 or the Pick date button opens the same date picker (F2 still toggles
search mode).

The recurrence editor displays both Occurrences and End date. Editing
either field selects that end condition and calculates the other
according to the proposed rule. An end date is inclusive; the actual
last occurrence may fall earlier. Counts are generated RRULE slots,
including DTSTART, before individual exceptions and additional dates.
The preview uses the calendar matching engine, with a 100-year scan
limit for complex or sparse rules (simple daily COUNT uses arithmetic).
A rule extending beyond the preview range remains editable. WKST is
preserved in guided rules; switching from an advanced custom RRULE to
a guided frequency requires confirmation.
