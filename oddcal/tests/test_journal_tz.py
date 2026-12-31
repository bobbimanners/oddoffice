import os, pathlib, subprocess, tempfile
from collections import Counter
exe=str(pathlib.Path(__file__).resolve().parents[1]/'oddcal')
with tempfile.TemporaryDirectory() as td:
    home=pathlib.Path(td)/'home';home.mkdir()
    root=pathlib.Path(td)/'cal';root.mkdir()
    a=root/'A';b=root/'B';a.mkdir();b.mkdir()
    env=dict(os.environ,HOME=str(home))
    def cli(*args,good=True):
        p=subprocess.run([exe,'--path',str(root),'--timezone','UTC',*args],env=env,capture_output=True,text=True)
        assert (p.returncode==0)==good,(args,p.stdout,p.stderr)
        return p.stdout.strip()
    uid=cli('new','--calendar','A','--title','Daily original','--start','2027-03-10T09:00Z','--end','10:00','--rrule','FREQ=DAILY;COUNT=7')
    master=next(a.glob('*.ics'));original=master.read_bytes()
    cli('edit',uid,'--occurrence','2027-03-12','--title','Changed')
    cli('delete',uid,'--occurrence','2027-03-13')
    cli('restore',uid,'--occurrence','2027-03-13')
    cli('restore',uid,'--occurrence','2027-03-12')
    assert 'Changed' not in cli('list','--from','2027-03-10','--days','7')
    assert len(cli('list','--from','2027-03-10','--days','7').splitlines())==8
    before=master.read_bytes()
    tail=cli('edit',uid,'--scope','following','--occurrence','2027-03-14','--move-to','B','--title','Tail')
    assert len(list(b.glob('*.ics')))==1
    assert 'Split series' in cli('history')
    assert 'BEFORE:' in cli('history','1') and 'AFTER:' in cli('history','1')
    cli('undo');assert master.read_bytes()==before and not list(b.glob('*.ics'))
    cli('undo');cli('undo');cli('undo');cli('undo');assert master.read_bytes()==original
    cli('edit',uid,'--title','Local edit')
    changed=master.read_bytes();master.write_bytes(changed+b'\r\n')
    cli('undo',good=False);assert master.read_bytes()==changed+b'\r\n'
    master.write_bytes(changed)
    (home/'.oddcalrc').write_text('read_only_calendar = A\n')
    cli('undo',good=False);cli('edit',uid,'--title','Blocked',good=False);cli('delete',uid,good=False);cli('new','--calendar','A','--title','Blocked','--start','tomorrow',good=False)
    (home/'.oddcalrc').unlink()
    cli('undo');assert master.read_bytes()==original
    cli('undo');assert not master.exists()
    extra=cli('new','--calendar','A','--title','Extra dates','--start','2027-04-01T09:00Z','--rrule','FREQ=WEEKLY;COUNT=2')
    cli('rdate-add',extra,'--occurrence','2027-04-03')
    assert 'Extra dates' in cli('list','--from','2027-04-03','--days','1')
    cli('rdate-remove',extra,'--occurrence','2027-04-03')
    assert 'Extra dates' not in cli('list','--from','2027-04-03','--days','1')
    cli('undo');assert 'Extra dates' in cli('list','--from','2027-04-03','--days','1')
    cli('undo');assert 'Extra dates' not in cli('list','--from','2027-04-03','--days','1')
    cli('undo')
    # identical TZID scoped by resource, embedded transition definitions take precedence
    zone='''BEGIN:VTIMEZONE
TZID:Custom/Offset
BEGIN:STANDARD
DTSTART:20261101T020000
TZOFFSETFROM:-0400
TZOFFSETTO:-0500
RRULE:FREQ=YEARLY;BYMONTH=11;BYDAY=1SU
END:STANDARD
BEGIN:DAYLIGHT
DTSTART:20270314T020000
TZOFFSETFROM:-0500
TZOFFSETTO:-0400
RRULE:FREQ=YEARLY;BYMONTH=3;BYDAY=2SU
END:DAYLIGHT
END:VTIMEZONE
'''
    event='''BEGIN:VCALENDAR
VERSION:2.0
BEGIN:VEVENT
UID:embedded
DTSTART;TZID=Custom/Offset:20270313T090000
DTEND;TZID=Custom/Offset:20270313T100000
SUMMARY:Custom timezone
RRULE:FREQ=DAILY;COUNT=3
END:VEVENT
'''+zone+'END:VCALENDAR\n'
    (a/'embedded.ics').write_text(event)
    (b/'fixed.ics').write_text('''BEGIN:VCALENDAR
VERSION:2.0
BEGIN:VTIMEZONE
TZID:Custom/Offset
BEGIN:STANDARD
DTSTART:20200101T000000
TZOFFSETFROM:+0230
TZOFFSETTO:+0230
END:STANDARD
END:VTIMEZONE
BEGIN:VEVENT
UID:fixed
DTSTART;TZID=Custom/Offset:20270313T090000
DTEND;TZID=Custom/Offset:20270313T100000
SUMMARY:Fixed
END:VEVENT
END:VCALENDAR
''')
    out=cli('list','--from','2027-03-13','--days','3')
    assert '2027-03-13T14:00:00\t2027-03-13T15:00:00\tCustom timezone' in out,out
    assert '2027-03-14T13:00:00\t2027-03-14T14:00:00\tCustom timezone' in out,out
    assert '2027-03-13T06:30:00\t2027-03-13T07:30:00\tFixed' in out,out
    cli('edit','embedded','--occurrence','2027-03-14','--title','DST day')
    out=cli('list','--from','2027-03-14','--days','1')
    assert '2027-03-14T13:00:00\t2027-03-14T14:00:00\tDST day' in out,out
    cli('undo');assert (a/'embedded.ics').read_text()==event
print('Persistent multi-undo, exact snapshots, recurrence restore, protected calendars and scoped VTIMEZONE DST passed.')
