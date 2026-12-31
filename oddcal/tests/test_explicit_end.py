#!/usr/bin/env python3
"""Google-compatible explicit ends; preserve existing durations and all-day semantics."""
from pathlib import Path
import os
import subprocess
import tempfile

os.chdir(Path(__file__).resolve().parent.parent)
with tempfile.TemporaryDirectory() as tmp:
    home=Path(tmp)
    folder=home/"personal"
    folder.mkdir()
    env=dict(os.environ,HOME=tmp,TZ="UTC",LC_ALL="C")
    env.pop("ODDOFFICE_CONFIG",None)
    env.pop("ODDCAL_CONFIG",None)
    cmd=["./oddcal","--path",str(folder),"--timezone","UTC"]
    def cli(*args):
        return subprocess.check_output(cmd+list(args),env=env,text=True).strip()
    def resource(uid):
        return next(f for f in folder.glob("*.ics") if "UID:"+uid in f.read_text())
    def props(f,name):
        return [line for line in f.read_text().splitlines() if line.startswith((name+":",name+";"))]
    def assert_zero(f):
        start=props(f,"DTSTART")
        assert len(start)==1 and props(f,"DTEND")==[start[0].replace("DTSTART","DTEND",1)],f.read_text()
        assert not props(f,"DURATION"),f.read_text()
    for tz in ("UTC","America/Toronto","floating"):
        uid=cli("new","--title","Zero "+tz,"--start","2027-01-04T09:00","--tz",tz)
        assert_zero(resource(uid))
        assert "duration_seconds\t0" in cli("show",uid)
        cli("edit",uid,"--start","2027-01-04T10:10")
        assert_zero(resource(uid))
    def fixture(uid,start,extra=""):
        f=folder/(uid+".ics")
        f.write_text("BEGIN:VCALENDAR\nVERSION:2.0\nBEGIN:VEVENT\nUID:"+uid+
                     "\nDTSTAMP:20260101T000000Z\nDTSTART"+start+"\n"+extra+
                     "SUMMARY:Imported\nEND:VEVENT\nEND:VCALENDAR\n")
        return f
    f=fixture("implicit", ";TZID=America/Toronto:20270104T110000")
    old=f.read_bytes()
    assert "duration_seconds\t0" in cli("show","implicit")
    assert f.read_bytes()==old  # merely reading must never mutate the vdir
    cli("edit","implicit","--title","Changed title")
    assert_zero(f)
    f=fixture("zero-duration",":20270104T120000Z","DURATION:PT0S\n")
    cli("edit","zero-duration","--title","Explicit now")
    assert_zero(f)
    f=fixture("positive-duration",":20270104T130000Z","DURATION:PT45M\n")
    cli("edit","positive-duration","--title","Keep duration")
    assert props(f,"DURATION")==["DURATION:PT45M"] and not props(f,"DTEND")
    assert "duration_seconds\t2700" in cli("show","positive-duration")
    f=fixture("all-day",";VALUE=DATE:20270104")
    cli("edit","all-day","--title","Keep all-day convention")
    assert not props(f,"DTEND") and "duration_seconds\t86400" in cli("show","all-day")
    uid=cli("new","--title","All day","--start","2027-01-04")
    assert props(resource(uid),"DTEND")==["DTEND;VALUE=DATE:20270105"]
    (home/".oddcalrc").write_text("default_duration = 30\n")
    uid=cli("new","--title","Configured interval","--start","2027-01-04T09:00Z")
    assert props(resource(uid),"DTEND")==["DTEND:20270104T093000Z"]
    uid=cli("new","--title","Explicit zero overrides config","--start","2027-01-04T09:00Z","--end","2027-01-04T09:00Z")
    assert_zero(resource(uid))
print("Google-compatible explicit zero ends, imported-event edits, all-day and configured durations passed.")
