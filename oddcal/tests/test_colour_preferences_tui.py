#!/usr/bin/env python3
"""Calendar colour previews, exact-path preference persistence and cancellation."""
import os, pty, fcntl, termios, struct, subprocess, time, select, tempfile
from pathlib import Path
from tty_screen import Screen

os.chdir(Path(__file__).resolve().parent.parent)
with tempfile.TemporaryDirectory() as td:
    home=Path(td)
    env=dict(os.environ, HOME=td, TERM="xterm", LC_ALL="C.UTF-8")
    env.pop("ODDOFFICE_CONFIG",None)
    env.pop("ODDCAL_CONFIG",None)
    root=home/"calendars"
    personal=root/"personal"
    work=root/"work"
    personal.mkdir(parents=True)
    work.mkdir()
    # A generic rule after an old specific rule takes precedence until the
    # user chooses a new colour. All unrelated lines must survive.
    rc=home/"settings.rc"
    rc.write_text("# preserve this comment\ncolour."+str(personal)+" = red\n"
                  "colour.personal = green\ncolour.work = magenta\n"
                  "timezone = UTC")  # deliberately no final newline
    path=home/"custom-rc"
    path.symlink_to(rc)
    env["ODDCAL_CONFIG"]=str(path)
    cmd=["./oddcal","--path",str(root),"--theme","classic","--mouse"]

    def session(change,initial=True):
        m,s=pty.openpty()
        fcntl.ioctl(s,termios.TIOCSWINSZ,struct.pack("HHHH",25,80,0,0))
        p=subprocess.Popen(cmd,stdin=s,stdout=s,stderr=s,env=env)
        os.close(s)
        screen=Screen(25,80)
        def get(t=.23):
            data=b"";end=time.monotonic()+t
            while time.monotonic()<end:
                if select.select([m],[],[],.04)[0]:
                    try:data+=os.read(m,65536)
                    except OSError:break
            return screen.observed(data)
        def send(b):
            os.write(m,b);return get()
        def click(label):
            x,y=screen.find(label)
            return send(("\x1b[<0;%d;%dM\x1b[<0;%d;%dm"%(x,y,x,y)).encode())
        try:
            get()
            send(b"\x1bo");out=send(b"a")
            screen.find("Calendar colour")
            screen.find("personal");screen.find("work")
            # Both previews use the actual ANSI event palette.
            if initial:
                assert b"\x1b[0;30;42" in out or not change, out
                assert b"\x1b[0;37;45" in out, out
            click("personal")
            screen.find("Colour")
            out=send(b"\x0c")
            assert b"\x1b[0;30;46" in out and b"\x1b[0;37;41" in out
            if change:
                click("cyan")
                screen.find("Calendar colour saved")
            else:
                # The last choice is preselected after restarting.
                screen.find("> cyan")
                send(b"\x1b")
            out=send(b"c")
            screen.find("[x] personal")
            assert b"\x1b[0;30;46" in out
            send(b"\x1b")
            send(b"\x1bq");send(b"o")
            assert p.wait(timeout=3)==0
        finally:
            if p.poll() is None:p.kill();p.wait()
            os.close(m)

    session(True)
    stored=rc.read_text()
    assert path.is_symlink()
    assert "# preserve this comment\n" in stored
    assert "colour.personal = green\ncolour.work = magenta\ntimezone = UTC\n" in stored
    assert stored.count("colour."+str(personal)+" = ")==1
    assert stored.endswith("colour."+str(personal)+" = cyan\n")
    assert not (home/".oddcalrc").exists()
    session(False)
    assert rc.read_text()==stored
    # Create a missing default RC without touching the custom one.
    env.pop("ODDCAL_CONFIG")
    session(True,initial=False)
    assert (home/".oddcalrc").read_text()=="colour."+str(personal)+" = cyan\n"
    assert rc.read_text()==stored
    # Verify the Google-compatible zero-duration convention in the actual file,
    # including an explicit equal end and a later start-only edit.
    def cli(*args):
        return subprocess.check_output(cmd[:3]+list(args),env=env,text=True).strip()
    for end in ([],["--end","2027-01-04T09:00"]):
        uid=cli("new","--calendar","personal","--title","Zero duration","--start","2027-01-04T09:00",*end)
        event=next(p for p in personal.glob("*.ics") if uid in p.read_text())
        assert any(line.replace("DTSTART","DTEND",1) in event.read_text().splitlines() for line in event.read_text().splitlines() if line.startswith("DTSTART"))
        cli("edit",uid,"--start","2027-01-04T10:00")
        assert any(line.replace("DTSTART","DTEND",1) in event.read_text().splitlines() for line in event.read_text().splitlines() if line.startswith("DTSTART"))
        assert "duration_seconds\t0" in cli("show",uid)
print("Colour preview, atomic RC persistence, restart, cancel and explicit zero-duration events passed.")
