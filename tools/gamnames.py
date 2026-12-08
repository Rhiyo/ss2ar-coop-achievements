import sys,struct
d=open(sys.argv[1],'rb').read()
toc_off,toc_len=struct.unpack_from('<II',d,0)
n=struct.unpack_from('<I',d,toc_off)[0]; p=toc_off+4; ch={}
for i in range(n):
    name=d[p:p+12].split(b'\0')[0].decode(); off,ln=struct.unpack_from('<II',d,p+12); ch[name]=(off,ln); p+=20
def props(name):
    off,ln=ch[name]; q=off+24; end=off+24+ln; out={}
    while q<end:
        oid,sz=struct.unpack_from('<iI',d,q); out[oid]=d[q+8:q+8+sz]; q+=8+sz
    return out
names={k:v[4:].split(b"\0")[0].decode("latin1") for k,v in props("P$SymName").items()}
links=None
ids=[int(x) for x in sys.argv[2:]]
for i in ids: print(i, names.get(i))
# also print ancestors via L$MetaProp? (archetype parents) 
def chunk(name):
    off,ln=ch[name]; return d[off+24:off+24+ln]
c=chunk('L$MetaProp'); parent={}
for i in range(0,len(c)-13,14):
    lid,src,dst,fl=struct.unpack_from('<iiiH',c,i)
    if src<0 and dst<0: parent.setdefault(src,dst)
for i in ids:
    chain=[];x=i
    while x in parent and len(chain)<12: x=parent[x]; chain.append(names.get(x,str(x)))
    print(i,names.get(i),'<-',' < '.join(chain))
import re
for k,v in names.items():
    if re.search(r'rapier|laser rap|Charm|Frozen|Invisib',v,re.I): print('  ',k,v)
