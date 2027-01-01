#!/usr/bin/env python3
"""Byte-for-byte grid comparison and scroll profile with and without caches."""
import os
import pathlib
import statistics
import subprocess
import tempfile
import pexpect
from test_cursor_redraw import EXE, frame


def records(path):
    return [(line.split()[0], dict(x.split('=') for x in line.split()[1:]))
            for line in path.read_text().splitlines()]


def main():
    with tempfile.TemporaryDirectory() as tmp:
        root = pathlib.Path(tmp)
        book = root / 'scroll.ods'
        args = []
        for r in range(1, 61):
            args += ['--set', 'A%d' % r, 'Row %d' % r,
                     '--set', 'B%d' % r, str(r * 123.45),
                     '--set', 'C%d' % r, '=B%d*2' % r,
                     '--set', 'D%d' % r, '2026-12-31']
        args += ['--format', 'B1:C60', 'currency=2',
                 '--set', 'A10', 'Long wrapped row with several words',
                 '--format', 'A10', 'wrap', '--row-height', 'A10', '3',
                 '--merge', 'E11:F13', '--set', 'E11', 'Merged',
                 '--set', 'A22', 'An overflowing string with Unicode café',
                 '--set', 'H15', 'Right-hand column', '--save']
        subprocess.run([str(EXE), str(book), *args], check=True, capture_output=True)
        (root / 'rc').write_text('autosave = 0\nborders = vt100\n')
        children = []
        try:
            for mode in ('0', '1'):
                home = root / ('home' + mode)
                home.mkdir()
                env = {**os.environ, 'HOME': str(home), 'TERM': 'xterm', 'LC_ALL': 'C.UTF-8',
                       'ODDSHEET_CONFIG': str(root / 'rc'), 'ODDSHEET_FULL_REDRAW': '0',
                       'ODDSHEET_NOCACHE': '0', 'ODDSHEET_NOROWCACHE': mode,
                       'ODDSHEET_NOCOALESCE': '0', 'ODDSHEET_PROFILE': str(root / ('log' + mode))}
                children.append(pexpect.spawn(str(EXE), [str(book)], env=env,
                                             encoding=None, timeout=10, dimensions=(20, 100)))
            screens = [frame(child) for child in children]
            assert screens[0] == screens[1]
            # Scroll in both directions across wrapped and vertically merged
            # rows, then horizontally, then force refresh and resize.
            keys = ([b'\x1b[B']*30 + [b'\x1b[A']*17 + [b'\x1b[C']*9 +
                    [b'\x1b[D']*9 + [b'\x0c'])
            for key in keys:
                for child in children:
                    child.send(key)
                for screen, child in zip(screens, children):
                    screen.update(frame(child))
                assert screens[0] == screens[1], ('different frame', key)
            for child in children:
                child.setwinsize(22, 90)
            screens = [frame(child) for child in children]
            assert screens[0] == screens[1], 'resize differs'
            # A burst must not eat the subsequent non-navigation key.
            for child in children:
                child.send(b'\x1b[B'*20 + b'\x0c')
            for child in children:
                child.expect_exact(b'A34')
                child.expect_exact(b'Style: ')
                child.send(b'\x1bq')
                child.expect(pexpect.EOF)
            for mode in ('0', '1'):
                log = records(root / ('log' + mode))
                redraws = [x for name, x in log if name == 'redraw']
                reuse = [int(x['reused']) for name, x in log if name == 'row_cache']
                hits = [int(x['value_hits']) for name, x in log if name == 'row_cache']
                print('no row cache=' + mode, 'full redraws', len(redraws),
                      'median CPU ms', statistics.median(float(x['cpu_ms']) for x in redraws),
                      'median cell lookups', statistics.median(int(x['cell']) for x in redraws),
                      'lines reused', sum(reuse), 'value cache hits', sum(hits))
                assert (sum(reuse) > 0 and sum(hits) > 0) if mode == '0' else (sum(reuse) == 0 and sum(hits) == 0)
            print('Compared', len(keys), 'navigation/refresh frames, resize and key burst')
        finally:
            for child in children:
                child.close(force=True)


if __name__ == '__main__':
    main()
