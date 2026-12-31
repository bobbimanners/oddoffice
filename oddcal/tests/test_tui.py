#!/usr/bin/env python3
"""Development-only PTY smoke test: no runtime Python requirement."""
import os, pty, fcntl, termios, struct, signal, subprocess, time, select
from pathlib import Path
from tty_screen import Screen
os.chdir(Path(__file__).resolve().parent.parent)
def check(r,c):
    master,slave=pty.openpty()
    fcntl.ioctl(slave,termios.TIOCSWINSZ,struct.pack("HHHH",r,c,0,0))
    p=subprocess.Popen(["./oddcal","--path","tests/fixture","--date","2026-03-08","--timezone","America/Toronto","--read-only"],stdin=slave,stdout=slave,stderr=slave)
    os.close(slave)
    screen=Screen(r,c)
    def get():
        out=b""
        stop=time.monotonic()+0.25
        while time.monotonic()<stop:
            if select.select([master],[],[],0.05)[0]:
                try: out+=os.read(master,65536)
                except OSError: break
        return screen.observed(out)
    try:
        assert b"Oddcal" in get()
        for i in b"1234567":
            os.write(master,bytes([i]))
            assert b"Oddcal" in get()
        os.write(master,b"\x1bv")
        assert b"Three day" in get()
        os.write(master,b"\x1b");get()
        fcntl.ioctl(master,termios.TIOCSWINSZ,struct.pack("HHHH",24,80,0,0))
        screen.resize(24,80)
        p.send_signal(signal.SIGWINCH)
        assert b"Oddcal" in get()
        os.write(master,b"\x1bq");assert b"Exit Oddcal" in get()
        os.write(master,b"o");get()
        assert p.wait(timeout=2)==0
    finally:
        if p.poll() is None:p.kill();p.wait()
        os.close(master)
for dims in ((18,40),(25,80),(78,101),(44,200)):
    check(*dims)
    print("PTY smoke passed %dx%d"%dims)
