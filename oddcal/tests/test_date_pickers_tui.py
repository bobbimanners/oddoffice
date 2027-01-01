"""Shared date pickers and calculated recurrence limits on a Google-style rule."""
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
    uid = cli("new", "--title", "Daily forever", "--start", "2027-01-04T09:00",
              "--end", "10:00", "--rrule", "FREQ=DAILY;WKST=SU")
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
    def click(text):
        x,y=screen.find(text)
        send(("\x1b[<0;%d;%dM"%(x,y)).encode())
    try:
        get()
        send(b"\x1be"); send(b"r"); send(b"1"); has("Repeat event"); has("Daily")
        send(b"\t"*6); send(b"\r"); has("Until date")
        click("[Pick date]"); has("Choose date")
        send(b"\x1b[C"*6); send(b"\r"); has("2027-01-10")
        send(b"\r"); has("7 (calculated)"); has("2027-01-10 (editable)")
        send(b"\x1b[A\r"); has("Occurrence count")
        send(b"\x15"+"4".encode()+b"\r")
        has("4 (editable)"); has("2027-01-07 (last occurrence)")
        send(b"\x13"); send(b"\x13"); has("Event saved")
        show=cli("show",uid)
        assert "COUNT=4" in show and "WKST=SU" in show, show
        # Go to date picker, then a new event's date and time controls.
        send(b"g"); has("Go to date"); send(b"\x1bOQ"); has("Choose date")
        send(b"\x1b[C"); send(b"\r"); send(b"\r")
        send(b"n"); has("New event"); send(b"Picked date")
        send(b"\t"*3); has("[Pick date]"); send(b"\r"); has("Choose date")
        send(b"\x1b[C"); send(b"\r")
        send(b"\t\r"); has("Choose time")
        send(b"\x1b[B\t\x1b[B"); has("Time: 10:05")
        send(b"37"); has("Time: 10:37"); send(b"\r"); send(b"\x13"); has("Event saved")
        out=cli("list","--from","2027-01-06","--days","1")
        assert "2027-01-06T10:37" in out and "Picked date" in out,out
        # Advanced search provides the same picker and optional blank.
        send(b"a"); has("Advanced search"); send(b"\t\r"); has("Choose date")
        send(b"\x15"); has("(any date)"); send(b"\x1b")
        # Timed RDATE entry exposes both selectors.
        send(b"g"); send(b"\x152027-01-04\r")
        send(b"j"); has("iCalendar recurrence relation"); send(b"e")
        has("Recurrence exceptions"); send(b"\r"); has("Add RDATE")
        send(b"\x1bOQ"); has("Choose date"); send(b"\x1b[C"*5); send(b"\r")
        send(b"\x1bOR"); has("Choose time"); send(b"\x1b[B"); send(b"\r")
        send(b"\r")
        out=cli("list","--from","2027-01-09","--days","1")
        assert "2027-01-09T10:00" in out and "Daily forever" in out,out
    finally:
        p.terminate(); p.wait(timeout=3); os.close(m)
print("Date/time pickers, recurrence count/until conversion and WKST retention passed.")
