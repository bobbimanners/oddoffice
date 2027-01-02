#!/usr/bin/env python3
"""Cross-process formatted rectangular clipboard exchange."""
import os
import pathlib
import subprocess
import tempfile
import zipfile
import xml.etree.ElementTree as ET
import pexpect

root = pathlib.Path(__file__).resolve().parents[1]
sheet = root / "oddsheet" / "oddsheet"
word = root / "oddtext" / "oddtext"
OFF = "urn:oasis:names:tc:opendocument:xmlns:office:1.0"
TAB = "urn:oasis:names:tc:opendocument:xmlns:table:1.0"
TXT = "urn:oasis:names:tc:opendocument:xmlns:text:1.0"
STY = "urn:oasis:names:tc:opendocument:xmlns:style:1.0"
FO = "urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0"
NS = {"o": OFF, "t": TAB, "x": TXT, "s": STY, "f": FO}


def package(path, kind, body, automatic=""):
    content = (f'<o:document-content xmlns:o="{OFF}" xmlns:t="{TAB}" xmlns:x="{TXT}" '
               f'xmlns:s="{STY}" xmlns:f="{FO}" o:version="1.2">'
               f'<o:automatic-styles>{automatic}</o:automatic-styles>'
               f'<o:body>{body}</o:body></o:document-content>')
    with zipfile.ZipFile(path, "w") as z:
        z.writestr("mimetype", "application/vnd.oasis.opendocument." + kind)
        z.writestr("content.xml", content)
        z.writestr("styles.xml", f'<o:document-styles xmlns:o="{OFF}"><o:styles/></o:document-styles>')
        z.writestr("META-INF/manifest.xml", "<manifest/>")


def xml(path):
    with zipfile.ZipFile(path) as z:
        return ET.fromstring(z.read("content.xml"))


with tempfile.TemporaryDirectory() as tmp:
    home = pathlib.Path(tmp)
    source, dest, back = home / "source.ods", home / "dest.odt", home / "back.ods"
    rc = home / ".oddofficerc"
    rc.write_text("clipboard = file\n")
    (home / ".oddsheetrc").write_text("bind.copy-formatted = Alt-U\n")
    env = dict(os.environ, HOME=tmp, TERM="xterm", LC_ALL="C.UTF-8",
               ODDOFFICE_CONFIG=str(rc), ODDSHEET_CONFIG=str(home / ".oddsheetrc"),
               ODDTEXT_CONFIG=str(home / ".oddtextrc"))
    package(source, "spreadsheet",
            '<o:spreadsheet><t:table t:name="Sheet1">'
            '<t:table-row><t:table-cell t:style-name="Fancy" o:value-type="string"><x:p>Résumé</x:p></t:table-cell>'
            '<t:table-cell o:value-type="float" o:value="42"><x:p>42</x:p></t:table-cell></t:table-row>'
            '<t:table-row><t:table-cell o:value-type="string"><x:p>Line<x:line-break/>Two</x:p></t:table-cell>'
            '<t:table-cell/></t:table-row></t:table></o:spreadsheet>',
            '<s:style s:name="Fancy" s:family="table-cell"><s:table-cell-properties f:background-color="#ffeeaa"/>'
            '<s:paragraph-properties f:text-align="center"/><s:text-properties f:font-weight="bold" f:color="#112233"/></s:style>')
    package(dest, "text", "<o:text><x:p>Before</x:p></o:text>")
    package(back, "spreadsheet", '<o:spreadsheet><t:table t:name="Sheet1"><t:table-row><t:table-cell/></t:table-row></t:table></o:spreadsheet>')

    def spawn(exe, path):
        return pexpect.spawn(str(exe), [str(path)], env=env, encoding="utf-8",
                             dimensions=(35, 120), timeout=8)

    ch = spawn(sheet, source)
    try:
        ch.expect("Résumé")
        ch.send("\x0b\x1b[C\x1b[B\x1bu")
        ch.expect("Copied 2 x 2 formatted cells")
        ch.send("\x1bq")
        ch.expect(pexpect.EOF)
    finally:
        ch.close(force=True)

    ch = spawn(word, dest)
    try:
        ch.expect("Opened ODT")
        ch.send("\x16")
        ch.expect("Structure updated")
        ch.send("\x1a")
        ch.expect("Undo")
        ch.send("\x19")
        ch.expect("Redo")
        ch.send("\x13")
        ch.expect("Saved ")
        ch.send("\x1ba")
        ch.expect("table")
        ch.send("o")
        ch.expect("Copied 2 x 2 table")
        ch.send("\x1bq")
        ch.expect(pexpect.EOF)
    finally:
        ch.close(force=True)

    tree = xml(dest)
    table = tree.find(".//t:table", NS)
    assert table is not None
    rows = table.findall("t:table-row", NS)
    assert len(rows) == 2 and all(len(r.findall("t:table-cell", NS)) == 2 for r in rows)
    assert rows[0][0].find("x:p", NS).text == "Résumé"
    assert rows[0][1].find("x:p", NS).text == "42"
    assert rows[1][0].find("x:p/x:line-break", NS) is not None
    assert tree.find('.//s:table-cell-properties', NS).get(f"{{{FO}}}background-color") == "#ffeeaa"
    assert tree.find('.//s:text-properties', NS).get(f"{{{FO}}}font-weight") == "bold"

    ch = spawn(sheet, back)
    try:
        ch.expect("Oddsheet")
        ch.send("\x16")
        ch.expect("Formatted cells pasted")
        ch.send("\x13")
        ch.expect("Saved")
        ch.send("\x1bq")
        ch.expect(pexpect.EOF)
    finally:
        ch.close(force=True)
    tree = xml(back)
    assert "Résumé" in "".join(tree.itertext())
    returned = tree.findall(".//t:table-row/t:table-cell", NS)
    assert returned[1].get(f"{{{OFF}}}value-type") == "string"
    assert returned[1].get(f"{{{OFF}}}string-value") == "42"
    assert tree.find('.//s:table-cell-properties', NS).get(f"{{{FO}}}background-color") == "#ffeeaa"
    assert tree.find('.//s:text-properties', NS).get(f"{{{FO}}}font-weight") == "bold"
print("Formatted sheet/document table exchange passed in both directions.")
