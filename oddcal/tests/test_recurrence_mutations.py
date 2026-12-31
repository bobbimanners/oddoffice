"""Canonical occurrence editing, split, attendee/alarm preservation, calendar move."""
import pathlib, subprocess, tempfile, os
from datetime import datetime, timedelta, timezone
from collections import Counter
exe = str(pathlib.Path(__file__).resolve().parents[1] / 'oddcal')
with tempfile.TemporaryDirectory() as root:
    a=pathlib.Path(root)/'A'; b=pathlib.Path(root)/'B'
    a.mkdir(); b.mkdir()
    def cli(*args, good=True):
        p=subprocess.run([exe,'--path',root,'--timezone','America/Toronto',*args],capture_output=True,text=True)
        assert (p.returncode==0)==good,(args,p.stdout,p.stderr)
        return p.stdout.strip()
    uid=cli('new','--calendar','A','--title','Daily','--start','2027-03-11T09:00','--end','10:00','--rrule','FREQ=DAILY;COUNT=10','--reminders','0,15','--attendees','ATTENDEE;CN="Alice";PARTSTAT=ACCEPTED:mailto:alice@example.org\nbob@example.org')
    master=next(a.glob('*.ics'))
    raw=master.read_text()
    raw=raw.replace('END:VEVENT','BEGIN:VALARM\nACTION:AUDIO\nTRIGGER:-PT2M\nEND:VALARM\nEND:VEVENT',1)
    master.write_text(raw)
    cli('edit',uid,'--occurrence','2027-03-12','--title','Moved','--start','2027-03-13T14:00')
    cli('delete',uid,'--scope','one','--occurrence','2027-03-13')
    cli('edit',uid,'--scope','one','--occurrence','2027-03-17','--title','Future exception')
    cli('edit',uid,'--scope','following','--occurrence','2027-03-15','--start','2027-03-15T11:00',good=False)
    new=cli('edit',uid,'--scope','following','--occurrence','2027-03-15','--title','Tail','--move-to','B','--reminders','45')
    assert new!=uid
    head=master.read_text(); tail=next(b.glob('*.ics')).read_text()
    assert 'RRULE:FREQ=DAILY;COUNT=4' in head and 'RRULE:FREQ=DAILY;COUNT=6' in tail
    assert 'EXDATE;TZID=America/Toronto:20270313T090000' in head
    assert 'RECURRENCE-ID;TZID=America/Toronto:20270312T090000' in head
    assert 'RECURRENCE-ID;TZID=America/Toronto:20270317T090000' in tail
    assert 'ACTION:AUDIO' in tail and 'TRIGGER:-PT45M' in tail
    assert 'PARTSTAT=ACCEPTED' in tail and 'mailto:bob@example.org' in tail
    rows=cli('list','--from','2027-03-11','--days','10').splitlines()[1:]
    counts=Counter(row.split('\t')[4] for row in rows)
    assert counts=={'Daily':2,'Moved':1,'Tail':5,'Future exception':1},counts
    assert any('2027-03-13T14:00:00\t2027-03-13T15:00:00\tMoved' in row for row in rows)
    cli('delete',new,'--occurrence','2027-03-17')
    assert 'STATUS:CANCELLED' in next(b.glob('*.ics')).read_text()
    cli('delete',new,'--scope','following','--occurrence','2027-03-19')
    cli('edit',uid,'--move-to','B')
    assert not list(a.glob('*.ics'))
    assert 'attendees\tATTENDEE;' in cli('show',uid,'--calendar','B')
    assert 'other_alarms\t1' in cli('show',uid,'--calendar','B')
    cli('edit',uid,'--attendees','', '--reminders','')
    assert 'ACTION:AUDIO' in next(p for p in b.glob('*.ics') if uid in p.read_text()).read_text()
    cli('delete',uid)
    cli('delete',new)
    assert not list(b.glob('*.ics'))
print('Canonical recurrence split/exception, multi-calendar move, attendee and alarm tests passed.')
