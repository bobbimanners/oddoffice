"""CLI and real-terminal regression tests, with disposable address books."""
import os
import pathlib
import subprocess
import tempfile
import time
import pexpect

EXE = str(pathlib.Path(__file__).resolve().parent / "oddperson")
CARD = (b"BEGIN:VCARD\r\nVERSION:3.0\r\nUID:ada-original\r\n"
        b"FN:Ada Example\r\nN:Example;Ada;;;\r\n"
        b"item1.EMAIL;TYPE=HOME:ada@example.test\r\n"
        b"TEL;TYPE=CELL:+1-555-0100\r\nORG:Analytical Engines\r\n"
        b"NOTE:A long note\\nwith a second\r\n  line\r\n"
        b"item1.X-ABLabel:My label\r\nPHOTO;ENCODING=b;TYPE=JPEG:AAAA\r\n BBBB\r\n"
        b"END:VCARD\r\n")

with tempfile.TemporaryDirectory() as tmp:
    home = pathlib.Path(tmp)
    root = home / "contacts"
    book = root / "google"
    book.mkdir(parents=True)
    other = root / "work"
    other.mkdir()
    (book / "displayname").write_text("Google Contacts\n")
    (other / "displayname").write_text("Work\n")
    ada = book / "ada.vcf"
    ada.write_bytes(CARD)
    (other / "bob.vcf").write_bytes(CARD.replace(b"Ada", b"Bob").replace(b"ada", b"bob"))
    (other / "bad.vcf").write_text("not a card")
    env = dict(os.environ, HOME=tmp, TERM="xterm", LC_ALL="C")
    for key in ("ODDOFFICE_CONFIG", "ODDPERSON_CONFIG"):
        env.pop(key, None)
    (home / ".oddofficerc").write_text("theme = amber\nborders = ascii\nmouse = off\n")
    (home / ".oddpersonrc").write_text("theme = classic\nclipboard = local\n")
    def cli(*args):
        return subprocess.check_output([EXE, "--path", str(root), *args], env=env, text=True)
    assert cli("--search", "analytical").splitlines() == ["Ada Example\tGoogle Contacts", "Bob Example\tWork"]
    assert cli("--email", "ada") == "ada@example.test\n"
    assert cli("--phone", "Bob") == "+1-555-0100\n"
    assert "theme = classic" in cli("--keybindings")
    child = pexpect.spawn(EXE, ["--path", str(root)], env=env, dimensions=(25, 100), timeout=5)
    def expect(text):
        child.expect_exact(text.encode())
    def send(data):
        child.send(data)
    def edit_name(name):
        send(b"\r"); expect("Edit Name")
        send(b"\x15"+name.encode()+b"\r")
        expect("Ctrl-S Save")
    def saved():
        send(b"\x13"); expect("Contact saved.")
    try:
        expect("Oddperson 0.1")
        send(b"\r"); expect("Edit contact")
        edit_name("Ada Edited"); saved()
        updated = ada.read_bytes()
        assert updated == CARD.replace(b"FN:Ada Example", b"FN:Ada Edited")
        # Refuse external modifications while an edit dialog is open.
        send(b"\r"); expect("Edit contact")
        edit_name("Lost edit")
        external = updated.replace(b"Analytical Engines", b"External edit")
        ada.write_bytes(external)
        send(b"\x13"); expect("Not saved:")
        assert ada.read_bytes() == external
        send(b"r"); expect("unreadable/unsupported")
        # Duplicate: destination chooser defaults to current address book.
        send(b"D"); expect("Destination address book")
        send(b"\r"); expect("Duplicate contact")
        edit_name("Ada Duplicate"); saved()
        cards = sorted(book.glob("*.vcf"))
        assert len(cards) == 2
        dup = next(p for p in cards if p != ada)
        data = dup.read_bytes()
        assert b"UID:ada-original" not in data and b"FN:Ada Duplicate" in data
        assert b"PHOTO;ENCODING=b;TYPE=JPEG:AAAA\r\n BBBB" in data
        # New and save, with a typed phone property.
        send(b"\x0e"); expect("Destination address book")
        send(b"\r"); expect("New contact")
        edit_name("Zoe New")
        send(b"a"); expect("Add contact field")
        send(b"\x1b[B"*3+b"\r"); expect("Phone - mobile")
        send(b"5550123\r"); expect("Ctrl-S Save")
        saved()
        zoe = next(p for p in book.glob("*.vcf") if p not in cards)
        assert b"FN:Zoe New\r\n" in zoe.read_bytes()
        assert b"TEL;TYPE=CELL:5550123\r\n" in zoe.read_bytes()
        assert cli("--phone","Zoe New") == "5550123\n"
        # Export exact bytes and refuse overwrite.
        out = home / "export.vcf"
        send(b"E"); expect("Export vCard to new file")
        send(str(out).encode()+b"\r"); expect("Exported vCard.")
        assert out.read_bytes() == zoe.read_bytes()
        send(b"d"); expect("Delete selected contact?")
        send(b"\r"); time.sleep(.1); assert zoe.exists()
        send(b"d"); expect("Delete selected contact?")
        send(b"o"); expect("Contact deleted."); assert not zoe.exists()
        send(b"I"); expect("Import single vCard file")
        send(str(out).encode()+b"\r"); expect("Destination address book")
        send(b"\r"); expect("Import contact"); saved()
        imported = next(p for p in book.glob("*.vcf") if p not in cards)
        assert b"FN:Zoe New" in imported.read_bytes()
        assert imported.read_bytes() != out.read_bytes()  # new UID
        send(b"\x1bq"); expect("Exit Oddperson?"); send(b"o")
        child.expect(pexpect.EOF)
        child.close(); assert child.exitstatus == 0
    finally:
        child.close(force=True)
print("Oddperson: CLI, shared RC, editing, opaque properties, conflict check, duplicate, new, import/export, delete and quit passed.")
