#!/usr/bin/env python3
"""All wrapped event rows share selection style, but only the first has a marker."""
import os, pty, fcntl, termios, struct, subprocess, time, select, tempfile
from pathlib import Path
from tty_screen import Screen

os.chdir(Path(__file__).resolve().parent.parent)
with tempfile.TemporaryDirectory() as td:
    home=Path(td)
    calendar=home/"personal"
    calendar.mkdir()
    env=dict(os.environ,HOME=td,TERM="xterm",LC_ALL="C.UTF-8")
    env.pop("ODDCAL_CONFIG",None)
    env.pop("ODDOFFICE_CONFIG",None)
    rc=home/".oddcalrc"
    cmd=["./oddcal","--path",str(calendar),"--timezone","UTC"]
    title=("FirstToken alpha bravo charlie delta echo foxtrot gulf "
           "MiddleToken hotel india juliet kilo lima mike november "
           "LastToken oscar papa quebec romeo sierra tango")
    for text,start,end in ((title,"09:00","15:00"),("OtherToken","16:00","17:00")):
        subprocess.check_call(cmd+["new","--title",text,"--start","2027-01-04T"+start,
                                  "--end","2027-01-04T"+end],env=env,stdout=subprocess.DEVNULL)
    for colours in (1,0):
        rc.write_text("colour.personal = red\ncalendar_colours = %d\n"%colours)
        m,s=pty.openpty()
        fcntl.ioctl(s,termios.TIOCSWINSZ,struct.pack("HHHH",29,60,0,0))
        child=subprocess.Popen(cmd+["--date","2027-01-04"],stdin=s,stdout=s,stderr=s,env=env)
        os.close(s)
        screen=Screen(29,60)
        def get(t=.26):
            end=time.monotonic()+t
            while time.monotonic()<end:
                if select.select([m],[],[],.04)[0]:
                    try:screen.feed(os.read(m,65536))
                    except OSError:break
        def send(b):
            os.write(m,b);get()
        def token(text,bold):
            x,y=screen.find(text)
            assert all(v==bold for v in screen.bold_cells[y-1][x-1:x-1+len(text)]),(text,bold,screen.snapshot())
            return y
        try:
            get();send(b"2")
            rows=[token(word,True) for word in ("FirstToken","MiddleToken","LastToken")]
            assert len(set(rows))==3,screen.snapshot()
            assert sum(screen.line(y).count(">") for y in set(rows))==1
            send(b"\t")
            for word in ("FirstToken","MiddleToken","LastToken"):
                token(word,False)
            token("OtherToken",True)
            # Changing views selects the first item in the new view.
            send(b"1")
            for word in ("FirstToken","MiddleToken","LastToken"):
                token(word,True)
            send(b"\x1bq");send(b"o");assert child.wait(timeout=3)==0
        finally:
            if child.poll() is None:child.kill();child.wait()
            os.close(m)
print("Wrapped titles are bold throughout in schedule and agenda, with or without calendar colours.")
