#!/usr/bin/env python3
"""Regression tests for modal New/Edit, wrapped title, search and click-to-edit."""
import os, pty, fcntl, termios, struct, subprocess, time, select, tempfile, re
from pathlib import Path
from tty_screen import Screen
os.chdir(Path(__file__).resolve().parent.parent)
with tempfile.TemporaryDirectory() as td:
    env = dict(os.environ, HOME=td, TERM="xterm", LC_ALL="C.UTF-8")
    folder = Path(td)/"personal"
    folder.mkdir()
    cmd = ["./oddcal","--path",str(folder),"--timezone","America/Toronto",
           "--borders","vt100","--mouse"]
    def cli(*args):
        return subprocess.check_output(cmd+list(args),env=env,text=True).strip()
    title = ("SearchTarget Beta: a rather long calendar appointment title for the entire "
             "project team including a discussion of delivery dates, resources, testing, "
             "and planning the next two weeks")
    other = cli("new","--title","SearchTarget Alpha","--start","2027-01-04T08:00")
    uid = cli("new","--title",title,"--start","2027-01-04T09:00")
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
    def cell(data,y,x):
        return screen.line(y,x,80)
    try:
        get()
        # Click second agenda appointment. New and Edit have identical modal coordinates.
        out=click(30,6)
        assert cell(out,6,31)=="Edit event"
        # The right-hand inspector contains the same long title on separate rows.
        send(b"\x1b")
        assert screen.line(6,103).startswith("SearchTarget Beta:")
        assert screen.line(7,103) and screen.line(8,103)
        out=send(b"\r")
        row1=cell(out,8,31);row2=cell(out,9,31);row3=cell(out,10,31)
        assert row1.startswith("SearchTarget Beta") and row2 and row3
        # Clicking a continuation line positions the cursor; insert without newlines.
        offset=title.index(row2)
        click(31,9)
        send(b"#")
        assert b"Event saved" in send(b"\x13")
        title=title[:offset]+"#"+title[offset:]
        assert "title\t"+title in cli("show",uid)
        out=send(b"n")
        assert cell(out,6,31)=="New event"
        send(b"\x1b")
        # Search two events on the same date; clicking the second opens that event.
        send(b"/");out=send(b"SearchTarget",.5);assert b"2 matches" in out
        out=click(27,15)
        assert cell(out,6,31)=="Edit event"
        assert cell(out,8,31).startswith("SearchTarget Beta")
        send(b"\x01Exact result selected\x13",.6)
        assert "title\tExact result selected" in cli("show",uid)
        assert "title\tSearchTarget Alpha" in cli("show",other)
        # VT100 box corners around the File menu, and correct click row mapping.
        out=click(3,2)
        assert screen.line(3,1,1)=="┌" and screen.line(7,34,1)=="┘"
        assert b"\x1b[0;1;37;44m" in out and b"\x1b[0;30;46m" in out
        assert screen.line(5,2,32)=="─"*32
        click(8,5);assert screen.line(3,1,1)=="┌"  # separator is not actionable
        out=click(16,2);assert "Agenda" in screen.line(4,14,34) and screen.line(4,14,34).endswith("1 │")
        out=click(16,5)
        assert b"|  Day  |" in out
        send(b"\x1bq");send(b"o");assert p.wait(timeout=3)==0
    finally:
        if p.poll() is None:p.kill();p.wait()
        os.close(m)
print("Modal placement, multiline title, search result identity, single click and menu borders passed.")
