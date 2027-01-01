#!/usr/bin/env python3
"""Clipboard integration across applications and an optional X11 helper."""
import os
import pathlib
import subprocess
import tempfile
import unittest
import pexpect

ROOT = pathlib.Path(__file__).resolve().parents[1]
TEXT = ROOT / 'oddtext/oddtext'
SHEET = ROOT / 'oddsheet/oddsheet'

class Clipboard(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.home = pathlib.Path(self.tmp.name)
        self.rc = self.home / 'rc'
        self.rc.write_text('clipboard = auto\n')
        self.env = {**os.environ, 'HOME': str(self.home), 'TERM': 'xterm',
                    'LC_ALL': 'C.UTF-8', 'ODDOFFICE_CONFIG': str(self.rc),
                    'ODDTEXT_CONFIG': str(self.rc), 'ODDSHEET_CONFIG': str(self.rc)}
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
