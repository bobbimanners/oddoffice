#!/usr/bin/env python3
"""Advanced Search filters and occurrence navigation in a real PTY."""
import os, pty, fcntl, termios, struct, subprocess, time, select, tempfile
from pathlib import Path
from tty_screen import Screen
os.chdir(Path(__file__).resolve().parent.parent)
with tempfile.TemporaryDirectory() as td:
    env = dict(os.environ, HOME=td, TERM="xterm", LC_ALL="C.UTF-8")
    root = Path(td)/"calendars"
    (root/"personal").mkdir(parents=True)
    (root/"work").mkdir()
    cmd = ["./oddcal","--path",str(root),"--timezone","America/Toronto",
           "--borders","ascii","--mouse"]
    def cli(*args):
        return subprocess.check_output(cmd+list(args),env=env,text=True).strip()
    cli("new","--calendar","personal","--title","Blue Québec",
        "--start","2027-01-04T09:00","--rrule","FREQ=WEEKLY;COUNT=6",
        "--description","Dental review","--location","Main Clinic")
    cli("new","--calendar","work","--title","Blue Québec",
        "--start","2027-01-18T12:00","--description","Dental review","--location","Main Clinic")
    cli("new","--calendar","personal","--title","Unrelated",
        "--start","2027-01-18T10:00","--description","Dental review","--location","Main Clinic")
    m,s = pty.openpty()
    fcntl.ioctl(s,termios.TIOCSWINSZ,struct.pack("HHHH",45,140,0,0))
    p = subprocess.Popen(cmd+["--date","2027-01-04"],stdin=s,stdout=s,stderr=s,env=env)
    os.close(s)
    screen=Screen(45,140)
    def get(t=.25):
        out=b"";deadline=time.monotonic()+t
        while time.monotonic()<deadline:
            if select.select([m],[],[],.035)[0]:
                try:out+=os.read(m,65536)
                except OSError:break
        return screen.observed(out)
    def send(v,t=.25):
        os.write(m,v)
        return get(t)
    def click(x,y):
        return send(("\x1b[<0;%d;%dM\x1b[<0;%d;%dm"%(x,y,x,y)).encode())
    def find(text):
        for y in range(1,46):
            line=screen.line(y,1,140)
            x=line.find(text)
            if x>=0:return x+1,y
        raise AssertionError("not found: "+text+"\n"+str([screen.line(y,1,140) for y in range(1,46)]))
    try:
        get()
        send(b"\x1bo");send(b"g");find("Manage calendars")
        x,y=find("Default: Automatic");click(x,y);find("Default calendar (writable only)")
        # Choose the second calendar by keyboard, avoiding underlying view text.
        send(b"\x1b[B");send(b"\r");find("Default: work")
        assert "default_calendar = "+str(root/"work") in (Path(td)/".oddcalrc").read_text()
        x,y=find("Use automatic default");click(x,y);find("Default: Automatic")
        assert "default_calendar = \n" in (Path(td)/".oddcalrc").read_text()
        send(b"\x1b");send(b"\x1bq");send(b"o");assert p.wait(timeout=3)==0
    finally:
        if p.poll() is None:p.kill();p.wait()
        os.close(m)
print("Calendar manager default selection and reset passed.")
