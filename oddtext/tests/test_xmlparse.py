#!/usr/bin/env python3
"""Development-only differential and adversarial tests for the native parser."""
import pathlib
import random
import subprocess
import unittest
from xml.parsers import expat

PROBE = pathlib.Path(__file__).resolve().with_name("xml_probe")
TXT = "urn:oasis:names:tc:opendocument:xmlns:text:1.0"

def probe(data):
    lines = iter(subprocess.check_output([str(PROBE)], input=data, timeout=10).decode("ascii").splitlines())
    ok, valid = map(int, next(lines).split("\t"))
    nodes = []
    for line in lines:
        kind, depth, start, opened, closed, end, na, trunc, name, val = line.split("\t")
        attrs = []
        for _ in range(int(na)):
            a,z,k,v = next(lines).split("\t")
            attrs.append((int(a),int(z),unhex(k),unhex(v)))
        nodes.append((int(kind),int(depth),int(start),int(opened),int(closed),int(end),int(trunc),
                      unhex(name),unhex(val),attrs))
    if ok != valid:
        raise AssertionError("Tree/validation acceptance differs")
    return bool(ok),nodes

def unhex(s):
    return bytes.fromhex(s).decode("utf-8")

def tag_end(data, at):
    quote = None
    for i in range(at,len(data)):
        c = data[i]
        if quote:
            if c == quote:
                quote = None
        elif c in (34,39):
            quote = c
        elif c == 62:
            return i+1
    raise AssertionError("Missing tag end")

def reference(data):
    p = expat.ParserCreate("UTF-8","|")
    p.ordered_attributes = True
    nodes=[]
    stack=[]
    def start(name,attrs):
        at=p.CurrentByteIndex
        end=tag_end(data,at)
        node=[1,len(stack)+1,at,end,0,0,name,"",list(zip(attrs[::2],attrs[1::2]))]
        nodes.append(node)
        stack.append(node)
    def end(name):
        node=stack.pop()
        if data[node[3]-2:node[3]] == b'/>':
            node[4:6]=[node[3]-2,node[3]]
        else:
            node[4:6]=[p.CurrentByteIndex,tag_end(data,p.CurrentByteIndex)]
    def character(val):
        if not stack:return
        depth=len(stack)+1
        if nodes and nodes[-1][0]==2 and nodes[-1][1]==depth:
            nodes[-1][7]+=val
        else:
            nodes.append([2,depth,0,0,0,0,"#text",val,[]])
    def comment(val):
        nodes.append([3,len(stack)+1,0,0,0,0,"#comment",val,[]])
    def pi(target,val):
        nodes.append([4,len(stack)+1,0,0,0,0,target,val,[]])
    p.StartElementHandler=start
    p.EndElementHandler=end
    p.CharacterDataHandler=character
    p.CommentHandler=comment
    p.ProcessingInstructionHandler=pi
    try:
        p.Parse(data,True)
    except expat.ExpatError:
        return None
    result=[]
    parents={}
    for node in nodes:
        kind,depth,a,b,c,d,name,val,attrs=node
        if kind==1:parents[depth]=name
        if kind==2 and not val.strip(" \r\n\t") and parents.get(depth-1) not in {
            TXT+"|"+x for x in ["p","h","span","a"]
        }:continue
        result.append(tuple(node))
    return result

def actual(data,nodes):
    result=[]
    for kind,depth,a,b,c,d,trunc,name,val,attrs in nodes:
        if kind==0:continue
        if kind!=1:a=b=c=d=0
        for start,end,key,value in attrs:
            assert data[start-1] in (34,39) and data[end]==data[start-1]
            assert start<=end
            # Independently decode each original quoted attribute value.
            raw=data[start-1:end+1]
            parsed=[]
            p=expat.ParserCreate()
            p.StartElementHandler=lambda n,a:parsed.append(a["x"])
            p.Parse(b"<r x="+raw+b"/>",True)
            assert parsed==[value], (key,raw,value,parsed)
        assert not trunc
        result.append((kind,depth,a,b,c,d,name,val,[(k,v) for _,_,k,v in attrs]))
    return result

class XML(unittest.TestCase):
    def compare(self,data):
        ok,nodes=probe(data)
        expected=reference(data)
        self.assertEqual(ok,expected is not None,repr(data[:200]))
        if ok:
            self.assertEqual(actual(data,nodes),expected,repr(data[:200]))

    def test_reference_corpus(self):
        docs=[
            b"<r/>",b'<r a="&amp;&lt;&gt;&quot;&apos;&#10;&#x9;&#13;" b="a\r\nb\rc\td\ne"/>',
            b'<?xml version="1.0" encoding="uTf-8" standalone="no"?>\r\n<r>\r\n x &amp; y <![CDATA[<>&]]>z\r</r>',
            b'\xef\xbb\xbf<?xml version="1.0"?><!--before--><?pre test?><r/><!--after--><?post?>',
            b'<p:r p:a="1" a="2" xmlns:p="urn:p" xmlns="urn:d"><t xmlns=""><p:t p:a="3" xmlns:p="u"/></t><p:t/></p:r>',
            b'<r xmlns:p="u" xmlns:q="u" xml:space="preserve"><p:x q:y="a>b\'c"> x </p:x></r>',
            b'<r><?test   a\r\nb  ?>x<!--a\r\nb-->y<![CDATA[z\r\n]]>w</r>',
            b'<r>&#x1F600; &#xFFFD; &#x10FFFF; &gt; <![CDATA[]]]]><![CDATA[>]]></r>',
            ('<r xmlns:t="'+TXT+'"><t:p>   <t:span>\t </t:span>  </t:p></r>').encode(),
            '<é 属性="ñ">日本語🙂</é>'.encode(),
            b'<r xmlns:a="u"><a:x xmlns:a="v"/><a:x/></r>',
            b'<r xmlns="u"><x xmlns=""><y/></x><x/></r>',
            b'<r xmlns:xml="http://www.w3.org/XML/1998/namespace" xml:lang="en"/>',
            b'<r>a&#x0D;b &#x20; c\r\n<!-- -->d</r>',
        ]
        for data in docs:
            with self.subTest(data=data):self.compare(data)

    def test_invalid_reference_corpus(self):
        docs=[b"",b" ",b"<r>",b"<r/><s/>",b"</r>",b"<r></R>",b"<r/></r>",
              b"<r a='1'a='2'/>",b"<r a='1' a='2'/>",b"<r a/>",b"<r a=x/>",
              b"<r a='<'/>",b"<r / >",b"< r/>",b"<r></r x>",b"<r>]]></r>",
              b"<r>\x00</r>",b"<r>&#0;</r>",b"<r>&#xD800;</r>",b"<r>&#1114112;</r>",
              b"<r>&unknown;</r>",b"<r>&#;</r>",b"<r>&#x;</r>",b"<r>&amp</r>",
              b"<r>\xc0\x80</r>",b"<r>\xed\xa0\x80</r>",b"<r>\xf4\x90\x80\x80</r>",
              b"<r>\xe2\x82</r>",b"<r>\xef\xbf\xbf</r>",
              b"<r><!--a--b--></r>",b"<r><!--x---></r>",b"<r><![CDATA[x</r>",
              b"<![CDATA[x]]><r/>",b"<r><?pi!?></r>",b"<?XML?><r/>",b"<r><?xml version='1.0'?></r>",
              b"<?xml encoding='UTF-8' version='1.0'?><r/>",b" <?xml version='1.0'?><r/>",
              b"<a:r/>",b"<r a:x='1'/>",b"<r xmlns:a='u' xmlns:b='u' a:x='1' b:x='2'/>",
              b"<r xmlns:a=''/>",b"<r xmlns:xml='wrong'/>",b"<r xmlns:xmlns='u'/>",
              b"<r xmlns='http://www.w3.org/XML/1998/namespace'/>",
              b"<r xmlns:p='http://www.w3.org/2000/xmlns/'/>",b"<r xmlns:a='u|v'/>",
              b"<r xmlns:a='u' xmlns:b='u'><a:x></b:x></r>",b"<r a:b:c='1'/>",
              b"<r xmlns:p='u'><p:1/></r>",b"<:r/>",b"<r:/>",b"junk<r/>",b"<r/>junk"]
        for data in docs:
            with self.subTest(data=data):
                self.assertIsNone(reference(data))
                self.compare(data)

    def test_deliberate_restrictions(self):
        for data in [
            b'<!DOCTYPE r><r/>',
            b'<!DOCTYPE r [<!ENTITY e "expansion">]><r>&e;</r>',
            b'<!DOCTYPE r SYSTEM "file:///etc/passwd"><r/>',
            b'<?xml version="1.1"?><r/>',
            b'<?xml version="1.0" encoding="ISO-8859-1"?><r/>',
            '<r/>'.encode('utf-16'),
            b'<r '+b'a'*4097+b'="x"/>',
            b'<r '+b' '.join(('a%d="v"'%i).encode() for i in range(1025))+b'/>',
            b'<r>'*257+b'</r>'*257,
            b'<r a="'+b'x'*(1024*1024+1)+b'"/>',
            b'<r>'+b'<x/>'*250000+b'</r>'
        ]:
            with self.subTest(data=data[:80]):
                ok,nodes=probe(data)
                self.assertFalse(ok)
                self.assertTrue(any(n[0]==6 for n in nodes) or len(nodes)==250000)

    def test_recovery_and_preview(self):
        ok,nodes=probe(b'<r><p>before &amp; valid &#x41; &bad;</p></r>')
        self.assertFalse(ok)
        self.assertTrue(any(n[8]=="before & valid A " for n in nodes))
        self.assertTrue(any(n[0]==6 and "line 1, byte " in n[8] for n in nodes))
        ok,nodes=probe(b'<r>'+b'x'*(1024*1024-1)+'é'.encode()+b' tail</r>')
        self.assertTrue(ok)
        self.assertEqual(len(nodes[2][8]),1024*1024-1)
        self.assertEqual(nodes[2][6],1)
        ok,nodes=probe(b'<r>'+b'x'*(1024*1024+1)+b'&bad;</r>')
        self.assertFalse(ok)

    def test_generated_and_mutated(self):
        rng=random.Random(486)
        parts=[b" text ",b"&#x1f600;",b"&amp;",b"<![CDATA[<x>]]>",b"<!--c-->",b"\r\n",b"<?p x?>"]
        def node(depth):
            tag=rng.choice([b"r",b"p:r",b"leaf"])
            attrs=rng.choice([b"",b' z="&#xA;"',b" p:x='&quot;'",b' xmlns:p="inner"'])
            if depth==0 or rng.random()<.3:return b"<"+tag+attrs+b"/>"
            body=b"".join(node(depth-1) if rng.random()<.45 else rng.choice(parts) for _ in range(rng.randrange(1,5)))
            return b"<"+tag+attrs+b">"+body+b"</"+tag+b">"
        for i in range(140):
            data=b'<outer xmlns:p="outer">'+node(3)+b'</outer>'
            self.compare(data)
            at=rng.randrange(len(data))
            altered=data[:at]+rng.choice([b"\0",b"<",b">",b"&",b"'",b" ",b"\xff",b""])+data[at+1:]
            self.compare(altered)
        for i in range(100):
            data=b'<r>'+bytes(rng.randrange(256) for _ in range(rng.randrange(1,64)))+b'</r>'
            self.compare(data)

if __name__=="__main__":
    unittest.main(verbosity=2)
