#!/usr/bin/env python3
"""New timed events show and follow default ends until explicitly edited."""
import os
import tempfile
import subprocess
from pathlib import Path
import pexpect
from tty_screen import Screen
import time

os.chdir(Path(__file__).resolve().parent.parent)
with tempfile.TemporaryDirectory() as td:
    home = Path(td)
    folder = home / "personal"
    folder.mkdir()
    env = dict(os.environ, HOME=td, TERM="xterm", LC_ALL="C.UTF-8", TZ="UTC")
    for name in ("ODDCAL_CONFIG", "ODDOFFICE_CONFIG"):
        env.pop(name, None)
    cmd = ["./oddcal", "--path", str(folder), "--timezone", "UTC"]
    def run(duration, title, keys, start, end):
        (home / ".oddcalrc").write_text("default_duration = %d\n" % duration)
        ch = pexpect.spawn(cmd[0], cmd[1:] + ["--date", "2027-01-04"],
                           env=env, dimensions=(45, 140), timeout=3)
        screen = Screen(45, 140)
        def wait_for(text):
            end = time.monotonic() + 5
            while time.monotonic() < end:
                try:
                    screen.feed(ch.read_nonblocking(65536, timeout=.1))
                except pexpect.TIMEOUT:
                    pass
                if text.encode() in screen.snapshot():
                    return
            raise AssertionError(screen.snapshot().decode())
        try:
            wait_for("Oddcal")
            ch.send("n")
            wait_for("New event")
            ch.send(title + keys)
            wait_for("Event saved")
            ch.send("\x1bq")
            wait_for("Exit Oddcal")
            ch.send("o")
            ch.expect(pexpect.EOF)
        finally:
            ch.close(force=True)
        file = next(f for f in folder.glob("*.ics") if "SUMMARY:" + title in f.read_text())
        content = file.read_text()
        assert "DTSTART:" + start in content, content
        assert "DTEND:" + end in content, content

    run(0, "Follow start", "\t"*3 + "\x152027-01-06\t\x1513:25\x13",
        "20270106T132500Z", "20270106T132500Z")
    run(0, "Custom end", "\t"*4 + "\x1514:05" + "\t"*3 + "\x1515:45" +
        "\x1b[Z"*3 + "\x1513:30\x13", "20270104T133000Z", "20270104T154500Z")
    run(30, "Midnight rollover", "\t"*4 + "\x1523:50\x13",
        "20270104T235000Z", "20270105T002000Z")
print("Default ends follow typed start, preserve custom end and roll over midnight.")
