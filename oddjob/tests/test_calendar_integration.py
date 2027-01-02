#!/usr/bin/env python3
"""Exercise Oddjob -> Oddcal creation, cancellation and persistent metadata."""
import os
import subprocess
import tempfile
from pathlib import Path
import pexpect

suite = Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory() as tmp:
    home = Path(tmp)
    notes = home / "notes"
    cal = home / "cal"
    notes.mkdir()
    cal.mkdir()
    (cal / "displayname").write_text("ToDo\n")
    note = notes / "Test.md"
    body = "- [ ] Call someone\nLiteral $HOME; `no shell expansion`\n"
    note.write_text("---\ntitle: Test\npinned: true\n---\n" + body)
    env = dict(os.environ, HOME=tmp, TERM="xterm", LC_ALL="C.UTF-8",
               PATH=str(suite / "oddcal") + os.pathsep + os.environ["PATH"],
               ODDJOB_CONFIG=str(home / ".oddjobrc"),
               ODDCAL_CONFIG=str(home / ".oddcalrc"),
               ODDOFFICE_CONFIG=str(home / ".oddofficerc"))
    (home / ".oddcalrc").write_text("path = " + str(cal) + "\ntimezone = UTC\n")
    cmd = [str(suite / "oddcal" / "oddcal"), "new", "--calendar", "ToDo", "--title", "No tty"]
    result = subprocess.run(cmd, env=env, stdin=subprocess.DEVNULL, capture_output=True)
    assert result.returncode != 0 and not list(cal.glob("*.ics"))
    ch = pexpect.spawn(str(suite / "oddjob" / "oddjob"), [str(notes)],
                       env=env, dimensions=(40, 120), timeout=6)
    try:
        ch.expect("Oddjob")
        # Select note rather than the category.
        ch.send("\x1b[B")
        ch.expect("Copy to Calendar")
        ch.send("Y")
        ch.expect("New event")
        ch.send("\x1b")
        ch.expect("Calendar copy cancelled or failed")
        assert "calendar_event:" not in note.read_text()
        assert not list(cal.glob("*.ics"))
        ch.send("Y")
        ch.expect("New event")
        ch.send("\t" * 3 + "\x152027-01-06\t\x1513:25\x13")
        ch.expect("Copied to calendar")
        contents = note.read_text()
        assert "calendar_event: true" in contents and "pinned: true" in contents
        assert contents.endswith(body)
        events = list(cal.glob("*.ics"))
        assert len(events) == 1
        ics = events[0].read_text()
        assert "SUMMARY:Test" in ics and "DTSTART:20270106T132500Z" in ics, ics
        assert "Literal $HOME" in ics and "no shell expansion" in ics, ics
        ch.send("Y")
        ch.expect("Already copied to calendar")
        ch.send("\x1b")
        assert len(list(cal.glob("*.ics"))) == 1
    finally:
        ch.close(force=True)
print("Oddjob/Oddcal interactive copy, cancel, date/time, and flag passed.")
