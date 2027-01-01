"""Unicode and ASCII menu pips, recurrence marks and the recalculate command."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import pexpect

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "oddcal" / "tests"))
from tty_screen import Screen

with tempfile.TemporaryDirectory() as td:
    home = Path(td)
    cal = home / "personal"
    cal.mkdir()
    notes = home / "notes"
    notes.mkdir()
    (notes / "test.md").write_text("Hello\n")
    sheet = home / "test.ods"
    rc = home / ".oddofficerc"
    rc.write_text("mouse = on\nborders = vt100\n")
    env = dict(os.environ, HOME=td, TERM="xterm", LC_ALL="C.UTF-8", TZ="UTC")
    for name in ("ODDOFFICE_CONFIG", "ODDTEXT_CONFIG", "ODDSHEET_CONFIG", "ODDCAL_CONFIG", "ODDJOB_CONFIG"):
        env.pop(name, None)
    calcmd = [str(ROOT / "oddcal" / "oddcal"), "--path", str(cal), "--timezone", "UTC"]
    sheetcmd = [str(ROOT / "oddsheet" / "oddsheet"), str(sheet)]
    subprocess.check_call(calcmd + ["new", "--title", "Weekly event", "--start", "2027-01-04T09:00",
                                     "--rrule", "FREQ=WEEKLY;COUNT=3"], env=env)
    subprocess.check_call(sheetcmd + ["--set", "A1", "=2+3", "--save"], env=env)
    original = sheet.read_bytes()
    def exercise(cmd, locale, name, mark):
        child = pexpect.spawn(cmd[0], cmd[1:], env=dict(env, LC_ALL=locale), dimensions=(34, 120), timeout=5)
        screen = Screen(34, 120)
        def wait(text):
            deadline = time.monotonic() + 5
            while time.monotonic() < deadline:
                try:
                    screen.feed(child.read_nonblocking(65536, timeout=.1))
                except pexpect.TIMEOUT:
                    pass
                if text.encode() in screen.snapshot():
                    return
            raise AssertionError((name, locale, text, screen.snapshot().decode()))
        try:
            wait(name.capitalize())
            if name == "oddcal":
                wait("Weekly event " + ("↻" if locale != "C" else "[R]"))
            child.send(b"\x1bo")
            wait("Mouse support")
            row = next(row for row in screen.snapshot().decode().splitlines() if "Mouse support" in row)
            assert mark in row, (name, locale, row)
            child.send(b"\x1b")
            # Let the bare escape sequence expire before opening another menu.
            time.sleep(.25)
            if name == "oddsheet":
                child.send(b"\x1ba")
                wait("Recalculate")
                child.send(b"a")
                wait("Workbook recalculated")
                child.send(b"\x0c") # Ctrl-L clears the previous status.
                wait("Style: (default)")
                child.send(b"\x12") # Ctrl-R
                wait("Workbook recalculated")
                child.send(b"\x1bq")
                child.expect(pexpect.EOF)
                assert sheet.read_bytes() == original
        finally:
            child.close(force=True)
    for locale, mark in (("C.UTF-8", "•"), ("C", "*")):
        for name, args in (("oddtext", []), ("oddsheet", [str(sheet)]),
                           ("oddcal", calcmd[1:] + ["--date", "2027-01-04"]),
                           ("oddjob", [str(notes)])):
            exercise([str(ROOT/name/name)] + args, locale, name, mark)
print("All four menu pips, calendar repeat glyph and Oddsheet recalculate passed.")
