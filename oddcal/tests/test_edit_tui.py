#!/usr/bin/env python3
"""Test actual interactive title edits, search, and event clipboard on disposable vdir."""
import os, pty, fcntl, termios, struct, subprocess, time, select, tempfile
from pathlib import Path
from tty_screen import Screen
os.chdir(Path(__file__).resolve().parent.parent)
with tempfile.TemporaryDirectory() as td:
    env=dict(os.environ, HOME=td, TERM="xterm", LC_ALL="C.UTF-8")
    directory=str(Path(td)/"personal")
    Path(directory).mkdir()
    cmd=["./oddcal","--path",directory,"--timezone","America/Toronto"]
    def cli(*args):
        return subprocess.check_output(cmd+list(args),env=env,text=True)
    uid=cli("new","--title","Original name","--start","2027-01-04T09:00","--end","2027-01-04T10:30").strip()
    m,s=pty.openpty()
    fcntl.ioctl(s,termios.TIOCSWINSZ,struct.pack("HHHH",45,140,0,0))
    p=subprocess.Popen(cmd+["--date","2027-01-04"],stdin=s,stdout=s,stderr=s,env=env)
    os.close(s)
    screen=Screen(45,140)
    def get(t=.28):
        data=b""
        stop=time.monotonic()+t
        while time.monotonic()<stop:
            if select.select([m],[],[],0.04)[0]:
                try: data+=os.read(m,65536)
                except OSError: break
        return screen.observed(data)
    def send(s,t=.28):
        os.write(m,s);return get(t)
    try:
        assert b"Original name" in get()
        assert b"Edit event" in send(b"\r")
        assert b"Renamed through TUI" in send(b"\x01Renamed through TUI",.5)
        out=send(b"\x13")
        assert b"Event saved" in out, out[-1000:]
        assert "title\tRenamed through TUI" in cli("show",uid)
        assert b"Occurrence copied" in send(b"\x03")
        send(b"\x1b[C")
        assert b"Event copied" in send(b"\x16")
        lines=cli("list","--from","2027-01-04","--days","3").splitlines()
        assert len(lines)==3,lines
        assert b"Event cut" in send(b"\x18")
        send(b"\x1b[C")
        assert b"Move original event" in send(b"\x16")
        assert b"Event moved" in send(b"o")
        lines=cli("list","--from","2027-01-04","--days","3").splitlines()
        assert len(lines)==3 and "2027-01-06" in lines[2],lines
        assert b"Search all calendars" in send(b"/")
        assert b"Renamed through TUI" in send(b"Renamed",.5)
        assert b"Edit event" in send(b"\r")
        send(b"\x1b")
        assert b"Exit Oddcal" in send(b"\x1bq")
        send(b"o")
        assert p.wait(timeout=3)==0
    finally:
        if p.poll() is None:p.kill();p.wait()
        os.close(m)
print("Interactive rename, search and copy/cut/paste passed.")
