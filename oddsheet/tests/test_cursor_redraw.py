#!/usr/bin/env python3
"""Compare the incremental grid with the reference full repaint over a PTY."""
import os
import pathlib
import re
import statistics
import subprocess
import tempfile
import pexpect

EXE = pathlib.Path(__file__).resolve().parents[1] / 'oddsheet'
ROW = re.compile(rb'\x1b\[(\d+);1H')


def frame(child):
    child.expect_exact(b'Style: ')
    # expect_exact may already have read the rest of the status line.
    # Capture it before reading the PTY directly, and reset both expect buffers.
    data = child.before + child.after + child.buffer
    child.buffer = b''
    child._before = child.buffer_type()
    while True:
        try:
            data += child.read_nonblocking(65536, timeout=.08)
        except pexpect.TIMEOUT:
            break
    matches = list(ROW.finditer(data))
    return {int(m.group(1)): data[m.start():matches[i+1].start() if i+1 < len(matches) else len(data)]
            for i, m in enumerate(matches)}


def main():
    with tempfile.TemporaryDirectory() as tmp:
        root = pathlib.Path(tmp)
        book = root / 'test.ods'
        args = ['--set', 'A1', 'Long overflowing string for selection testing',
                '--set', 'A2', 'Wrapped text over several lines', '--format', 'A2', 'wrap',
                '--set', 'B3', 'Merged title', '--merge', 'B3:C4',
                '--set', 'D2', '123.45', '--set', 'D3', '=D2*2',
                '--set', 'B10', 'Far row', '--set', 'H12', 'Far column', '--save']
        subprocess.run([str(EXE), str(book), *args], check=True, capture_output=True)
        children = []
        try:
            for mode in ('0', '1'):
                home = root / ('home' + mode)
                home.mkdir()
                env = {**os.environ, 'HOME': str(home), 'TERM': 'xterm', 'LC_ALL': 'C.UTF-8',
                       'ODDSHEET_CONFIG': str(root / 'rc'), 'ODDSHEET_FULL_REDRAW': mode,
                       'ODDSHEET_NOCACHE': '0', 'ODDSHEET_PROFILE': str(root / ('log' + mode))}
                (root / 'rc').write_text('autosave = 0\nborders = ascii\n')
                children.append(pexpect.spawn(str(EXE), [str(book)], env=env,
                                             encoding=None, timeout=10, dimensions=(18, 80)))
            screen = frame(children[0]); reference = frame(children[1])
            assert screen == reference, 'initial full redraw differs'
            keys = [b'\x1b[C', b'\x1b[D', b'\x1b[B', b'\x1b[C', b'\x1b[B', b'\x1b[B',
                    b'\x1b[A', b'\x1b[D'] + [b'\x1b[B']*14 + [b'\x1b[C']*9 + [b'\x1b[A', b'\x0c']
            partial = 0
            for key in keys:
                for child in children:
                    child.send(key)
                update = frame(children[0]); reference = frame(children[1])
                if len(update) < len(reference):
                    partial += 1
                screen.update(update)
                # Grid lines are independently positioned and cleared by the renderer.
                for row in range(3, 19):
                    assert screen.get(row) == reference.get(row), (key, row, screen.get(row), reference.get(row))
            assert partial > 0, 'no partial updates observed'
            for child in children:
                child.send(b'\x1bq'); child.expect(pexpect.EOF)
            for mode in ('0', '1'):
                records = [line.split() for line in (root / ('log' + mode)).read_text().splitlines()]
                for name in ('redraw_cursor', 'redraw'):
                    selected = [dict(x.split('=') for x in r[1:]) for r in records if r[0] == name]
                    if selected:
                        print(mode, name, len(selected), 'median CPU ms', statistics.median(float(x['cpu_ms']) for x in selected),
                              'median cell lookups', statistics.median(int(x['cell']) for x in selected))
            print('Compared', len(keys), 'navigation/refresh frames;', partial, 'partial updates')
        finally:
            for child in children:
                child.close(force=True)


if __name__ == '__main__':
    main()
