"""Existing event recurrence editor: direct menu, scope switch and cancel."""
import os, pty, fcntl, termios, struct, subprocess, time, select, tempfile
from pathlib import Path
from tty_screen import Screen
os.chdir(Path(__file__).resolve().parent.parent)
with tempfile.TemporaryDirectory() as td:
    env = dict(os.environ, HOME=td, TERM="xterm", LC_ALL="C.UTF-8")
    env.pop("DISPLAY", None)
    folder = Path(td)/"personal"; folder.mkdir()
    cmd = ["./oddcal", "--path", str(folder), "--timezone", "America/Toronto", "--mouse"]
    def cli(*args):
        return subprocess.check_output(cmd+list(args), env=env, text=True).strip()
    uid = cli("new", "--title", "Daily recurrence", "--start", "2027-01-04T09:00",
              "--end", "10:00", "--rrule", "FREQ=DAILY;COUNT=5")
    m,s = pty.openpty()
    fcntl.ioctl(s, termios.TIOCSWINSZ, struct.pack("HHHH",45,140,0,0))
    p = subprocess.Popen(cmd+["--date","2027-01-04"], stdin=s, stdout=s, stderr=s, env=env)
    os.close(s)
    screen = Screen(45,140)
    def get(t=.18):
        out=b""; deadline=time.monotonic()+t
        while time.monotonic()<deadline:
            if select.select([m],[],[],.03)[0]:
                try: out+=os.read(m,65536)
                except OSError: break
        screen.feed(out)
    def send(v,t=.18):
        os.write(m,v); get(t)
    def has(text):
        assert text.encode() in screen.snapshot(), (text, screen.snapshot().decode())
    def show(): return cli("show",uid)
    def interval(number):
        send(b"\t\r"); has("Repeat every N units")
        send(b"\x15"+str(number).encode()+b"\r")
        send(b"\x13")
    try:
        get()
        send(b"\r"); has("Edit recurring event")
        send(b"1"); has("Edit event - this occurrence")
        send(b"\t"*9); send(b"\r"); has("Recurrence options")
        send(b"1"); has("Repeat event")
        interval(2); has("Edit event")
        send(b"\x13"); has("Event saved")
        assert "INTERVAL=2" in show(),show()
        # Direct menu entry, and cancel the event form after staging a change.
        send(b"\x1be"); has("Edit recurrence")
        send(b"r"); has("Recurrence options")
        send(b"1"); has("Repeat event")
        interval(3)
        send(b"\x1b")
        assert "INTERVAL=2" in show(),show()
        # A dirty occurrence draft is not silently discarded.
        send(b"\r"); send(b"1")
        send(b"\x15Unsaved title")
        send(b"\t"*9); send(b"\r"); send(b"1")
        has("Unsaved occurrence edits")
        send(b"\r"); has("Unsaved title")
        send(b"\x1b")
        assert "Daily recurrence" in show()
        # Change recurrence from selected occurrence onward (not whole series).
        send(b"\x1b[C"); send(b"\x1b[C")
        send(b"\x1be"); send(b"r"); send(b"2")
        has("Repeat event")
        interval(4)
        has("Edit event - this and following")
        send(b"\x13"); has("Event saved")
        out=cli("list","--from","2027-01-04","--days","16")
        assert "2027-01-04" in out and "2027-01-06" in out and "2027-01-10" in out,out
        # Remove the recurrence of the newly split series.
        send(b"\x1be"); send(b"r"); send(b"1"); has("Repeat event")
        send(b"\r"); has("Frequency"); send(b"1"); send(b"\x13")
        send(b"\x13"); has("Event saved")
        out=cli("list","--from","2027-01-04","--days","16")
        assert "2027-01-06" in out and "2027-01-10" not in out,out
        # The now non-repeating appointment can be made repeating again.
        send(b"\x1be"); send(b"r"); has("Repeat event")
        send(b"\r"); has("Frequency"); send(b"2"); send(b"\x13")
        send(b"\x13"); has("Event saved")
        out=cli("list","--from","2027-01-06","--days","3")
        assert "2027-01-07" in out,out
    finally:
        p.terminate(); p.wait(timeout=3); os.close(m)
print("Existing recurrence edit, menu shortcut, draft safety, cancellation and following scope passed.")
