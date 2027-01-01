"""Status messages survive incidental redraws and remain non-blocking."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import pexpect

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"oddcal/tests"))
from tty_screen import Screen

with tempfile.TemporaryDirectory() as td:
    home=Path(td)
    env=dict(os.environ, HOME=td, TERM="xterm", LC_ALL="C.UTF-8")
    for key in ("DISPLAY","ODDOFFICE_CONFIG","ODDTEXT_CONFIG","ODDSHEET_CONFIG",
                "ODDCAL_CONFIG","ODDJOB_CONFIG"):
        env.pop(key,None)
    (home/".oddofficerc").write_text("mouse = on\nclipboard = file\n")
    live=[]
    def start(app,args):
        exe=ROOT/app/app
        p=pexpect.spawn(str(exe),[str(a) for a in args],env=env,encoding=None,
                        dimensions=(25,100),timeout=5)
        live.append(p)
        screen=Screen(25,100)
        read(p,screen)
        return p,screen
    def read(p,screen):
        while True:
            try: screen.feed(p.read_nonblocking(65536,timeout=.12))
            except pexpect.TIMEOUT: break
    def send(pair,keys):
        p,screen=pair
        p.send(keys);read(p,screen)
    def footer(pair,text):
        s=pair[1].line(25,1,100)
        assert text in s,(text,s,pair[1].snapshot().decode())
    try:
        doc=home/"doc.txt";doc.write_text("Hello")
        text=start("oddtext",[doc])
        send(text,b"\x01\x03")
        footer(text,"characters copied")
        send(text,b"\x1b[<0;10;5m\x1b[C")
        footer(text,"characters copied")
        # Same command result is freshly painted, even while latched.
        send(text,b"\x01\x03");footer(text,"characters copied")

        sheet=home/"sheet.ods"
        subprocess.check_call([ROOT/"oddsheet/oddsheet",sheet,"--set","A1","17","--save"],
                              env=env,stdout=subprocess.DEVNULL)
        grid=start("oddsheet",[sheet])
        send(grid,b"\x03")
        footer(grid,"Copied 1 x 1 values")
        send(grid,b"\x1b[<0;10;5m\x1b[C")
        footer(grid,"Copied 1 x 1 values")

        cal=home/"calendar";cal.mkdir()
        cmd=[str(ROOT/"oddcal/oddcal"),"--path",str(cal),"--timezone","UTC"]
        subprocess.check_output(cmd+["new","--title","Meeting","--start","2027-01-04T09:00"],env=env)
        agenda=start("oddcal",cmd[1:]+["--date","2027-01-04"])
        send(agenda,b"\x03")
        footer(agenda,"Occurrence copied")
        send(agenda,b"\x1b[<0;30;5m\x1b[C")
        footer(agenda,"Occurrence copied")

        notes=home/"notes";notes.mkdir()
        (notes/"Test.md").write_text("---\ntitle: Test\ntags: [work]\n---\n- [ ] Task\n")
        job=start("oddjob",[notes])
        send(job,b"\x1b[B\x03")
        footer(job,"Note copied")
        send(job,b"\x18")
        footer(job,"Note cut (pending move)")
        send(job,b"\x16")
        assert b"Paste note filename" in job[1].snapshot(),job[1].snapshot()
        send(job,b"\x1b")
        footer(job,"Note cut (pending move)")
        # No timer-driven repaint is required. Once the hold period elapses,
        # the next normal redraw restores static help.
        time.sleep(5.2)
        for pair,label in ((text,"Menu"),(grid,"Style:"),(agenda,"Arrows date"),(job,"Properties/Rename")):
            send(pair,b"\x1b[C")
            footer(pair,label)
    finally:
        for p in live: p.close(force=True)
print("All four status bars retain feedback, restore idle help, and do not consume the next key.")
