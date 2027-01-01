#!/usr/bin/env python3
"""Regression and optional before/after benchmark for border and epoch caches."""
import os
import pathlib
import statistics
import subprocess
import tempfile
import zipfile

import pexpect
from test_cursor_redraw import EXE, frame

NS = ('xmlns:o="urn:oasis:names:tc:opendocument:xmlns:office:1.0" '
      'xmlns:t="urn:oasis:names:tc:opendocument:xmlns:table:1.0" '
      'xmlns:x="urn:oasis:names:tc:opendocument:xmlns:text:1.0" '
      'xmlns:s="urn:oasis:names:tc:opendocument:xmlns:style:1.0" '
      'xmlns:f="urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0" '
      'xmlns:n="urn:oasis:names:tc:opendocument:xmlns:datastyle:1.0"')
DEFS = '''
<n:date-style s:name="date"><n:year n:style="long"/><n:text>-</n:text>
<n:month n:style="long"/><n:text>-</n:text><n:day n:style="long"/></n:date-style>
<s:default-style s:family="table-cell"><s:table-cell-properties f:border="none"/></s:default-style>
<s:style s:name="plain" s:family="table-cell" s:data-style-name="date"/>
<s:style s:name="all" s:family="table-cell" s:parent-style-name="plain">
<s:table-cell-properties f:border="0.5pt solid #000000"/></s:style>
<s:style s:name="partial" s:family="table-cell" s:parent-style-name="all">
<s:table-cell-properties f:border-top="none" f:border-bottom="hidden" f:border-left="0pt solid #000000"/></s:style>
<s:style s:name="top" s:family="table-cell" s:parent-style-name="plain">
<s:table-cell-properties f:border-top="0.5pt solid #000000"/></s:style>
'''


def fixture(path, epoch=None):
    rows = []
    for i in range(100):
        cells = []
        for j in range(12):
            style = ('plain', 'all', 'partial', 'top')[(i+j) % 4]
            # Include unnamed cells to exercise row/column default style lookup.
            attr = '' if j < 2 else ' t:style-name="%s"' % style
            cells.append('<t:table-cell%s o:value-type="date" o:date-value="2026-12-31">'
                         '<x:p>date</x:p></t:table-cell>' % attr)
        default = ' t:default-cell-style-name="partial"' if i % 2 else ''
        rows.append('<t:table-row%s>%s</t:table-row>' % (default, ''.join(cells)))
    # A formula referencing a date is useful for testing the epoch in both
    # formula evaluation and native date formatting.
    rows.append('<t:table-row><t:table-cell o:value-type="date" o:date-value="1904-01-02"/>'
                '<t:table-cell t:formula="of:=[.A101]+1" o:value-type="float" o:value="0"/></t:table-row>')
    settings = ('<t:calculation-settings><t:null-date t:date-value="%s"/>'
                '</t:calculation-settings>' % epoch) if epoch is not None else ''
    content = ('<o:document-content %s o:version="1.2"><o:automatic-styles/>'
               '<o:body><o:spreadsheet>%s<t:table t:name="Dates">'
               '<t:table-column t:default-cell-style-name="all"/>'
               '<t:table-column t:number-columns-repeated="11"/>%s'
               '</t:table></o:spreadsheet></o:body></o:document-content>'
               % (NS, settings, ''.join(rows)))
    styles = '<o:document-styles %s><o:styles>%s</o:styles></o:document-styles>' % (NS, DEFS)
    with zipfile.ZipFile(path, 'w') as z:
        z.writestr('mimetype', 'application/vnd.oasis.opendocument.spreadsheet')
        z.writestr('content.xml', content)
        z.writestr('styles.xml', styles)
        z.writestr('META-INF/manifest.xml', '<manifest/>')


def run(root, path, exe, mode, label):
    home = root / label
    home.mkdir()
    log = root / (label + '.log')
    env = {**os.environ, 'HOME': str(home), 'TERM': 'xterm', 'LC_ALL': 'C.UTF-8',
           'ODDSHEET_CONFIG': str(root / 'rc'), 'ODDSHEET_FULL_REDRAW': '1',
           'ODDSHEET_NOCACHE': mode, 'ODDSHEET_PROFILE': str(log)}
    child = pexpect.spawn(str(exe), [str(path)], env=env, encoding=None,
                          timeout=20, dimensions=(42, 132))
    try:
        frames = [frame(child)]
        for key in [b'\x0c']*8 + [b'\x1b[C']*10 + [b'\x1b[B']*2:
            child.send(key)
            frames.append(frame(child))
        child.send(b'\x1bq')
        child.expect(pexpect.EOF)
    finally:
        child.close(force=True)
    records = [dict(x.split('=') for x in line.split()[1:]) for line in log.read_text().splitlines()
               if line.startswith('redraw ')]
    assert len(records) == len(frames), (label, len(records), len(frames))
    median = lambda key: statistics.median(float(r[key]) for r in records[1:9])
    print(label, 'warm full redraw median cpu_ms', median('cpu_ms'),
          'cell', median('cell'), 'property', median('property'))
    return frames


def main():
    with tempfile.TemporaryDirectory() as tmp:
        root = pathlib.Path(tmp)
        book = root / 'dates.ods'
        fixture(book)
        (root / 'rc').write_text('autosave = 0\nborders = ascii\n')
        cached = run(root, book, EXE, '0', 'cached')
        assert cached == run(root, book, EXE, '1', 'uncached'), 'cached screen differs'
        baseline = os.environ.get('ODDSHEET_BASELINE')
        if baseline:
            assert cached == run(root, book, baseline, '0', 'baseline'), 'old screen differs'

        # Check a custom epoch across reparses in the same process. The
        # invalid epoch must retain its original error semantics as well.
        for epoch in ('1904-01-01', 'invalid'):
            path = root / (epoch + '.ods')
            fixture(path, epoch)
            outputs = []
            for mode in ('0', '1'):
                p = subprocess.run([str(EXE), str(path), '--get', 'B101',
                                    '--set', 'A1', 'updated', '--get', 'B101'],
                                   env={**os.environ, 'ODDSHEET_NOCACHE': mode},
                                   capture_output=True, text=True)
                outputs.append((p.returncode, p.stdout, p.stderr))
            assert outputs[0] == outputs[1], (epoch, outputs)
            if epoch == '1904-01-01':
                assert outputs[0][1].splitlines() == ['2', '2'], outputs
        print('Border/date frames and custom/invalid epoch comparisons passed')


if __name__ == '__main__':
    main()
