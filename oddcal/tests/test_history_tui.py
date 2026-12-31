#!/usr/bin/env python3
"""History dates, deduplication, reuse of exact text/zone, direct multiline edits."""
import os, pty, fcntl, termios, struct, subprocess, time, select, tempfile
from pathlib import Path
from tty_screen import Screen
os.chdir(Path(__file__).resolve().parent.parent)
with tempfile.TemporaryDirectory() as td:
    env=dict(os.environ, HOME=td, TERM="xterm", LC_ALL="C.UTF-8")
    folder=Path(td)/"personal";folder.mkdir()
    cmd=["./oddcal","--path",str(folder),"--timezone","America/Toronto","--borders","ascii","--mouse"]
    def cli(*args):
        return subprocess.check_output(cmd+list(args),env=env,text=True).strip()
    cli("new","--title","Clinic older","--start","2027-01-05T09:00","--location","Old room")
    cli("new","--title","Clinic recent","--start","2027-01-08T09:00","--location","Main building")
    cli("new","--title","Clinic repeated","--start","2027-01-01T09:00","--rrule","FREQ=DAILY;COUNT=9","--location","Main building","--tz","America/St_Johns")
    cli("new","--title","Clinic repeated","--start","2027-01-02T09:00","--location","Main building")
    cli("new","--title","Clinic future","--start","2027-01-12T09:00","--location","Future room","--tz","Asia/Tokyo")
    m,s=pty.openpty();fcntl.ioctl(s,termios.TIOCSWINSZ,struct.pack("HHHH",45,140,0,0))
    p=subprocess.Popen(cmd+["--date","2027-01-10"],stdin=s,stdout=s,stderr=s,env=env);os.close(s)
    screen=Screen(45,140)
    def get(t=.25):
        out=b"";deadline=time.monotonic()+t
        while time.monotonic()<deadline:
            if select.select([m],[],[],.035)[0]:
                try:out+=os.read(m,65536)
                except OSError:break
        return screen.observed(out)
    def send(v,t=.25):
        os.write(m,v);return get(t)
    def click(x,y):
        return send(("\x1b[<0;%d;%dM\x1b[<0;%d;%dm"%(x,y,x,y)).encode())
    try:
        get();assert b"New event" in send(b"n")
        # Mouse history button at the right of the title label.
        out=click(100,7);assert b"Title history" in out
        send(b"CLINIC",.5);out=b"\n".join(screen.line(y,31,80).encode() for y in range(6,40))
        latest=out.rfind(b"2027-01-09  Clinic repeated")
        middle=out.rfind(b"2027-01-08  Clinic recent")
        oldest=out.rfind(b"2027-01-05  Clinic older")
        assert 0<=latest<middle<oldest and b"3 matches" in out and b"Clinic future" not in out, (latest,middle,oldest,out[-5000:])
        send(b"\r") # select newest
        # Title reuse, then start zone history, matching alias.
        send(b"\t"*5,.4);assert b"Timezone history" in send(b"\x06")
        out=send(b"Newf",.45);assert b"Newfoundland" in out and b"1 matches" in out
        send(b"\r")
        # Location history and dedup; current field replaced, then multiline edited.
        send(b"\t"*5,.4);assert b"Location history" in send(b"\x06")
        out=send(b"main",.4);assert b"2027-01-09  Main building" in out and b"1 matches" in out
        send(b"\r")
        send(b"\rSecond floor")
        send(b"\t")
        send(b"First line\rSecond line and a long description that will wrap automatically",.6)
        out=send(b"\x13",.6);assert b"Event saved" in out
        result=cli("list","--from","2027-01-10","--days","1")
        uid=result.splitlines()[1].split("\t")[0];data=cli("show",uid)
        assert "title\tClinic repeated" in data,data
        assert "location\tMain building\\nSecond floor" in data,data
        assert "notes\tFirst line\\nSecond line and a long description that will wrap automatically" in data,data
        assert "start_zone\tAmerica/St_Johns" in data and "end_zone\tAmerica/St_Johns" in data,data
        # Edit date in the form and verify historical cutoff follows that date.
        send(b"n");send(b"\t"*3);send(b"\x012027-01-06");send(b"\x1b[Z"*3,.45)
        out=send(b"\x06");assert b"2027-01-06" in out
        out=send(b"Clinic recent",.5);assert b"0 matches" in out
        send(b"\x1b");send(b"\x1b");send(b"\x1bq");send(b"o");assert p.wait(timeout=3)==0
    finally:
        if p.poll() is None:p.kill();p.wait()
        os.close(m)
print("Title, location and timezone history, recurrence ordering, cutoff and multiline fields passed.")
