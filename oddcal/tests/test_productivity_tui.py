"""Regex + explicit bulk, history/undo, duplicate/templates and click-to-create."""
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
    uid=cli("new","--title","Clinic A","--start","2027-01-04T09:00","--end","10:00","--location","Old room")
    other=cli("new","--title","Clinic B","--start","2027-01-04T11:00","--end","12:00","--location","Old room")
    cli("new","--title","Unrelated","--start","2027-01-04T13:00")
    m,s=pty.openpty();rows,cols=45,140
    fcntl.ioctl(s,termios.TIOCSWINSZ,struct.pack("HHHH",rows,cols,0,0))
    p=subprocess.Popen(cmd+["--date","2027-01-04"],stdin=s,stdout=s,stderr=s,env=env);os.close(s)
    screen=Screen(rows,cols)
    def get(t=.22):
        out=b"";deadline=time.monotonic()+t
        while time.monotonic()<deadline:
            if select.select([m],[],[],.03)[0]:
                try:out+=os.read(m,65536)
                except OSError:break
        screen.feed(out)
    def send(v,t=.22):
        os.write(m,v);get(t)
    def has(text):return text.encode() in screen.snapshot()
    def click(text):
        x,y=screen.find(text);send(("\x1b[<0;%d;%dM"%(x,y)).encode())
    try:
        get();send(b"a");send(b"\x1bOQ");assert has("Regex (POSIX")
        send(b"\t"*3+b"^Clinic [AB]$\x13")
        assert has("2 matches"),screen.snapshot()
        send(b"\x01b");assert has("Bulk edit selected results")
        send(b"2");send(b"New room\r");assert has("Apply bulk operation")
        send(b"o",.45)
        assert "location\tNew room" in cli("show",uid)
        assert "location\tNew room" in cli("show",other)
        assert "Set location: 2 selected resources" in cli("history")
        send(b"\x1a");assert has("Undo the most recent");send(b"o",.4)
        assert "location\tOld room" in cli("show",uid) and "location\tOld room" in cli("show",other)
        send(b"b");assert has("Duplicate event");send(b"\x15Duplicate clinic\x13",.4)
        assert "Duplicate clinic" in cli("list","--from","2027-01-04","--days","1")
        # Event menu > Save as template, then create a new one.
        send(b"\x1be");assert has("Save as template")
        send(b"s");assert has("Template name")
        send(b"Clinic template\r");assert has("Template saved")
        send(b"m");assert has("New event from template")
        send(b"\r");assert has("New from template");send(b"\x15From template\x13",.4)
        assert "From template" in cli("list","--from","2027-01-04","--days","1")
        send(b"2");assert has("Day")
        # Click in a blank afternoon time row in the main panel (not sidebar).
        # Time axis and main column are just after the 23-column sidebar.
        x,y=screen.find("18:00")
        send(("\x1b[<0;%d;%dM"%(x+12,y)).encode())
        assert has("New event"),screen.snapshot()
        send(b"\x15Clicked slot\x13",.4)
        out=cli("list","--from","2027-01-04","--days","1")
        assert "2027-01-04T18:00:00\t2027-01-04T18:00:00\tClicked slot" in out,out
        send(b"\x1bq");send(b"o");assert p.wait(timeout=3)==0
        assert (Path(td)/".oddcal-view").read_text().strip()=="1"
    finally:
        if p.poll() is None:p.terminate();p.wait(timeout=3)
        os.close(m)
print("TUI regex, grouped bulk edit/undo, duplicate, persistent template, click-to-create, last view passed.")
