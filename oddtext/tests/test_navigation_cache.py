#!/usr/bin/env python3
"""Compare incremental navigation against the original renderer over a PTY."""
import os
import pathlib
import re
import tempfile

import pexpect

HERE = pathlib.Path(__file__).resolve().parents[1]
EXE = str(HERE / 'oddtext')
MANUAL = HERE / 'Oddtext-0.9.9pl4-User-Manual.odt'
CURSOR = re.compile(rb'\x1b\[(\d+);(\d+)H\x1b\[\?25h')
ROW = re.compile(rb'\x1b\[(\d+);1H')
UP, DOWN, LEFT, RIGHT = b'\x1b[A', b'\x1b[B', b'\x1b[D', b'\x1b[C'
HOME, END = b'\x1b[1;5H', b'\x1b[1;5F'
PGUP, PGDOWN = b'\x1b[5~', b'\x1b[6~'


def frame(child):
    child.expect(CURSOR)
    cursor = child.match.groups()
    # Upward scrolling can emit rows in reverse order. They are independently
    # positioned, cleared and colour-reset, so compare the row bytes by row.
    data = child.before.rsplit(b'\x1b[?25l', 1)[-1]
    matches = list(ROW.finditer(data))
    rows = {int(m.group(1)): data[m.start():matches[i+1].start()
            if i+1 < len(matches) else len(data)] for i, m in enumerate(matches)}
    return cursor, rows


def compare(book, root, locale, keys):
    children = []
    try:
        for mode in ('0', '1'):
            home = root / ('home' + mode)
            home.mkdir(exist_ok=True)
            env = {**os.environ, 'TERM': 'xterm', 'LC_ALL': locale, 'HOME': str(home),
                   'ODDTEXT_CONFIG': str(root / 'no-config'),
                   'ODDTEXT_AUTOSAVE_SECONDS': '0', 'ODDTEXT_NOFASTREDRAW': mode,
                   'ODDTEXT_NOSTYLECACHE': mode}
            ch = pexpect.spawn(EXE, [str(book)], env=env, encoding=None,
                               dimensions=(52, 100), timeout=10)
            ch.delaybeforesend = None
            children.append(ch)
        assert frame(children[0]) == frame(children[1]), 'initial frame'
        count = 0
        for key in keys:
            for ch in children:
                if isinstance(key, tuple):
                    ch.setwinsize(*key)
                else:
                    ch.send(key)
            fast, reference = [frame(ch) for ch in children]
            assert fast == reference, (book.name, locale, count, key,
                                       fast[0], reference[0],
                                       sorted(set(fast[1]) ^ set(reference[1])),
                                       [y for y in fast[1] if y in reference[1]
                                        and fast[1][y] != reference[1][y]])
            count += 1
        for ch in children:
            ch.send(b'\x1bq')
            if ch.expect_exact([b'Save changes?', pexpect.EOF]) == 0:
                ch.send(b'd')
                ch.expect(pexpect.EOF)
            ch.close()
            assert ch.exitstatus == 0
        print(book.name, locale, count, 'identical redraws and cursor positions')
    finally:
        for ch in children:
            ch.close(force=True)


def main():
    with tempfile.TemporaryDirectory() as tmp:
        root = pathlib.Path(tmp)
        txt = root / 'wrapped.txt'
        txt.write_text(('A wide 界 and combining e\u0301, café, some tabs\tand long text. ' * 6
                        + '\n\nA short second paragraph.\n') * 40, encoding='utf-8')
        basic = ([RIGHT]*25 + [LEFT]*15 + [DOWN]*65 + [UP]*25 +
                 [PGDOWN]*4 + [PGUP]*3 + [END, LEFT, HOME, RIGHT] +
                 [b'\x1b[1;5B', b'\x1b[1;5A', b'\x1b[<65;20;20M',
                  b'\x1b[<64;20;20M'])
        typing = ([HOME] + [DOWN]*46 + [b'\x1b[F'] +
                  [bytes([k]) for k in b'Long local edit to force wrapping across the bottom row. '*3] +
                  [b'\x7f']*70 + [b'\t', b'\n', b'\x1a', b'\x19', HOME] +
                  [b'\x02', b'B', b'\x02', b'\x1a', HOME])
        editing = [b'X', b'Y', b'\x1a', RIGHT, b'\x1b[1;2C', RIGHT, b'\x1bk',
                   DOWN, b'\x1b', UP, (24, 76), DOWN, UP, b'\x0c', (52, 100), HOME] + typing
        compare(MANUAL, root, 'C.UTF-8', basic + [b'\x1br'] + basic + typing +
                [b'\x1br', b'\x1b7'] + [DOWN]*8 + [b'\x1b7', HOME, b'\x1b5'] +
                [DOWN]*8 + [b'\x1b6'] + editing)
        compare(txt, root, 'C.UTF-8', basic + editing)
        compare(txt, root, 'C', basic + editing)


if __name__ == '__main__':
    main()
