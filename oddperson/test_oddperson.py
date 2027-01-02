"""CLI and real-terminal regression tests, with disposable address books."""
import os
import re
import locale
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

# Google commonly emits organisation-only contacts with FN: and N:;;;;.
# Test fallback names, escaped separators, live filter and structured editing.
with tempfile.TemporaryDirectory() as tmp:
    root = pathlib.Path(tmp)
    company = root / "company.vcf"
    raw = (b"BEGIN:VCARD\r\nVERSION:3.0\r\nUID:company\r\n"
           b"N:;;;;\r\nFN:\r\nORG:Example Bank;Retail\r\n"
           b"ADR;TYPE=WORK:;;12 Main\\; Unit 2;Reading;Berks;RG1;UK\r\n"
           b"TEL;TYPE=WORK:5550100\r\nEND:VCARD\r\n")
    company.write_bytes(raw)
    (root / "name.vcf").write_bytes(
        b"BEGIN:VCARD\r\nVERSION:3.0\r\nUID:person\r\n"
        b"N:Doe;Jane;;Dr.;Jr.\r\nFN:\r\nEND:VCARD\r\n")
    (root / "email.vcf").write_bytes(
        b"BEGIN:VCARD\r\nVERSION:3.0\r\nUID:email\r\nN:;;;;\r\nFN:\r\n"
        b"EMAIL:unknown@example.test\r\nEND:VCARD\r\n")
    env = dict(os.environ, HOME=tmp, TERM="xterm", LC_ALL="C")
    env.pop("ODDPERSON_CONFIG", None)
    env.pop("ODDOFFICE_CONFIG", None)
    (root / ".oddpersonrc").write_text("borders = ascii\nmouse = on\n")
    def cli(query):
        return subprocess.check_output([EXE, "--path", tmp, "--search", query], env=env, text=True)
    assert cli("Bank") == "Example Bank / Retail\tPersonal\n"
    assert cli("Jane Doe") == "Dr. Jane Doe Jr.\tPersonal\n"
    assert cli("unknown@example") == "unknown@example.test\tPersonal\n"
    assert cli("12 Main; Unit 2") == "Example Bank / Retail\tPersonal\n"
    child = pexpect.spawn(EXE, [tmp], env=env, dimensions=(25, 80), timeout=5)
    try:
        child.expect_exact(b"Filter:")
        child.send(b"\x06Bank")
        child.expect_exact(b"All contacts (1/3)")
        child.expect_exact(b"Example Bank / Retail")
        child.expect_exact(b"12 Main; Unit 2")
        child.expect_exact(b"Filter ON:")
        child.expect_exact(b"Bank")
        child.send(b"\r")
        child.expect_exact(b"Ctrl-G Clear")
        child.expect_exact(b"Filter ON:")
        # Contact dialog fits inside the 80-column viewport.
        child.send(b"\r")
        child.expect_exact(b"Edit contact")
        child.expect_exact(b"Structured name:")
        child.expect_exact(b"Organisation: Example Bank / Retail")
        child.expect_exact(b"Address (Work): 12 Main; Unit 2")
        child.expect_exact(b"Ctrl-S Save")
        # Edit the street component rather than the semicolon syntax.
        child.send(b"\x1b[B"*3+b"\r")
        child.expect_exact(b"Edit Address")
        child.expect_exact(b"PO box:")
        child.expect_exact(b"Extended address:")
        child.expect_exact(b"Street: 12 Main; Unit 2")
        child.send(b"\x1b[B"*2+b"\r")
        child.expect_exact(b"Street")
        child.send(b"\x15" + b"34 Main; Suite 5, West" + b"\r")
        child.expect_exact(b"Street: 34 Main; Suite 5, West")
        child.send(b"\x1b[F\x1b[A\r")
        child.expect_exact(b"Ctrl-S Save")
        child.send(b"\x13")
        child.expect_exact(b"Contact saved.")
        assert company.read_bytes() == raw.replace(b"12 Main\\; Unit 2", b"34 Main\\; Suite 5\\, West")
        # Clear outside the focused bar via the global shortcut.
        child.send(b"\x07")
        child.expect_exact(b"All contacts (3/3)")
        child.expect_exact(b"Filter:")
        # Mouse click on filter, then clear button (rightmost 10 columns).
        child.send(b"\x1b[<0;16;3M" + b"Jane")
        child.expect_exact(b"All contacts (1/3)")
        child.expect_exact(b"Filter ON:")
        child.send(b"\x1b[<0;76;3M")
        child.expect_exact(b"All contacts (3/3)")
        child.expect_exact(b"Filter:")
        child.send(b"\r")
        child.expect_exact(b"Ctrl-G Clear")
        child.send(b"\x1bq")
        child.expect_exact(b"Exit Oddperson?")
        child.send(b"o")
        child.expect(pexpect.EOF)
    finally:
        child.close(force=True)
print("Oddperson: company-only and structured names, display formatting, structured address edit, live text filter and mouse clearing passed.")

# Mouse menu uses the suite's state pip in both UTF-8 and ASCII terminals.
for loc, pip in (("C", b"*"), ("C.UTF-8", "•".encode())):
    try:
        locale.setlocale(locale.LC_CTYPE, loc)
    except locale.Error:
        continue
    with tempfile.TemporaryDirectory() as tmp:
        root = pathlib.Path(tmp)
        (root / ".oddpersonrc").write_text("mouse = on\nborders = ascii\n")
        env = dict(os.environ, HOME=tmp, TERM="xterm", LC_ALL=loc)
        env.pop("ODDPERSON_CONFIG", None)
        env.pop("ODDOFFICE_CONFIG", None)
        child = pexpect.spawn(EXE, [tmp], env=env, dimensions=(25, 80), timeout=5)
        try:
            child.expect_exact(b"Oddperson 0.1pl7")
            child.send(b"\x1bo")
            # Mouse is row 6, marker x=23, label x=25.
            child.expect(rb"\x1b\[6;23H\x1b\[[0-9;]+m"+re.escape(pip)+rb" ")
            child.expect_exact(b"Mouse support")
            child.send(b"m")
            child.send(b"\x1bo")
            child.expect(rb"\x1b\[6;23H\x1b\[[0-9;]+m  ")
            child.expect_exact(b"Mouse support")
            child.send(b"\x1b")
            child.expect_exact(b"Filter:")
            child.send(b"\x1bq")
            child.expect_exact(b"Exit Oddperson?")
            child.send(b"o")
            child.expect(pexpect.EOF)
            assert "mouse = off" in (root / ".oddpersonrc").read_text()
        finally:
            child.close(force=True)
print("Oddperson: mouse toggle Unicode and ASCII pip state passed.")

# A stationary popup must emit only the old/new selection rows, not
# re-paint every border, the contact list, and the whole background.
with tempfile.TemporaryDirectory() as tmp:
    root = pathlib.Path(tmp)
    (root / "ada.vcf").write_bytes(CARD)
    (root / ".oddpersonrc").write_text("theme = classic\nborders = ascii\nmouse = off\n")
    env = dict(os.environ, HOME=tmp, TERM="xterm", LC_ALL="C")
    env.pop("ODDPERSON_CONFIG", None)
    env.pop("ODDOFFICE_CONFIG", None)
    child = pexpect.spawn(EXE, [tmp], env=env, dimensions=(25, 80), timeout=5)
    def drain():
        chunks = []
        while True:
            try:
                chunks.append(child.read_nonblocking(65536, timeout=.15))
            except pexpect.TIMEOUT:
                return b"".join(chunks)
    try:
        child.expect_exact(b"Oddperson 0.1pl7")
        child.expect_exact(b"Filter:")
        drain()
        child.send(b"\r")
        child.expect_exact(b"Ctrl-S Save")
        drain()
        child.send(b"\x1b[B")
        delta = drain()
        assert b"\x1b[0;30;43m> " in delta, delta
        assert b"Structured name: Ada Example" in delta, delta
        assert b"Oddperson" not in delta and len(delta)<300, len(delta)
        child.send(b"a")
        child.expect_exact(b"Enter Select   Esc Cancel")
        drain()
        child.send(b"\x1b[B")
        delta2 = drain()
        assert b"Structured name" in delta2 and b"\x1b[0;30;43m> " in delta2, delta2
        assert b"Oddperson" not in delta2 and len(delta2)<300, len(delta2)
        # Scroll past the bottom of the chooser: no frame/background clear.
        child.send(b"\x1b[B"*15)
        drain()
        child.send(b"\x1b[B")
        scroll = drain()
        assert b"Oddperson" not in scroll and b"Add contact field" not in scroll
        assert b"\x1b[2J" not in scroll
        child.send(b"\x1b")
        child.expect_exact(b"Ctrl-S Save")
        child.send(b"\x1b")
        child.expect_exact(b"Filter:")
        child.send(b"\x1bq")
        child.expect_exact(b"Exit Oddperson?")
        child.send(b"o")
        child.expect(pexpect.EOF)
        print(f"Oddperson: targeted dialog repaint passed (editor {len(delta)} bytes, chooser {len(delta2)} bytes per cursor move).")
    finally:
        child.close(force=True)

# The Help menu has the same three entries as the other Oddoffice apps.
# Its key bindings must reflect actual configured shortcuts, not a static list.
with tempfile.TemporaryDirectory() as tmp:
    root = pathlib.Path(tmp)
    (root / "ada.vcf").write_bytes(CARD)
    (root / ".oddpersonrc").write_text(
        "theme = classic\nborders = ascii\nmouse = off\nbind.find = F8\n"
        "bind.keybindings = Alt-K\n"
    )
    env = dict(os.environ, HOME=tmp, TERM="xterm", LC_ALL="C")
    env.pop("ODDPERSON_CONFIG", None)
    env.pop("ODDOFFICE_CONFIG", None)
    child = pexpect.spawn(EXE, [tmp], env=env, dimensions=(25, 80), timeout=5)
    try:
        child.expect_exact(b"Filter:")
        child.send(b"\x1bh")
        child.expect_exact(b"Using Oddperson")
        child.expect_exact(b"Key bindings...")
        child.expect_exact(b"Alt-K")
        child.expect_exact(b"About Oddperson")
        child.send(b"a")
        child.expect(rb"\x1b\[1;2H\x1b\[[0-9;]+mAbout Oddperson")
        child.expect_exact(b"Oddperson 0.1pl7")
        child.expect_exact(b"Won't be big and professional like GNU")
        child.expect_exact(b"Bobbi + GPT6.2")
        child.expect_exact(b"Local-first vCard address book")
        child.expect_exact(b"Esc or Enter return")
        child.send(b"\r")
        child.expect_exact(b"Filter:")
        child.send(b"\x1bhk")
        child.expect_exact(b"Current key bindings")
        child.expect(rb"Find +F8")
        child.expect(rb"Keybindings +Alt-K")
        child.send(b"\x1b[F")
        child.expect_exact(b"Details down")
        child.send(b"\r")
        child.expect_exact(b"Filter:")
        child.send(b"\x1bk")
        child.expect_exact(b"Current key bindings")
        child.send(b"\r")
        child.expect_exact(b"Filter:")
        child.send(b"\x1bOP")
        child.expect_exact(b"Using Oddperson")
        child.expect_exact(b"Getting around")
        child.setwinsize(20,42)
        child.send(b"\x1b[F")
        child.expect_exact(b"Command line")
        child.expect_exact(b"Arrows/PgUp/PgDn")
        child.setwinsize(25,80)
        child.send(b"\x1b[H")
        child.expect_exact(b"Getting around")
        child.send(b"\r")
        child.expect_exact(b"Filter:")
        child.send(b"\x1bq")
        child.expect_exact(b"Exit Oddperson?")
        child.send(b"o")
        child.expect(pexpect.EOF)
    finally:
        child.close(force=True)
print("Oddperson: suite Help menu, About page, effective key bindings, help navigation and narrow-terminal wrapping passed.")

# Preview groups are spaced, even if Google's property order is arbitrary.
with tempfile.TemporaryDirectory() as tmp:
    root = pathlib.Path(tmp)
    card = root / "grouped.vcf"
    raw = (b"BEGIN:VCARD\r\nVERSION:3.0\r\nUID:grouped\r\n"
           b"EMAIL;TYPE=WORK:work@example.test\r\n"
           b"FN:Example Person\r\nN:Person;Example;;;\r\n"
           b"TEL;TYPE=HOME:5550101\r\nORG:Example Co\r\n"
           b"EMAIL;TYPE=HOME:home@example.test\r\n"
           b"ADR;TYPE=HOME:;;1 Main Street;Toronto;ON;;CA\r\n"
           b"ADR;TYPE=WORK:;;2 Side Street;Toronto;ON;;CA\r\n"
           b"BDAY:1990-01-01\r\nTEL;TYPE=CELL:5550102\r\n"
           b"X-IMAGETYPE:JPEG\r\nX-IMAGEHASH:1234\r\nEND:VCARD\r\n")
    card.write_bytes(raw)
    (root / ".oddpersonrc").write_text("borders = ascii\nmouse = off\n")
    env = dict(os.environ, HOME=tmp, TERM="xterm", LC_ALL="C")
    env.pop("ODDPERSON_CONFIG", None)
    env.pop("ODDOFFICE_CONFIG", None)
    child = pexpect.spawn(EXE, [tmp], env=env, dimensions=(40,100), timeout=5)
    try:
        child.expect_exact(b"Filter:")
        output = child.before
        painted = {}
        for match in re.finditer(rb"\x1b\[(\d+);(\d+)H\x1b\[[0-9;]+m([^\x1b]*)",output):
            row,col,text = match.groups()
            if int(col) in (43,45):
                painted[int(row)] = text.strip()
        def row(text):
            return next(k for k,v in painted.items() if v.startswith(text))
        assert row(b"Birthday:") == row(b"Name:") + 1
        assert row(b"Organisation:") == row(b"Birthday:") + 2
        assert row(b"Address (Home):") == row(b"Organisation:") + 2
        assert row(b"1 Main Street") == row(b"Address (Home):") + 1
        assert row(b"Address (Work):") == row(b"CA") + 2
        assert row(b"Phone (Mobile):") == row(b"Phone (Home):") + 1
        assert row(b"Email (Work):") == row(b"Phone (Mobile):") + 2
        assert row(b"Email (Home):") == row(b"Email (Work):") + 1
        assert row(b"X-IMAGETYPE:") == row(b"Email (Home):") + 2
        assert row(b"X-IMAGEHASH:") == row(b"X-IMAGETYPE:") + 1
        assert card.read_bytes() == raw
        child.send(b"\x1bq")
        child.expect_exact(b"Exit Oddperson?")
        child.send(b"o")
        child.expect(pexpect.EOF)
    finally:
        child.close(force=True)
print("Oddperson: grouped preview spacing, intact address/phone/email rows and unchanged vCard data passed.")

# Regenerate FN explicitly, preserving the individual name components.
with tempfile.TemporaryDirectory() as tmp:
    root = pathlib.Path(tmp)
    path = root / "contact.vcf"
    raw = CARD.replace(b"FN:Ada Example", b"FN:  Ada  Example ")
    path.write_bytes(raw)
    env = dict(os.environ, HOME=tmp, TERM="xterm", LC_ALL="C")
    env.pop("ODDPERSON_CONFIG", None)
    env.pop("ODDOFFICE_CONFIG", None)
    child = pexpect.spawn(EXE, [tmp], env=env, dimensions=(25,80), timeout=5)
    try:
        child.expect_exact(b"Filter:")
        child.send(b"\r")
        child.expect_exact(b"Ctrl-S Save")
        child.send(b"r")
        child.expect_exact(b"Regenerate display name?")
        child.expect_exact(b"  Ada  Example ")
        child.expect_exact(b"Ada Example")
        child.send(b"o")
        child.expect_exact(b"Ctrl-S Save")
        assert path.read_bytes() == raw
        child.send(b"\x13")
        child.expect_exact(b"Contact saved.")
        assert path.read_bytes() == CARD
        child.send(b"\x1bq")
        child.expect_exact(b"Exit Oddperson?")
        child.send(b"o")
        child.expect(pexpect.EOF)
    finally:
        child.close(force=True)
print("Oddperson: regenerated display name and preserved structured name passed.")
