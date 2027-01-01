import os, pathlib, tempfile, zipfile, pexpect, statistics
exe=str(pathlib.Path(__file__).resolve().parents[1] / 'oddsheet')
ns='xmlns:o="urn:oasis:names:tc:opendocument:xmlns:office:1.0" xmlns:t="urn:oasis:names:tc:opendocument:xmlns:table:1.0" xmlns:x="urn:oasis:names:tc:opendocument:xmlns:text:1.0" xmlns:s="urn:oasis:names:tc:opendocument:xmlns:style:1.0" xmlns:n="urn:oasis:names:tc:opendocument:xmlns:datastyle:1.0" xmlns:f="urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0"'
with tempfile.TemporaryDirectory() as d:
    f=pathlib.Path(d)/'benchmark.ods'
    defs=''.join(f'<s:style s:name="unused{i}" s:family="table-cell"/>' for i in range(400))+'<s:style s:name="auto" s:family="table-cell" s:parent-style-name="Money"/>'
    rows=''.join('<t:table-row>'+''.join('<t:table-cell t:style-name="auto" o:value-type="float" o:value="1234.5"><x:p>1234.5</x:p></t:table-cell>' for j in range(12))+'</t:table-row>' for i in range(200))
    content=f'<o:document-content {ns} o:version="1.2"><o:automatic-styles>{defs}</o:automatic-styles><o:body><o:spreadsheet><t:table t:name="Sheet1">{rows}</t:table></o:spreadsheet></o:body></o:document-content>'
    styles=f'<o:document-styles {ns} o:version="1.2"><o:styles><s:default-style s:family="table-cell"><s:text-properties f:font-size="12pt"/></s:default-style><n:currency-style s:name="dollars"><n:currency-symbol>$</n:currency-symbol><n:number n:decimal-places="2" n:grouping="true"/></n:currency-style><s:style s:name="Money" s:family="table-cell" s:data-style-name="dollars"><s:text-properties f:font-weight="bold"/></s:style></o:styles></o:document-styles>'
    with zipfile.ZipFile(f,'w') as z:
        z.writestr('mimetype','application/vnd.oasis.opendocument.spreadsheet');z.writestr('content.xml',content);z.writestr('styles.xml',styles);z.writestr('META-INF/manifest.xml','<manifest/>')
    for nocache in ('1','0'):
        log=pathlib.Path(d)/('profile'+nocache)
        env={**os.environ,'ODDSHEET_NOCACHE':nocache,'ODDSHEET_FULL_REDRAW':'1','ODDSHEET_PROFILE':str(log),'HOME':d,'TERM':'xterm','LC_ALL':'C.UTF-8'}
        ch=pexpect.spawn(exe,[str(f)],encoding='utf-8',timeout=10,dimensions=(24,100),env=env)
        try:
            ch.expect_exact('$1,234.50');ch.expect_exact('Style: Money')
            for i in range(5):
                ch.send('\x1b[B');ch.expect_exact('$1,234.50');ch.expect_exact('Style: Money')
            ch.send('\x1bq');ch.expect(pexpect.EOF)
        finally: ch.close(force=True)
        records=[dict(item.split('=') for item in line.split()[1:]) for line in log.read_text().splitlines() if line.startswith('redraw ')]
        assert len(records)>=6,records
        print('cache disabled' if nocache=='1' else 'cache enabled',len(records),'redraws')
        for key in ['cpu_ms','wall_ms','style_probe','data_probe','prop_hit','cell_style_hit','data_hit','cache_reset']:
            print(key,statistics.median(float(r[key]) for r in records[1:]))
        if nocache=='0':
            assert all(int(r['style_probe'])==0 and int(r['data_probe'])==0 for r in records[1:])
