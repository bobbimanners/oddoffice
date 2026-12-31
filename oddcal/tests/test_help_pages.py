#!/usr/bin/env python3
"""Suite-style read-only pages, effective bindings, smooth resize and quit."""
import os, pty, fcntl, termios, struct, signal, subprocess, time, select, tempfile
from pathlib import Path
from tty_screen import Screen
os.chdir(Path(__file__).resolve().parent.parent)
with tempfile.TemporaryDirectory() as td:
    env = dict(os.environ, HOME=td, TERM="xterm", LC_ALL="C.UTF-8")
    folder = Path(td)/"personal"
    folder.mkdir()
    config = Path(td)/".oddcalrc"
    config.write_text("bind.new = F8\n")
    env["ODDCAL_CONFIG"] = str(config)
    m,s = pty.openpty()
    fcntl.ioctl(s,termios.TIOCSWINSZ,struct.pack("HHHH",18,40,0,0))
    p = subprocess.Popen(["./oddcal","--path",str(folder),"--theme","classic",
                          "--borders","vt100","--mouse"],stdin=s,stdout=s,stderr=s,env=env)
    os.close(s)
    screen = Screen(18,40)
    def get(t=.25):
        end=time.monotonic()+t
        while time.monotonic()<end:
            if select.select([m],[],[],.03)[0]:
                try: data=os.read(m,65536)
                except OSError: break
                screen.feed(data)
    def send(b):
        os.write(m,b);get()
    try:
        get()
        send(b"\x1bOP")
        assert "Using Oddcal" in screen.line(1),screen.snapshot()
        send(b"\x1b[6~")
        assert b"Events and recurrence" in screen.snapshot() or b"Search and productivity" in screen.snapshot()
        send(b"\x1b")
        assert "Oddcal 0.9pl9" in screen.line(1)
        send(b"\x1bh");send(b"k")
        assert "Current key bindings" in screen.line(1)
        assert b"New" in screen.snapshot() and b"F8" in screen.snapshot()
        assert b"Ctrl-N" not in screen.snapshot()
        send(b"\x1b[6~")
        assert b"Copy" in screen.snapshot() or b"Duplicate" in screen.snapshot()
        send(b"\x1b[F")
        assert b"Year" in screen.snapshot()
        fcntl.ioctl(m,termios.TIOCSWINSZ,struct.pack("HHHH",30,100,0,0))
        screen.resize(30,100)
        os.kill(p.pid,signal.SIGWINCH);get()
        assert "Current key bindings" in screen.line(1)
        send(b"\x1b")
        send(b"\x1bh");send(b"a")
        assert "About Oddcal" in screen.line(1)
        assert b"Bobbi + GPT6.2" in screen.snapshot()
        assert b"[ OK ]" not in screen.snapshot()
        send(b"\r")
        assert "Oddcal 0.9pl9" in screen.line(1)
        send(b"\x1bq")
        x,y=screen.find("[ Cancel ]")
        ox,oy=screen.find("[ OK ]")
        assert y==oy and x<ox and screen.bold_cells[y-1][x-1]
        send(b"\r")
        assert "Oddcal 0.9pl9" in screen.line(1)
        send(b"\x1bq");send(b"\t\r")
        p.wait(timeout=3)
        assert p.returncode==0
    finally:
        if p.poll() is None:
            p.terminate();p.wait(timeout=3)
        os.close(m)
print("Full-screen Help/About, actual key bindings, scroll/resize and shared confirmation passed.")
