#!/usr/bin/env python3
"""Clipboard integration across applications and an optional X11 helper."""
import os
import pathlib
import subprocess
import tempfile
import unittest
import zipfile
import xml.etree.ElementTree as ET
import pexpect

ROOT = pathlib.Path(__file__).resolve().parents[1]
TEXT = ROOT / 'oddtext/oddtext'
SHEET = ROOT / 'oddsheet/oddsheet'
CAL = ROOT / 'oddcal/oddcal'
JOB = ROOT / 'oddjob/oddjob'

class Clipboard(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.home = pathlib.Path(self.tmp.name)
        self.rc = self.home / 'rc'
        self.rc.write_text('clipboard = auto\n')
        self.env = {**os.environ, 'HOME': str(self.home), 'TERM': 'xterm',
                    'LC_ALL': 'C.UTF-8', 'ODDOFFICE_CONFIG': str(self.rc),
                    'ODDTEXT_CONFIG': str(self.rc), 'ODDSHEET_CONFIG': str(self.rc),
                    'ODDCAL_CONFIG': str(self.rc), 'ODDJOB_CONFIG': str(self.rc)}
        self.env.pop('DISPLAY', None)

    def open(self, exe, path, ready):
        ch = pexpect.spawn(str(exe), [str(path)], env=self.env,
                           encoding='utf-8', timeout=5, dimensions=(25, 100))
        self.addCleanup(ch.close, force=True)
        ch.expect(ready)
        return ch

    def test_cross_application_file(self):
        source = self.home / 'source.txt'
        source.write_text('Hello\tWorld')
        a = self.open(TEXT, source, 'Opened text document')
        a.sendcontrol('a'); a.sendcontrol('c'); a.expect('characters copied')
        path = self.home / 'sheet.ods'
        b = self.open(SHEET, path, 'Oddsheet 0.9')
        b.sendcontrol('v'); b.expect('Values pasted')
        b.sendcontrol('s'); b.expect('Saved')
        self.assertEqual(subprocess.check_output([SHEET, path, '--get', 'A1'], text=True).strip(), 'Hello')
        self.assertEqual(subprocess.check_output([SHEET, path, '--get', 'B1'], text=True).strip(), 'World')
        b.sendcontrol('c'); b.expect('Copied 1 x 1 values')
        dest = self.home / 'dest.txt'
        dest.touch()
        c = self.open(TEXT, dest, 'Opened text document')
        c.sendcontrol('v'); c.expect('Hello')
        c.sendcontrol('s'); c.expect('Saved')
        self.assertEqual(dest.read_text(), 'Hello')
        self.assertEqual((self.home / '.oddoffice-clipboard/packet').stat().st_mode & 0o777, 0o600)

    def test_literal_and_inferred_paste(self):
        self.rc.write_text('clipboard = file\n')
        sheet_rc = self.home / 'sheet-rc'
        sheet_rc.write_text('bind.paste-infer-types = F7\n')
        self.env['ODDSHEET_CONFIG'] = str(sheet_rc)
        source = self.home / 'codes.txt'
        source.write_text("00123\t1E10\t2027-01-01\t=1+2\t'123\t12345678901234567890")
        a = self.open(TEXT, source, 'Opened text document')
        a.sendcontrol('a'); a.sendcontrol('c'); a.expect('characters copied')
        path = self.home / 'codes.ods'
        b = self.open(SHEET, path, 'Oddsheet')
        b.sendcontrol('v'); b.expect('Values pasted')
        b.sendcontrol('g'); b.expect('Go to cell:')
        b.sendline('A2'); b.expect('A2')
        b.send('\x1b[18~'); b.expect('Values pasted')
        b.sendcontrol('s'); b.expect('Saved')
        with zipfile.ZipFile(path) as z:
            tree = ET.fromstring(z.read('content.xml'))
        t = '{urn:oasis:names:tc:opendocument:xmlns:table:1.0}'
        o = '{urn:oasis:names:tc:opendocument:xmlns:office:1.0}'
        rows = list(tree.iter(t+'table-row'))
        expected = ["00123", "1E10", "2027-01-01", "=1+2", "'123", "12345678901234567890"]
        for cell, value in zip(rows[0], expected):
            self.assertEqual(cell.get(o+'value-type'), 'string')
            self.assertEqual(cell.get(o+'string-value'), value)
            self.assertIsNone(cell.get(t+'formula'))
        self.assertEqual(len(rows[0]), len(expected))
        self.assertEqual([c.get(o+'value-type') for c in rows[1]],
                         ['float', 'float', 'date', 'string', 'string', 'float'])
        self.assertEqual(rows[1][3].get(o+'string-value'), '=1+2')
        self.assertIsNone(rows[1][3].get(t+'formula'))

    def test_calendar_copy_between_instances(self):
        directory = self.home / 'personal'
        directory.mkdir()
        args = [str(CAL), '--path', str(directory), '--timezone', 'UTC']
        subprocess.check_output(args + ['new', '--title', 'Clipboard appointment',
            '--start', '2027-01-04T09:00', '--end', '2027-01-04T10:00',
            '--location', 'Room 12', '--notes', 'Bring notes'], env=self.env)
        def calendar(day):
            ch = pexpect.spawn(args[0], args[1:] + ['--date', day], env=self.env,
                               encoding='utf-8', timeout=5, dimensions=(45,140))
            self.addCleanup(ch.close, force=True)
            ch.expect('Oddcal')
            return ch
        a = calendar('2027-01-04')
        a.expect('Clipboard appointment')
        a.sendcontrol('c'); a.expect('Occurrence copied')
        b = calendar('2027-01-05')
        b.sendcontrol('v'); b.expect('Event copied')
        out = subprocess.check_output(args + ['list', '--from', '2027-01-04',
                                          '--days', '3'], env=self.env, text=True)
        self.assertIn('2027-01-05T09:00', out)
        self.assertEqual(out.count('Clipboard appointment'), 2)
        dest = self.home / 'calendar.txt'
        dest.touch()
        c = self.open(TEXT, dest, 'Opened text document')
        c.sendcontrol('v'); c.expect('Clipboard appointment')
        c.sendcontrol('s'); c.expect('Saved')
        self.assertIn('Room 12', dest.read_text())

    def test_note_copy_between_instances(self):
        source = self.home / 'source'
        target = self.home / 'target'
        source.mkdir(); target.mkdir()
        content = '---\ntitle: "Task"\ntags: [work]\ncolour: "green"\n---\n- [x] Done\n- [ ] Next\n'
        (source / 'Task.md').write_text(content)
        a = self.open(JOB, source, 'Oddjob')
        a.expect('Task')
        # Select the note below the category header.
        a.send('\x1b[B')
        a.sendcontrol('c')
        packet = self.home / '.oddoffice-clipboard/packet'
        import time
        for _ in range(20):
            if packet.exists(): break
            time.sleep(.05)
        self.assertTrue(packet.exists())
        b = self.open(JOB, target, 'Oddjob')
        b.sendcontrol('v'); b.expect('Paste note filename')
        b.sendline('')
        b.expect('Task')
        for _ in range(20):
            if (target / 'Task.md').exists() and (target / 'Task.md').read_text() == content: break
            time.sleep(.05)
        self.assertEqual((target / 'Task.md').read_text(), content)
        self.assertEqual((source / 'Task.md').read_text(), content)

    def test_note_text_prompt_and_plain_paste(self):
        source = self.home / 'input.txt'
        source.write_text('Clipboard title')
        a = self.open(TEXT, source, 'Opened text document')
        a.sendcontrol('a'); a.sendcontrol('c'); a.expect('characters copied')
        target = self.home / 'notes'
        target.mkdir()
        b = self.open(JOB, target, 'Oddjob')
        b.sendcontrol('v'); b.expect('Paste note filename')
        b.sendline('')
        b.expect('Clipboard title')
        import time
        path = target / 'Clipboard title.md'
        for _ in range(20):
            if path.exists() and 'Clipboard title' in path.read_text(): break
            time.sleep(.05)
        self.assertIn('Clipboard title', path.read_text())
        b.sendcontrol('n'); b.expect('New note title')
        b.sendcontrol('v'); b.expect('Clipboard title')
        b.send('\x1b')

    def test_mock_x11_external_replacement(self):
        helper = self.home / 'xclip'
        helper.write_text('#!/bin/sh\ncase "$*" in\n *-in) cat > "$HOME/x-selection";;\n *-out) cat "$HOME/x-selection";;\n *) exit 1;;\nesac\n')
        helper.chmod(0o700)
        self.env['PATH'] = str(self.home) + os.pathsep + self.env['PATH']
        self.env['DISPLAY'] = ':test'
        path = self.home / 'source.txt'
        path.write_text('Original')
        a = self.open(TEXT, path, 'Opened text document')
        a.sendcontrol('a'); a.sendcontrol('c'); a.expect('characters copied')
        selection = self.home / 'x-selection'
        self.assertEqual(selection.read_text(), 'Original')
        selection.write_text('External')
        a.sendcontrol('v'); a.expect('External')
        a.sendcontrol('s'); a.expect('Saved')
        self.assertEqual(path.read_text(), 'OriginalExternal')
        selection.unlink()
        a.sendcontrol('v'); a.expect('X11 clipboard unavailable or empty')
        a.sendcontrol('s'); a.expect('Saved|No changes')
        self.assertEqual(path.read_text(), 'OriginalExternal')

if __name__ == '__main__':
    unittest.main(verbosity=2)
