#!/usr/bin/env python3
"""Simulate a sync while Oddcal is open, before and during the editor."""
import os, pty, fcntl, termios, struct, subprocess, time, select, tempfile
from pathlib import Path
from tty_screen import Screen
os.chdir(Path(__file__).resolve().parent.parent)
with tempfile.TemporaryDirectory() as td:
    env = dict(os.environ, HOME=td, TERM='xterm', LC_ALL='C.UTF-8')
    folder = Path(td) / 'personal'; folder.mkdir()
    cmd = ['./oddcal', '--path', str(folder), '--timezone', 'America/Toronto']
    def cli(*args):
        return subprocess.check_output(cmd + list(args), env=env, text=True).strip()
    uid = cli('new', '--title', 'Initial appointment', '--start', '2027-01-04T09:00', '--end', '2027-01-04T10:00')
    m, s = pty.openpty()
    fcntl.ioctl(s, termios.TIOCSWINSZ, struct.pack('HHHH', 45, 140, 0, 0))
    p = subprocess.Popen(cmd + ['--date', '2027-01-04'], stdin=s, stdout=s, stderr=s, env=env)
    os.close(s)
    screen = Screen(45, 140)
    def get(t=.35):
        stop = time.monotonic() + t
        while time.monotonic() < stop:
            if select.select([m], [], [], .03)[0]:
                try: screen.feed(os.read(m, 65536))
                except OSError: break
        return screen.snapshot()
    def send(v):
        os.write(m, v); return get()
    try:
        assert b'Initial appointment' in get(.6)
        cli('edit', uid, '--title', 'Remote title')
        assert b'Remote title' in send(b'\r')
        send(b'\x01Local title')
        cli('edit', uid, '--location', 'Remote room')
        assert b'Event saved' in send(b'\x13'), screen.snapshot()
        data = cli('show', uid)
        assert 'title\tLocal title' in data and 'location\tRemote room' in data, data
        send(b'\r'); send(b'\x01Conflicting local title')
        cli('edit', uid, '--title', 'Conflicting remote title')
        out = send(b'\x13')
        assert b'Both you and' in out and b'Your draft' in out and b'On disk' in out, screen.snapshot()
        assert b'Conflicting local title' in out and b'Conflicting remote title' in out, screen.snapshot()
        assert 'title\tConflicting remote title' in cli('show', uid)
        send(b'\r') # default Cancel: keep draft open
        assert b'Conflicting local title' in get()
        send(b'\x13'); send(b'o') # explicitly discard draft and reload just this file
        assert b'Conflicting remote title' in get(), screen.snapshot()
        send(b'\x1b')
        assert b'Exit Oddcal' not in send(b'q')
        assert b'Reloaded calendars.' not in send(b'r')
        assert b'Reloaded calendars.' in send(b'\x12')
        assert b'Exit Oddcal' in send(b'\x1bq')
        send(b'o'); assert p.wait(timeout=3) == 0
    finally:
        if p.poll() is None: p.kill(); p.wait()
        os.close(m)
print('Targeted reload, three-way merge, conflict confirmation and modifier shortcuts passed.')
