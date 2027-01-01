#!/usr/bin/env python3
"""Compare terminal output with all three new optimisations disabled."""
import os
import pathlib
import statistics
import subprocess
import tempfile

import pexpect
from test_cursor_redraw import EXE, frame


def main():
    with tempfile.TemporaryDirectory() as tmp:
        root = pathlib.Path(tmp)
        book = root / 'terminal.ods'
        args = []
        for row in range(1, 65):
            args.extend(['--set', 'A%d' % row, 'Row %d' % row,
                         '--set', 'B%d' % row, str(row*123.45),
                         '--set', 'C%d' % row, '=B%d*2' % row,
                         '--set', 'D%d' % row, '2026-12-31'])
        args += ['--format', 'B1:C64', 'currency=2',
                 '--set', 'A1', 'ASCII overflow across neighbouring empty cells',
                 '--set', 'E2', 'abcdefghijklmn\u0301',  # combining mark at clip boundary
                 '--set', 'E3', 'café 日本語', '--set', 'E4', 'a\tb',
                 '--set', 'E5', 'wide 界 characters and words', '--format', 'E5', 'wrap',
                 '--set', 'E6', 'a\nb', '--format', 'E6', 'border',
                 '--set', 'E7', 'centered', '--format', 'E7', 'center',
                 '--set', 'E8', 'right', '--format', 'E8', 'right',
                 '--set', 'L22', 'far right', '--save']
        subprocess.run([str(EXE), str(book), *args], check=True, capture_output=True)
        (root / 'rc').write_text('autosave = 0\nborders = unicode\n')
        children = []
        logs = []
        try:
            for mode in ('0', '1'):
                home = root / ('home' + mode)
                home.mkdir()
                log = root / ('log' + mode)
                logs.append(log)
                env = {**os.environ, 'HOME': str(home), 'TERM': 'xterm', 'LC_ALL': 'C.UTF-8',
                       'ODDSHEET_CONFIG': str(root / 'rc'), 'ODDSHEET_FULL_REDRAW': '0',
                       'ODDSHEET_NOCACHE': '0', 'ODDSHEET_NOROWCACHE': '0',
                       'ODDSHEET_NOCOALESCE': '1', 'ODDSHEET_NOTERMOPT': mode,
                       'ODDSHEET_PROFILE': str(log)}
                children.append(pexpect.spawn(str(EXE), [str(book)], env=env,
                                             encoding=None, timeout=10, dimensions=(20, 100)))
            screens = [frame(child) for child in children]
            assert screens[0] == screens[1], 'initial frames differ'
            retained = changed_columns = 0
            keys = [b'\x1b[C']*10 + [b'\x1b[D']*10 + [b'\x1b[B']*25 + [b'\x1b[A']*5 + [b'\x0c']
            for step, key in enumerate(keys):
                for child in children:
                    child.send(key)
                updates = [frame(child) for child in children]
                if key == b'\x0c':
                    assert {1, 2, 4}.issubset(updates[0]), 'refresh must restore chrome'
                elif 1 not in updates[0]:
                    retained += 1
                    if 4 in updates[0]:
                        changed_columns += 1
                for screen, update in zip(screens, updates):
                    screen.update(update)
                if screens[0] != screens[1]:
                    for row in set(screens[0]) | set(screens[1]):
                        if screens[0].get(row) != screens[1].get(row):
                            print('DIFF', step, key, row, repr(screens[0].get(row)), repr(screens[1].get(row)), flush=True)
                    raise AssertionError(('frame mismatch', step, key))
            assert retained > 0 and changed_columns > 0
            for child in children:
                child.setwinsize(22, 90)
            screens = [frame(child) for child in children]
            assert screens[0] == screens[1], 'resize differs'
            assert {1, 2, 4}.issubset(screens[0])
            # A prompt must be flushed before blocking for input.
            for child in children:
                child.sendcontrol('g')
                child.expect_exact(b'Go to cell:')
                child.send(b'A1\r')
            screens = [frame(child) for child in children]
            assert screens[0] == screens[1], 'prompt return differs'
            for child in children:
                child.send(b'\x1bq')
                child.expect(pexpect.EOF)
            for mode, log in zip(('0', '1'), logs):
                records = [(l.split()[0], dict(x.split('=') for x in l.split()[1:]))
                           for l in log.read_text().splitlines()]
                for name in ('redraw_header', 'redraw_grid', 'redraw_cursor', 'redraw'):
                    values = [float(r['cpu_ms']) for phase, r in records if phase == name]
                    print('no termopt='+mode, name, len(values), 'median cpu_ms', statistics.median(values))
            print('Matched', len(keys), 'navigation/refresh frames plus resize and prompt;',
                  retained, 'retained headers,', changed_columns, 'column heading updates')
        finally:
            for child in children:
                child.close(force=True)


if __name__ == '__main__':
    main()
