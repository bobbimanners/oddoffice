"""Actual terminal BEL and flash, while idle in the TUI."""
import datetime, fcntl, os, pathlib, pty, select, struct, subprocess, tempfile, termios, time
exe=str(pathlib.Path(__file__).resolve().parents[1]/'oddcal')
with tempfile.TemporaryDirectory() as root:
    dt=datetime.datetime.now(datetime.timezone.utc)+datetime.timedelta(seconds=4)
    subprocess.check_call([exe,'--path',root,'--timezone','UTC','new','--title','Reminder test','--start',dt.strftime('%Y-%m-%dT%H:%M:%SZ'),'--reminders','0'],stdout=subprocess.DEVNULL)
    master,slave=pty.openpty();fcntl.ioctl(slave,termios.TIOCSWINSZ,struct.pack('HHHH',25,80,0,0))
    p=subprocess.Popen([exe,'--path',root,'--timezone','UTC'],stdin=slave,stdout=slave,stderr=slave);os.close(slave)
    try:
        out=b'';end=time.monotonic()+8
        while time.monotonic()<end:
            if select.select([master],[],[],.25)[0]:out+=os.read(master,65536)
            if out.count(b'\x07')>=3 and out.count(b'\x1b[?5l')>=3:break
        assert out.count(b'\x07')==3 and out.count(b'\x1b[?5h')==3 and out.count(b'\x1b[?5l')==3
        end=time.monotonic()+1
        while time.monotonic()<end and b'Reminder: Reminder test' not in out:
            if select.select([master],[],[],.1)[0]:out+=os.read(master,65536)
        assert b'Reminder: Reminder test' in out
    finally:
        p.terminate();p.wait(timeout=3);os.close(master)
print('Idle terminal reminder: exactly three BELs, flashes and title notification passed.')
