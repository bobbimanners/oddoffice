"""Recurring scope selection, relation inspector, edit and delete via TUI."""
import os,pty,fcntl,termios,struct,subprocess,time,select,tempfile
from pathlib import Path
from tty_screen import Screen
os.chdir(Path(__file__).resolve().parent.parent)
with tempfile.TemporaryDirectory() as td:
    env=dict(os.environ,HOME=td,TERM="xterm",LC_ALL="C.UTF-8")
    folder=Path(td)/"personal";folder.mkdir()
    cmd=["./oddcal","--path",str(folder),"--timezone","America/Toronto","--borders","vt100","--mouse"]
    def cli(*args):
        return subprocess.check_output(cmd+list(args),env=env,text=True).strip()
    uid=cli("new","--title","Daily recurring","--start","2027-01-04T09:00","--end","10:00","--rrule","FREQ=DAILY;COUNT=5")
    m,s=pty.openpty();rows,cols=45,140
    fcntl.ioctl(s,termios.TIOCSWINSZ,struct.pack("HHHH",rows,cols,0,0))
    p=subprocess.Popen(cmd+["--date","2027-01-05"],stdin=s,stdout=s,stderr=s,env=env);os.close(s)
    screen=Screen(rows,cols)
    def get(t=.20):
        out=b"";deadline=time.monotonic()+t
        while time.monotonic()<deadline:
            if select.select([m],[],[],.03)[0]:
                try:out+=os.read(m,65536)
                except OSError:break
        screen.feed(out)
    def send(v,t=.20):
        os.write(m,v);get(t)
    def has(text):return text.encode() in screen.snapshot()
    try:
        get()
        send(b"\r");assert has("Edit recurring event")
        send(b"1");assert has("Edit event - this occurrence")
        send(b"\x15Changed instance")
        send(b"\t"*9);send(b"\r");assert has("Recurrence options");send(b"3")
        assert has("iCalendar recurrence relation") and has("Stored RRULE: FREQ=DAILY;COUNT=5")
        send(b"\x1b");send(b"\x13")
        assert "Changed instance" in cli("list","--from","2027-01-05","--days","1")
        assert "Daily recurring" in cli("list","--from","2027-01-04","--days","1")
        send(b"\r");assert has("Edit recurring event")
        send(b"1");assert has("Changed instance")
        send(b"\x1b");send(b"d");assert has("Delete recurring event")
        send(b"1");assert has("Delete this occurrence?")
        send(b"o")
        assert "Changed instance" not in cli("list","--from","2027-01-05","--days","1")
        assert "Daily recurring" in cli("list","--from","2027-01-06","--days","1")
    finally:
        p.terminate();p.wait(timeout=3);os.close(m)
print("TUI occurrence scope, relation inspection, exact selected occurrence edit/delete passed.")
