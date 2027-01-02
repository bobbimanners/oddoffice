#!/usr/bin/env python3
"""PTY integration between Oddcal and Oddperson, using disposable files."""
import os
import shlex
import subprocess
import sys
import tempfile
import time
from pathlib import Path

import pexpect
from tty_screen import Screen

suite = Path(__file__).resolve().parents[2]
app = suite / "oddcal" / "oddcal"
person = suite / "oddperson" / "oddperson"
if not person.is_file():
    print("Skipping cross-app contact-picker test: build Oddperson first.")
    sys.exit(0)


def wait_screen(ch, text):
    if not hasattr(ch, "screen"):
        ch.screen = Screen(40, 120)
    stop = time.monotonic() + 8
    while time.monotonic() < stop:
        try:
            ch.screen.feed(ch.read_nonblocking(65536, timeout=.15))
        except pexpect.TIMEOUT:
            if text.encode() in ch.screen.snapshot():
                return
    raise AssertionError((text, ch.screen.snapshot()))


with tempfile.TemporaryDirectory() as tmp:
    home = Path(tmp)
    cal = home / "calendar"
    contacts = home / "contacts"
    cal.mkdir()
    contacts.mkdir()
    card = contacts / "ada.vcf"
    card.write_text('BEGIN:VCARD\nVERSION:3.0\nUID:ada\nFN:Ada "Ace" ^ Montréal\n'
                    'N:Montréal;Ada;;;\nEMAIL;TYPE=HOME:ada@example.test\n'
                    'EMAIL;TYPE=WORK:work@example.test\nEND:VCARD\n')
    (contacts / "bob.vcf").write_text("BEGIN:VCARD\nVERSION:3.0\nUID:bob\n"
                                    "FN:Bob Example\nN:Example;Bob;;;\n"
                                    "EMAIL:bob@example.test\nEND:VCARD\n")
    (contacts / "no.vcf").write_text("BEGIN:VCARD\nVERSION:3.0\nUID:no\n"
                                   "FN:No Email\nN:Email;No;;;\nEND:VCARD\n")
    original = {p: p.read_bytes() for p in contacts.glob("*.vcf")}
    env = dict(os.environ, HOME=tmp, TERM="xterm", LC_ALL="C.UTF-8",
               PATH=str(person.parent) + os.pathsep + os.environ["PATH"],
               ODDPERSON_CONFIG=str(home / ".oddpersonrc"),
               ODDCAL_CONFIG=str(home / ".oddcalrc"),
               ODDOFFICE_CONFIG=str(home / ".oddofficerc"))
    (home / ".oddpersonrc").write_text("path = " + str(contacts) + "\n")
    (home / ".oddcalrc").write_text("mouse = on\n")
    cmd = [str(app), "--path", str(cal), "--timezone", "UTC"]

    def cli(*args):
        return subprocess.check_output(cmd + list(args), env=env, text=True)

    def spawn(args):
        return pexpect.spawn(str(app), cmd[1:] + args, env=env,
                             dimensions=(40, 120), timeout=8)

    # Standalone picker: terminal UI must not contaminate stdout.
    output = home / "picked"
    script = "exec " + shlex.quote(str(person)) + " --pick-email > " + shlex.quote(str(output))
    ch = pexpect.spawn("/bin/sh", ["-c", script], env=env, dimensions=(40, 120), timeout=8)
    try:
        wait_screen(ch, "Select email contact")
        ch.send("Ada\r")
        wait_screen(ch, "Choose email address")
        ch.send("\x1b[B\r")
        ch.expect(pexpect.EOF)
        ch.close()
        assert ch.exitstatus == 0
        assert output.read_text() == 'Ada "Ace" ^ Montréal\twork@example.test\n'
    finally:
        ch.close(force=True)

    # Create an event with a raw attendee carrying participation metadata.
    uid = cli("new", "--title", "Meeting", "--start", "2027-01-04T09:00",
              "--attendees", 'ATTENDEE;CN="Existing";PARTSTAT=ACCEPTED:mailto:old@example.test').strip()
    ch = spawn(["--date", "2027-01-04"])
    try:
        wait_screen(ch, "Meeting")
        ch.send("\r")
        wait_screen(ch, "Edit event")
        ch.send("\t" * 14)
        wait_screen(ch, "F2 Address Book")
        # Invoke via mouse, then cancel. Existing attendee is unchanged.
        x, y = ch.screen.find("[Address Book F2]")
        ch.send("\x1b[<0;%d;%dM" % (x + 1, y))
        wait_screen(ch, "Select email contact")
        ch.send("\x1b")
        wait_screen(ch, "Address book cancelled")
        # No email contact cannot be selected.
        ch.send("\x1bOQ")
        wait_screen(ch, "Select email contact")
        ch.send("No Email\r")
        wait_screen(ch, "no usable email address")
        ch.send("\x1b")
        wait_screen(ch, "Address book cancelled")
        # Choose a specific email and preserve the full display name.
        ch.send("\x1bOQ")
        wait_screen(ch, "Select email contact")
        ch.send("Ada\r")
        wait_screen(ch, "Choose email address")
        ch.send("\x1b[B\r")
        wait_screen(ch, "Attendee added")
        wait_screen(ch, 'Ada "Ace" ^ Montréal <work@example.test>')
        # Duplicate selection must not append a second copy.
        ch.send("\x1bOQ")
        wait_screen(ch, "Select email contact")
        ch.send("Ada\r")
        wait_screen(ch, "Choose email address")
        ch.send("\x1b[B\r")
        wait_screen(ch, "already an attendee")
        # Add someone else.
        ch.send("\x1bOQ")
        wait_screen(ch, "Select email contact")
        ch.send("Bob\r")
        wait_screen(ch, "Attendee added")
        wait_screen(ch, "Bob Example <bob@example.test>")
        ch.send("\x13")
        wait_screen(ch, "Event saved")
        ch.send("\x1bq")
        wait_screen(ch, "Exit Oddcal")
        ch.send("o")
        ch.expect(pexpect.EOF)
    finally:
        ch.close(force=True)

    text = cli("show", uid)
    assert 'ATTENDEE;CN="Existing";PARTSTAT=ACCEPTED:mailto:old@example.test' in text
    assert 'ATTENDEE;CN="Ada ^\'Ace^\' ^^ Montréal":mailto:work@example.test' in text, text
    assert 'ATTENDEE;CN="Bob Example":mailto:bob@example.test' in text
    assert text.count("work@example.test") == 1
    assert original == {p: p.read_bytes() for p in contacts.glob("*.vcf")}
    # Reopen the event; named attendees display in friendly form.
    ch = spawn(["--date", "2027-01-04"])
    try:
        wait_screen(ch, "Meeting")
        ch.send("\r")
        wait_screen(ch, "Edit event")
        ch.send("\t" * 14)
        wait_screen(ch, 'Ada "Ace" ^ Montréal <work@example.test>')
        ch.send("\x13")
        wait_screen(ch, "Event saved")
        ch.send("\x1bq")
        wait_screen(ch, "Exit Oddcal")
        ch.send("o")
        ch.expect(pexpect.EOF)
    finally:
        ch.close(force=True)
    assert cli("show", uid).split("attendees\t", 1)[1] == text.split("attendees\t", 1)[1]
print("Oddperson contact picker and Oddcal attendee integration passed.")
