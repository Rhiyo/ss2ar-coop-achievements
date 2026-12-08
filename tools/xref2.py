import sys, pefile, re
exe=sys.argv[1]; pe=pefile.PE(exe, fast_load=True); base=pe.OPTIONAL_HEADER.ImageBase; data=open(exe,'rb').read()
def o2v(o): return base+pe.get_rva_from_offset(o)
text=[s for s in pe.sections if s.Name.startswith(b'.text')][0]
tb=data[text.PointerToRawData:text.PointerToRawData+text.SizeOfRawData]; tva=base+text.VirtualAddress
targets={}
for n in sys.argv[2:]:
    for m in re.finditer(re.escape(n.encode()), data):
        s=m.start()
        while data[s-1]!=0: s-=1
        targets[o2v(s)]=data[s:s+80].split(b'\0')[0].decode(errors='replace')
refs=[]
for i in range(len(tb)-7):
    if (tb[i]&0xF0)==0x40 and tb[i+1] in (0x8d,0x8b) and (tb[i+2]&0xC7)==0x05:
        t=tva+i+7+int.from_bytes(tb[i+3:i+7],'little',signed=True)
        if t in targets:
            j=i
            while not (tb[j-1]==0xcc and tb[j-2]==0xcc) and i-j<0x4000: j-=1
            print('%-60s ref %s  func~%s'%(targets[t][:60],hex(tva+i),hex(tva+j)))
