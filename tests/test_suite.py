"""Suite-wide configuration precedence and real terminal command dispatch."""
import os
import pathlib
import subprocess
import tempfile
import pexpect

ROOT = pathlib.Path(__file__).resolve().parents[1]
APPS = ("oddtext", "oddsheet", "oddcal", "oddjob", "oddperson")

with tempfile.TemporaryDirectory() as tmp:
    home = pathlib.Path(tmp)
    env = dict(os.environ, HOME=tmp, TERM="xterm", LC_ALL="C")
    for name in ("ODDOFFICE_CONFIG", "ODDTEXT_CONFIG", "ODDSHEET_CONFIG",
                 "ODDCAL_CONFIG", "ODDJOB_CONFIG", "ODDPERSON_CONFIG"):
        env.pop(name, None)
    (home / ".oddofficerc").write_text(
        "theme = amber\nborders = ascii\nmouse = off\n"
        "bind.quit = Alt-Z\nbind.find = F8\n")
    for name in APPS:
        exe = str(ROOT / name / name)
        local = home / ("." + name + "rc")
        defaults = subprocess.check_output([exe, "--default-config"], env=env, text=True)
        assert "bind.quit = Alt-Q\n" in defaults, (name, defaults)
        out = subprocess.check_output([exe, "--keybindings"], env=env, text=True)
        assert "theme = amber" in out, (name, out)
        assert "borders = ascii" in out and "mouse = off" in out, name
        assert "bind.quit = Alt-Z\n" in out and "bind.find = F8\n" in out, name
        local.write_text("theme = classic\nbind.quit = Alt-W\n")
        out = subprocess.check_output([exe, "--keybindings"], env=env, text=True)
        assert "theme = classic" in out and "bind.quit = Alt-W\n" in out, name
        assert "bind.find = F8\n" in out, name
        # All five should actually dispatch the remapped physical key.
        args = []
        if name == "oddcal":
            cal = home / "calendars"
            cal.mkdir()
            args = ["--path", str(cal)]
        elif name == "oddjob":
            notes = home / "notes"
            notes.mkdir()
            (notes / "check.md").write_text("- [ ] first\n- [x] second\n")
            args = [str(notes)]
        child = pexpect.spawn(exe, args, env=env, dimensions=(25, 100), timeout=8)
        try:
            child.expect_exact(name.capitalize().encode())
            if name == "oddjob":
                # Check off the first item from the preview, then prove the
                # destructive action defaults to Cancel.
                child.send(b"\t ")
                child.expect_exact(b"- [x] first")
                child.send(b"d")
                child.expect_exact(b"Delete selected note?")
                child.send(b"\r")
                child.expect_exact(b"check")
                assert (notes / "check.md").read_text().startswith("- [x]")
            child.send(b"\x1bw")
            if name in ("oddcal", "oddjob", "oddperson"):
                child.expect_exact(("Exit " + name.capitalize() + "?").encode())
                child.send(b"o")
            child.expect(pexpect.EOF)
            child.close()
            assert child.exitstatus == 0, (name, child.exitstatus)
        finally:
            child.close(force=True)
        local.unlink()
        print(name + ": shared RC, local override, configurable quit and TUI smoke passed")
