#!/usr/bin/env python3
"""Screen diffs, time picker, persistent editor buttons and staged deletion."""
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
    single=cli("new","--title","One-off appointment","--start","2027-01-04T09:00","--end","2027-01-04T11:00")
    series=cli("new","--title","Daily series","--start","2027-01-04T12:00","--rrule","FREQ=DAILY")
    longtitle="Distinctive title with a continuation that uses the available event block rows"
    cli("new","--title",longtitle,"--start","2027-01-04T13:00","--end","2027-01-04T17:00")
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
        return out
    def send(v,t=.22):
        os.write(m,v);return get(t)
    def click(text):
        x,y=screen.find(text)
        return send(("\x1b[<0;%d;%dM\x1b[<0;%d;%dm"%(x,y,x,y)).encode())
    def has(text):return text.encode() in screen.snapshot()
    def exists(uid):return subprocess.run(cmd+["show",uid],env=env,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL).returncode==0
    try:
        get()
        # Force repaint on Ctrl-L, then actual one-character edit must be tiny.
        full=send(b"\x0c");assert len(full)>2000
        send(b"\r");assert has("Edit event") and has("[ Save ]") and has("[ Cancel ]") and has("[ Delete ]")
        delta=send(b"!")
        assert len(delta)<250 and b"\x1b[2J" not in delta and b"\x1b[2K" not in delta,len(delta)
        assert has("One-off appointment!")
        # A cursor-only move must not repaint the title or background.
        cursor=send(b"\x1b[D");assert len(cursor)<80,len(cursor)
        send(b"\t"*4,.35);assert has("[Pick time]")
        send(b"\r");assert has("Choose time")
        send(b"\x1b[B\x1b[C\x1b[B\x1b[B\x1b[B") # 10:03
        assert has("Time: 10:03")
        click("[ OK ]")
        assert has("10:03")
        click("[ Save ]");assert "start\t2027-01-04T10:03:00" in cli("show",single),cli("show",single)
        # Ordinary appointment: exactly one confirmation, Cancel default.
        send(b"\r");click("[ Delete ]");assert has("Delete this appointment?") and not has("entire repeating series")
        send(b"\r");assert exists(single) and has("Edit event")
        click("[ Delete ]");click("[ OK ]");assert not exists(single) and has("Appointment deleted")
        # Series: confirm once, then Cancel by default; no file removed.
        send(b"\t") if not has("Daily series") else None
        # Selected event after deletion may be neighbour; use search to select explicitly.
        send(b"/");send(b"Daily series",.35);send(b"\r");assert has("Edit recurring event")
        send(b"3");assert has("Edit event")
        click("[ Delete ]");assert has("Delete the entire repeating series?")
        click("[ OK ]");assert has("Are you really sure?")
        send(b"\r");assert exists(series) and has("Edit event")
        click("[ Delete ]");click("[ OK ]");click("[ OK ]");assert not exists(series) and has("Repeating series deleted")
        # In Day View title wraps across the duration block without starting over;
        # bottom/side summaries contain only a single copy within their own pane.
        send(b"2");assert has("Distinctive title")
        assert screen.snapshot().count(b"Distinctive title")==2,screen.snapshot()
        send(b"\x1bq");assert has("Exit Oddcal")
        send(b"o");assert p.wait(timeout=3)==0
        print("Full refresh: %d bytes; one typed character: %d bytes; cursor-only: %d bytes"%(len(full),len(delta),len(cursor)))
    finally:
        if p.poll() is None:p.kill();p.wait()
        os.close(m)
print("Differential redraw, exact time picker, clickable actions and two-stage series deletion passed.")
