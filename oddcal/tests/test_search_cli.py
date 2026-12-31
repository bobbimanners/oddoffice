#!/usr/bin/env python3
"""Relative date and shared query matching regression tests."""
import datetime as dt
import os
import subprocess
import tempfile
from pathlib import Path

os.chdir(Path(__file__).resolve().parent.parent)
with tempfile.TemporaryDirectory() as td:
    env = dict(os.environ, HOME=td, TZ="UTC", LC_ALL="C.UTF-8")
    root = Path(td)/"calendars"
    (root/"personal").mkdir(parents=True)
    (root/"work").mkdir()
    cmd = ["./oddcal", "--path", str(root), "--timezone", "UTC"]
    def cli(*args):
        return subprocess.check_output(cmd+list(args), env=env, text=True)
    today = dt.datetime.now(dt.timezone.utc).date()
    tomorrow = today + dt.timedelta(days=1)
    monday = today + dt.timedelta(days=(7-today.weekday())%7 or 7)
    u = cli("new","--calendar","personal","--title","Blue Québec",
            "--description","Dental review","--location","Main Clinic",
            "--start","tomorrow 09:00","--end","10:30").strip()
    v = cli("new","--calendar","work","--title","Québec Blue",
            "--location","Other Clinic","--start","yesterday 09:00").strip()
    assert "start\t"+str(tomorrow)+"T09:00:00" in cli("show",u)
    assert "duration_seconds\t5400" in cli("show",u)
    assert "start\t"+str(today-dt.timedelta(days=1)) in cli("show",v)
    def listing(*args):
        return cli("list","--from","yesterday","--through","tomorrow",*args)
    assert u in listing("--query","CLINIC BLUE QUÉBEC")
    assert v in listing("--query","CLINIC BLUE QUÉBEC")
    assert u in listing("--query",'"blue québec"') and v not in listing("--query",'"blue québec"')
    assert u not in listing("--query","clinic impossible")
    assert u in listing("--description-query","review dental","--location-query","clinic main")
    assert u not in listing("--title-query","dental")
    assert v not in listing("--calendar","personal","--query","blue")
    assert u in listing("--calendar","personal","--query","blue")
    cli("edit",u,"--start","next monday 14:00")
    assert "start\t"+str(monday)+"T14:00:00" in cli("show",u)
    assert "duration_seconds\t5400" in cli("show",u)
    cli("delete",u)
    assert u not in cli("list","--from","next monday","--days","1")
print("Natural dates, duration preservation, case-insensitive AND/phrase and field queries passed.")
