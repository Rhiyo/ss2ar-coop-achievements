import sys, pefile
exe=sys.argv[1]; pe=pefile.PE(exe, fast_load=True); base=pe.OPTIONAL_HEADER.ImageBase; data=open(exe,'rb').read()
def o2v(o):
    for s in pe.sections:
        if s.PointerToRawData<=o<s.PointerToRawData+s.SizeOfRawData: return base+s.VirtualAddress+o-s.PointerToRawData,s.Name.rstrip(b'\0')
def v2o(v):
    return pe.get_offset_from_rva(v-base)
for a in sys.argv[2:]:
    v=int(a,16); i=0; p=v.to_bytes(8,'little')
    while (i:=data.find(p,i))!=-1:
        va,sec=o2v(i); print(hex(v),'ptr at',hex(va),sec)
        # dump surrounding qwords
        for k in range(-4,6):
            q=int.from_bytes(data[i+8*k:i+8*k+8],'little'); 
            s=''
            if base<q<base+0x2000000:
                try:
                    o=v2o(q); raw=data[o:o+40].split(b'\0')[0]
                    if raw.isascii() and len(raw)>2 and raw.decode().isprintable(): s=raw.decode()
                except Exception: pass
            print('   %+d'%k, hex(q), s)
        i+=1
