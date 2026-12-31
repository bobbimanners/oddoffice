#!/usr/bin/env python3
"""Small-terminal editor, timezone search, recent zones and text clipboard."""
import os, pty, fcntl, termios, struct, subprocess, time, select, tempfile
from pathlib import Path
from tty_screen import Screen
os.chdir(Path(__file__).resolve().parent.parent)
with tempfile.TemporaryDirectory() as td:
    env=dict(os.environ,HOME=td,TERM="xterm",LC_ALL="C.UTF-8")
    directory=str(Path(td)/"personal");Path(directory).mkdir()
    cmd=["./oddcal","--path",directory,"--timezone","America/Toronto"]
    m,s=pty.openpty();fcntl.ioctl(s,termios.TIOCSWINSZ,struct.pack("HHHH",18,40,0,0))
    p=subprocess.Popen(cmd+["--date","2027-01-04"],stdin=s,stdout=s,stderr=s,env=env);os.close(s)
    screen=Screen(18,40)
    def get(t=.3):
        out=b"";stop=time.monotonic()+t
        while time.monotonic()<stop:
            if select.select([m],[],[],.04)[0]:
                try:out+=os.read(m,65536)
                except OSError:break
        return screen.observed(out)
    def send(v,t=.3):
        os.write(m,v);return get(t)
    try:
        get()
        assert b"New event" in send(b"n")
        send(b"Newfoundland test",.5)
        send(b"\x01\x03") # select all and copy title
        send(b"\t"*5,.5) # Start zone
        assert b"Choose timezone" in send(b"\r")
        out=send(b"Newf",.5);assert b"Newfoundland" in out, out[-1200:]
        send(b"\r")
        send(b"\t"*5,.5) # Location
        send(b"\x16") # paste title into location
        assert b"Event saved" in send(b"\x13",.7)
        result=subprocess.check_output(cmd+["list","--from","2027-01-04","--days","1"],env=env,text=True)
        uid=result.splitlines()[1].split("\t")[0]
        show=subprocess.check_output(cmd+["show",uid],env=env,text=True)
        assert "start_zone\tAmerica/St_Johns" in show,show
        assert "location\tNewfoundland test" in show,show
        assert "title\tNewfoundland test" in show,show
        assert "duration_seconds\t0" in show,show
        assert "America/St_Johns" in (Path(td)/".oddcal-zones").read_text()
        # A title exceeding the three visible wrapped rows scrolls without
        # corrupting UTF-8 or adding line breaks to the file.
        assert b"Edit event" in send(b"\r")
        long_title="Québec Montréal 東京 " * 9 + "last word"
        send(b"\x01"+long_title.encode(),.85)
        send(b"\x1b[D!\x13",.6)
        assert "title\t"+long_title[:-1]+"!"+long_title[-1] in subprocess.check_output(cmd+["show",uid],env=env,text=True)
        send(b"\x1bq");send(b"o");assert p.wait(timeout=3)==0
    finally:
        if p.poll() is None:p.kill();p.wait()
        os.close(m)
print("Small-terminal editor, timezone picker, recents and text clipboard passed.")
