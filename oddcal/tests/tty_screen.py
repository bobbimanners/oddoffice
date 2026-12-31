"""Tiny ANSI/VT100 screen observer for development-only PTY regression tests."""
import re, unicodedata, codecs

class Screen:
    def __init__(self, rows, cols):
        self.decoder=codecs.getincrementaldecoder("utf-8")("replace")
        self.pending=""
        self.acs=False
        self.wrap=False
        self.bold=False
        self.resize(rows,cols)
    def resize(self,rows,cols):
        self.rows,self.cols=rows,cols
        self.cells=[[" "]*cols for _ in range(rows)]
        self.bold_cells=[[False]*cols for _ in range(rows)]
        self.y=self.x=0
    def feed(self,data):
        s=self.pending+self.decoder.decode(data);self.pending="";i=0
        while i<len(s):
            ch=s[i]
            if ch=="\x1b":
                if i+1==len(s):break
                if s[i+1]=="[":
                    m=re.match(r"\x1b\[([0-?]*)([ -/]*)([@-~])",s[i:])
                    if not m:break
                    param,_,op=m.groups();i+=len(m.group())
                    if op in ("H","f"):
                        a=param.split(";");self.y=(int(a[0] or 1)-1);self.x=(int(a[1] or 1)-1) if len(a)>1 else 0
                    elif op=="m":
                        for code in (param or "0").split(";"):
                            if code in ("0","22"):self.bold=False
                            elif code=="1":self.bold=True
                    elif op=="J" and param=="2":
                        self.cells=[[" "]*self.cols for _ in range(self.rows)]
                        self.bold_cells=[[False]*self.cols for _ in range(self.rows)]
                    elif op=="K" and param=="2" and 0<=self.y<self.rows:self.cells[self.y]=[" "]*self.cols
                    elif op in ("h","l") and param=="?7":self.wrap=op=="h"
                    elif op in ("h","l") and param=="?1049":self.cells=[[" "]*self.cols for _ in range(self.rows)];self.y=self.x=0
                    continue
                if s[i+1]=="(":
                    if i+2==len(s):break
                    self.acs=s[i+2]=="0";i+=3;continue
                i+=2;continue
            i+=1
            if ch=="\r":self.x=0;continue
            if ch=="\n":self.y+=1;continue
            if ord(ch)<32:continue
            if self.acs:ch={"l":"┌","k":"┐","m":"└","j":"┘","q":"─","x":"│","n":"┼","t":"├","u":"┤"}.get(ch,ch)
            if unicodedata.combining(ch):
                if 0<=self.y<self.rows and 0<self.x<=self.cols:self.cells[self.y][self.x-1]+=ch
                continue
            w=2 if unicodedata.east_asian_width(ch) in ("W","F") else 1
            if 0<=self.y<self.rows and 0<=self.x<self.cols:
                self.cells[self.y][self.x]=ch
                self.bold_cells[self.y][self.x]=self.bold
                if w==2 and self.x+1<self.cols:
                    self.cells[self.y][self.x+1]=""
                    self.bold_cells[self.y][self.x+1]=self.bold
            self.x+=w
            if self.x>=self.cols and self.wrap:self.x=0;self.y+=1
        self.pending=s[i:]
    def line(self,y,x=1,w=None):
        return "".join(self.cells[y-1][x-1:None if w is None else x-1+w]).rstrip()
    def snapshot(self):
        return "\n".join("".join(row).rstrip() for row in self.cells).encode()
    def observed(self,data):
        self.feed(data)
        return data+b"\n"+self.snapshot()
    def find(self,text):
        for y,row in enumerate(self.cells,1):
            x="".join(row).find(text)
            if x>=0:return x+1,y
        raise AssertionError((text,self.snapshot()))
