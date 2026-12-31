#!/usr/bin/env python3
"""Configured creation target, explicit overrides and fail-closed selection."""
import os, pty, fcntl, termios, struct, subprocess, time, select, tempfile
from pathlib import Path
from tty_screen import Screen

os.chdir(Path(__file__).resolve().parent.parent)
with tempfile.TemporaryDirectory() as d:
    home=Path(d)
    root=home/"vdir"
    personal=root/"person-id"
    work=root/"work-id"
    for folder,name in ((personal,"Personal"),(work,"Work")):
        folder.mkdir(parents=True)
        (folder/"displayname").write_text(name+"\n")
    rc=home/".oddcalrc"
    shared=home/".oddofficerc"
    env=dict(os.environ, HOME=d, LC_ALL="C.UTF-8", TERM="xterm")
    env.pop("ODDCAL_CONFIG",None)
    env.pop("ODDOFFICE_CONFIG",None)
    cmd=["./oddcal","--path",str(root),"--timezone","UTC"]

    def cli(*args,ok=True):
        p=subprocess.run(cmd+list(args),env=env,text=True,capture_output=True)
        assert (p.returncode==0)==ok,(args,p.stderr,p.stdout)
        return p.stdout.strip() if ok else p.stderr

    def new(title,*args,ok=True):
        return cli("new","--title",title,"--start","2027-01-04T09:00",*args,ok=ok)

    def contains(folder,uid):
        return any(uid in file.read_text() for file in folder.glob("*.ics"))

    assert "Specify --calendar" in new("No default",ok=False)
    shared.write_text("default_calendar = Work\n")
    assert contains(work,new("Shared default"))
    rc.write_text("default_calendar = Personal\n")
    assert contains(personal,new("Local default"))
    override=new("Explicit override","--calendar","Work")
    assert contains(work,override)
    assert "calendar\tWork" in cli("show",override)
    cli("edit",override,"--title","Edited override")
    assert contains(work,override) and not contains(personal,override)
    for setting in ("person-id", str(personal), "~/vdir/person-id"):
        rc.write_text("default_calendar = "+setting+"\n")
        assert contains(personal,new("Default "+setting))
    for setting in ("missing", "Work\nread_only_calendar = Work"):
        rc.write_text("default_calendar = "+setting+"\n")
        assert "Default calendar missing, ambiguous or read-only" in new("Not created",ok=False)
        assert contains(personal,new("Explicit on invalid default","--calendar","Personal"))
    (work/"displayname").write_text("Personal\n")
    rc.write_text("default_calendar = Personal\n")
    assert "ambiguous" in new("Not created",ok=False)
    assert contains(personal,new("Unambiguous path","--calendar",str(personal)))
    (work/"displayname").write_text("Work\n")

    def session(invalid=False):
        m,s=pty.openpty()
        fcntl.ioctl(s,termios.TIOCSWINSZ,struct.pack("HHHH",40,120,0,0))
        child=subprocess.Popen(cmd+["--date","2027-01-04"],stdin=s,stdout=s,stderr=s,env=env)
        os.close(s)
        screen=Screen(40,120)
        def get(t=.24):
            data=b"";end=time.monotonic()+t
            while time.monotonic()<end:
                if select.select([m],[],[],.04)[0]:
                    try:data+=os.read(m,65536)
                    except OSError:break
            return screen.observed(data)
        def send(b):
            os.write(m,b);return get()
        try:
            get();send(b"n")
            if invalid:
                screen.find("(no calendar)")
                screen.find("Default calendar unavailable")
                send(b"Invalid default title");send(b"\x13")
                screen.find("Choose a writable calendar")
                send(b"\t\r")
                screen.find("Calendar");send(b"w")
            else:
                screen.find("Personal")
                send(b"Manual destination");send(b"\t\r");send(b"w")
            assert b"Event saved" in send(b"\x13")
            if not invalid:
                send(b"n")
                # The manual Work destination must not change the configured default.
                # Check the calendar field, not the calendar name in the background.
                x,y=screen.find("Calendar")
                assert "Personal" in screen.line(y,x),screen.snapshot()
                send(b"\x1b")
            send(b"\x1bq");send(b"o");assert child.wait(timeout=3)==0
        finally:
            if child.poll() is None:child.kill();child.wait()
            os.close(m)

    rc.write_text("default_calendar = Personal\n")
    session()
    assert any("SUMMARY:Manual destination" in f.read_text() for f in work.glob("*.ics"))
    rc.write_text("default_calendar = missing\n")
    session(True)
    assert any("SUMMARY:Invalid default title" in f.read_text() for f in work.glob("*.ics"))
    assert "# default_calendar = Personal" in cli("--default-config")
print("Default calendar CLI/TUI, name/path aliases, precedence, override and invalid targets passed.")
