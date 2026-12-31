#!/usr/bin/env python3
"""Shared Oddoffice full-screen preview, session-local apply/cancel, mouse toggle."""
import os, pty, fcntl, termios, struct, signal, subprocess, time, select, tempfile
from pathlib import Path
from tty_screen import Screen
os.chdir(Path(__file__).resolve().parent.parent)
with tempfile.TemporaryDirectory() as td:
    env=dict(os.environ, HOME=td, TERM="xterm", LC_ALL="C.UTF-8")
    folder=Path(td)/"personal";folder.mkdir()
    cmd=["./oddcal","--path",str(folder),"--theme","classic","--borders","vt100","--mouse"]
    m,s=pty.openpty()
    fcntl.ioctl(s,termios.TIOCSWINSZ,struct.pack("HHHH",25,80,0,0))
    p=subprocess.Popen(cmd,stdin=s,stdout=s,stderr=s,env=env);os.close(s)
    screen=Screen(25,80)
    def get(t=.23):
        data=b"";end=time.monotonic()+t
        while time.monotonic()<end:
            if select.select([m],[],[],.03)[0]:
                try:data+=os.read(m,65536)
                except OSError:break
        return screen.observed(data)
    def send(b,t=.23):
        os.write(m,b);return get(t)
    def click(x,y):
        return send(("\x1b[<0;%d;%dM\x1b[<0;%d;%dm"%(x,y,x,y)).encode())
    try:
        get()
        out=send(b"a")
        assert b"Advanced search" in out and b"\x1b[0;30;46m" in out
        # In the classic theme the modal is cyan, not a white rectangle.
        assert b"\x1b[0;30;47m" not in out
        send(b"\x1b")
        out=send(b"c")
        assert b"Select Calendars" in out and b"\x1b[0;30;47m" not in out
        send(b"\x1b")
        send(b"\x1bo");out=send(b"c")
        assert "Colour theme (live preview)" in screen.line(1,1)
        assert "Paper - black on white" in screen.line(5,2)
        out=click(10,5)
        assert b"\x1b[0;30;47m" in out
        assert "Colour theme (live preview)" in screen.line(1,1)
        out=send(b"\x1b")
        assert b"Oddcal" in out and b"\x1b[0;37;44m" in out
        send(b"\x1bo");send(b"c");send(b"\x1b[B\x1b[B\r")
        assert "Theme: light" in screen.line(25,1)
        send(b"\x1bo");send(b"l")
        assert "Line drawing (live preview)" in screen.line(1,1)
        out=click(5,6) # ascii preview, not apply yet
        assert "+-" in screen.line(21,1)
        # Redraw and resize inside the full-screen chooser.
        send(b"\x0c")
        fcntl.ioctl(m,termios.TIOCSWINSZ,struct.pack("HHHH",18,40,0,0))
        screen.resize(18,40);p.send_signal(signal.SIGWINCH);get(.6)
        assert "Line drawing (live preview)" in screen.line(1,1)
        send(b"\r")
        assert "Line drawing: ascii" in screen.line(18,1)
        send(b"\x1bo");out=send(b"m")
        assert b"\x1b[?1006l" in out and "Mouse off" in screen.line(18,1)
        send(b"\x1bo");out=send(b"m")
        assert b"\x1b[?1006h" in out and "Mouse on" in screen.line(18,1)
        send(b"\x1bq");send(b"o");assert p.wait(timeout=3)==0
    finally:
        if p.poll() is None:p.kill();p.wait()
        os.close(m)
print("Cyan dialogs, shared preview click/apply/cancel, resize, redraw and mouse toggle passed.")
