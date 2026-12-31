#!/usr/bin/env python3
"""Exercise actual mouse input, editor nesting, selection reload, repeat form."""
import os,pty,fcntl,termios,struct,subprocess,time,select,tempfile,re
from pathlib import Path
from tty_screen import Screen
os.chdir(Path(__file__).resolve().parent.parent)
with tempfile.TemporaryDirectory() as td:
    env=dict(os.environ,HOME=td,TERM="xterm",LC_ALL="C.UTF-8")
    directory=str(Path(td)/"personal");Path(directory).mkdir()
    cmd=["./oddcal","--path",directory,"--timezone","America/Toronto","--borders","vt100","--mouse"]
    def cli(*args):return subprocess.check_output(cmd+list(args),env=env,text=True).strip()
    uid=cli("new","--title","Single appointment","--start","2027-01-04T09:00","--end","2027-01-04T09:30")
    cli("new","--title","Repeating neighbour","--start","2027-01-04T10:00","--rrule","FREQ=DAILY")
    m,s=pty.openpty();fcntl.ioctl(s,termios.TIOCSWINSZ,struct.pack("HHHH",45,140,0,0))
    p=subprocess.Popen(cmd+["--date","2027-01-04"],stdin=s,stdout=s,stderr=s,env=env);os.close(s)
    screen=Screen(45,140)
    def get(t=.24):
        out=b"";stop=time.monotonic()+t
        while time.monotonic()<stop:
            if select.select([m],[],[],.04)[0]:
                try:out+=os.read(m,65536)
                except OSError:break
        return screen.observed(out)
    def send(v,t=.24):os.write(m,v);return get(t)
    def click(x,y):return send(("\x1b[<0;%d;%dM\x1b[<0;%d;%dm"%(x,y,x,y)).encode())
    try:
        data=get();assert b"\x1b[?1006h" in data and b"\x1b(0" in data
        assert b"December 2026" in data and b"January 2027" in data and b"Event details" in data
        # Agenda starts after 23-column left rail. Row 4 is date header, 5 initial event.
        assert b"Edit event" in click(30,5)
        send(b"\x1b")
        # Reorder list by adding an earlier event outside of Oddcal. Reload must preserve UID.
        cli("new","--title","Earlier appointment","--start","2027-01-04T08:00")
        send(b"\x12");data=send(b"\r")
        assert b"Edit event" in data and b"Edit the whole repeating series?" not in data
        send(b"\x01Single changed\x13",.6)
        assert "title\tSingle changed" in cli("show",uid)
        # mouse mini-month date Jan 4 and View menu
        click(1,16);assert b"View" in click(16,2)
        send(b"\x1b");data=send(b"5")
        assert screen.snapshot().count(b"Week 1")==1 and screen.snapshot().count(b"Week 2")==1, screen.snapshot()
        send(b"1");assert b"New event" in send(b"n")
        send(b"Repeat form test",.4)
        send(b"\t"*9,.5)
        assert b"Repeat event" in send(b"\r")
        assert b"Frequency" in send(b"\r")
        send(b"\x1b[B\x1b[B\r",.5) # weekly
        send(b"\t");assert b"Interval" in send(b"\r")
        send(b"\x15"+"2\r".encode())
        send(b"\t");assert b"Repeat on weekdays" in send(b"\r")
        send(b"\x1b[B\x1b[B \x13",.45)
        send(b"\t\t");assert b"End condition" in send(b"\r")
        send(b"\x1b[B\r");send(b"\t");assert b"Occurrence count" in send(b"\r")
        send(b"\x155\r")
        send(b"\x13")
        out=send(b"\x13",.6);assert b"Event saved" in out,out[-1000:]
        result=cli("list","--from","2027-01-04","--days","1","--query","Repeat form test")
        identify=result.splitlines()[1].split("\t")[0]
        assert "rrule\tFREQ=WEEKLY;INTERVAL=2;BYDAY=MO,WE;COUNT=5" in cli("show",identify)
        send(b"\x1bq");out=send(b"o");assert p.wait(timeout=3)==0 and b"\x1b[?1006l" in out
    finally:
        if p.poll() is None:p.kill();p.wait()
        os.close(m)
print("Mouse, VT100, stable selection, recurrence dialog and two-week divider passed.")
