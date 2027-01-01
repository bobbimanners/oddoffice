#!/usr/bin/env python3
"""Wrap agenda titles, click continuations, scroll and independently choose calendars."""
import os, pty, fcntl, termios, struct, signal, subprocess, time, select, tempfile
from pathlib import Path
from tty_screen import Screen
os.chdir(Path(__file__).resolve().parent.parent)
with tempfile.TemporaryDirectory() as td:
    root=Path(td)/"calendars"
    for name in ("personal","work","shared"):
        (root/name).mkdir(parents=True)
    env=dict(os.environ, HOME=td, TERM="xterm", LC_ALL="C.UTF-8")
    cmd=["./oddcal","--path",str(root),"--timezone","America/Toronto",
         "--borders","vt100","--mouse"]
    def cli(*args): return subprocess.check_output(cmd+list(args),env=env,text=True).strip()
    title="First appointment Québec "+"long title words "*5+"CONTINUATION_MARKER and final words"
    original=cli("new","--calendar","personal","--title",title,"--start","2027-01-04T09:00")
    cli("new","--calendar","work","--title","Work appointment","--start","2027-01-04T10:00")
    cli("new","--calendar","shared","--title","Shared appointment","--start","2027-01-04T11:00")
    for i in range(16):
        cli("new","--calendar","personal","--title",f"Later appointment {i:02d} "+"different long title words "*6,
            "--start",f"2027-01-05T{i+1:02d}:00")
    m,s=pty.openpty()
    fcntl.ioctl(s,termios.TIOCSWINSZ,struct.pack("HHHH",45,140,0,0))
    p=subprocess.Popen(cmd+["--date","2027-01-04"],stdin=s,stdout=s,stderr=s,env=env)
    os.close(s)
    screen=Screen(45,140)
    def get(t=.22):
        data=b"";end=time.monotonic()+t
        while time.monotonic()<end:
            if select.select([m],[],[],.03)[0]:
                try:data+=os.read(m,65536)
                except OSError:break
        return screen.observed(data)
    def send(b,t=.22):
        os.write(m,b);return get(t)
    def click(x,y):
        return send(("\x1b[<0;%d;%dM\x1b[<0;%d;%dm"%(x,y,x,y)).encode())
    def find(text,left=1,right=140):
        for y in range(1,46):
            line=screen.line(y,left,right-left+1)
            x=line.find(text)
            if x>=0:return x+left,y
        raise AssertionError("Missing "+text+"\n"+screen.snapshot().decode())
    def maintext():
        return "\n".join(screen.line(y,24,76) for y in range(4,45))
    try:
        get()
        x,y=find("First appointment",24,99)
        cx,cy=find("CONTINUATION_MARKER",24,99)
        assert cy>y and cx>=x
        assert "final words" in maintext()
        _, last_day_row = find("Shared appointment",24,99)
        _, next_day_row = find("Tue  2027-01-05",24,99)
        assert next_day_row == last_day_row + 2
        assert not screen.line(last_day_row+1,24,76).strip()

        click(cx,cy);find("Edit event")
        find("First appointment")
        send(b"\x1b")
        assert "title\t"+title in cli("show",original)
        send(b"\t"*18,.7)
        assert ">16:00" in maintext() and "Later appointment 15" in maintext()
        # Select Calendars uses the same checklist as Advanced Search and
        # draws a continuous border ABOVE the distinct title row.
        send(b"c");x,y=find("Select Calendars")
        assert screen.line(y-1,x-2,1)=="┌"
        assert screen.line(y-1,x-1,30)=="─"*30
        x,y=find("[x] work");click(x,y)
        send(b"\x13")
        find("2 of 3 calendars")
        send(b"g");send(b"\x152027-01-04\r")
        assert "Work appointment" not in maintext() and "Shared appointment" in maintext()
        send(b"\x12");find("2 of 3 calendars")
        assert "Work appointment" not in maintext()
        send(b"c");find("[ ] work");x,y=find("[x] shared");click(x,y)
        send(b"\x13");find("[personal]")
        assert "Shared appointment" not in maintext()
        send(b"c");send(b"n");send(b"\x13");find("No calendars");find("No events in this view.")
        send(b"c");send(b"a");send(b"\x1b");find("No calendars")
        send(b"c");send(b"a");send(b"\x13");find("All calendars")
        assert "Work appointment" in maintext() and "Shared appointment" in maintext()
        send(b"7");assert screen.line(4,1,20)=="January 2027"
        find("December 2027")
        assert "December 2026" not in screen.snapshot().decode()
        send(b"1")
        # A phone-sized terminal reflows, without changing the selected UID.
        fcntl.ioctl(m,termios.TIOCSWINSZ,struct.pack("HHHH",20,45,0,0))
        screen.resize(20,45)
        p.send_signal(signal.SIGWINCH)
        get(.6)
        assert b"CONTINUATION_MARKER" in screen.snapshot(), screen.snapshot().decode()
        send(b"\x1bq");send(b"o");assert p.wait(timeout=3)==0
    finally:
        if p.poll() is None:p.kill();p.wait()
        os.close(m)
print("Agenda wrap and scrolling, continuation clicks, calendar checklist/reload full dialog border, full-width Year and narrow resize passed.")
