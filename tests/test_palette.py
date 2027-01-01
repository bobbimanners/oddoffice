"""Shared palette config precedence, validation and calendar rendering."""
import os
from pathlib import Path
import subprocess
import tempfile
import pexpect

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as temp:
    home = Path(temp)
    env = dict(os.environ, HOME=temp, TERM="xterm", LC_ALL="C.UTF-8")
    for key in ("ODDOFFICE_CONFIG", "ODDTEXT_CONFIG", "ODDSHEET_CONFIG",
                "ODDCAL_CONFIG", "ODDJOB_CONFIG"):
        env.pop(key, None)
    (home / ".oddofficerc").write_text(
        "palette.classic.normal.fg = yellow\n"
        "palette.classic.normal.bg = red\n"
        "palette.classic.weekday.bg = green\n"
        "palette.classic.weekend.bg = magenta\n"
        "palette.classic.weekday-head.fg = white\n"
        "palette.classic.normal.bg = invalid\n"
        "theme = classic\n")
    for app in ("oddtext", "oddsheet", "oddcal", "oddjob"):
        exe = root / app / app
        p = home / ("." + app + "rc")
        p.write_text("palette.classic.normal.bg = cyan\n")
        out = subprocess.check_output([exe, "--keybindings"], env=env, text=True,
                                      stderr=subprocess.DEVNULL)
        assert "palette.classic.normal = 0;33;46\n" in out, (app, out)
        assert "palette.classic.weekday = 0;37;42\n" in out, (app, out)
        assert "palette.classic.weekday-head = 0;1;42;37\n" in out, (app, out)
        assert "palette.classic.weekend = 0;37;45\n" in out, (app, out)
        assert "palette.classic.weekend-grid = 0;36;45\n" in out, (app, out)
        p.unlink()
    directory = home / "personal"
    directory.mkdir()
    exe = root / "oddcal/oddcal"
    args = [str(exe), "--path", str(directory), "--timezone", "UTC"]
    for day in ("2027-01-01", "2027-01-02"):
        subprocess.check_output(args+["new", "--title", "Event "+day,
            "--start", day+"T09:00"], env=env)
    child = pexpect.spawn(args[0], args[1:]+["--date", "2027-01-01"],
                         env=env, encoding=None, dimensions=(45,140), timeout=5)
    try:
        child.expect_exact(b"\x1b[0;1;42;37m")
        child.expect_exact(b"Fri  2027-01-01")
        child.expect_exact(b"\x1b[0;1;33;45m")
        child.expect_exact(b"Sat  2027-01-02")
        child.send(b"4")
        child.expect_exact(b"\x1b[0;37;42m")
        child.expect_exact(b"\x1b[0;37;45m")
    finally:
        child.close(force=True)
print("Shared palette precedence, invalid-value rejection and calendar backgrounds passed.")
