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
        # menu accelerator: Alt-V then V (Advanced).
        send(b"\x1bv");send(b"v");find("Advanced search")
        x,y=find("Keywords / phrases");click(x,y);find("Regular expressions")
        x,y=find("Clear criteria");click(x,y);find("Keywords / phrases")
        send(b"\x1b");send(b"a");find("Advanced search")
        send(b"\r");find("Search calendars")
        x,y=find("[x] work");click(x,y);send(b"\x13");find("1 of 2")
        send("\t2027-01-12\t2027-01-20\tQUÉBEC blue\t".encode())
        send(b'"dental review"\tclinic main\x13',.6)
        find("1 matches");find("2027-01-18  Blue Québec [personal]")
        send(b"\r");find("Edit event")
        send(b"\x1b");find("2027-01-18")
        # Date from only: first matching future weekly occurrence.
        send(b"a");send(b"\t2027-01-22\t\tblue\x13",.6)
        find("1 matches");find("2027-01-25  Blue Québec [personal]")
        send(b"\x1b");send(b"\x1b")
        send(b"\x1bq");send(b"o");assert p.wait(timeout=3)==0
    finally:
        if p.poll() is None:p.kill();p.wait()
        os.close(m)
print("Advanced Search calendar checklist, field queries, bounded and open recurrence search, event identity passed.")
