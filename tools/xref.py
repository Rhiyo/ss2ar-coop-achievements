import sys, pefile, capstone, re
exe=sys.argv[1]; names=sys.argv[2:]
pe=pefile.PE(exe, fast_load=True); base=pe.OPTIONAL_HEADER.ImageBase
data=open(exe,'rb').read()
def off2va(o):
    for s in pe.sections:
        if s.PointerToRawData<=o<s.PointerToRawData+s.SizeOfRawData:
            return base+s.VirtualAddress+o-s.PointerToRawData
text=[s for s in pe.sections if s.Name.startswith(b'.text')][0]
tb=data[text.PointerToRawData:text.PointerToRawData+text.SizeOfRawData]; tva=base+text.VirtualAddress
targets={}
for n in names:
    for m in re.finditer(re.escape(n.encode())+b'\x00', data):
        if data[m.start()-1]==0: targets[off2va(m.start())]=n
print({hex(k):v for k,v in targets.items()})
# scan for rip-relative lea/mov: 48/4C 8D xx disp32
for i in range(len(tb)-7):
    if tb[i] in (0x48,0x4c) and tb[i+1] in (0x8d,) and (tb[i+2]&0xC7)==0x05:
        disp=int.from_bytes(tb[i+3:i+7],'little',signed=True)
        t=tva+i+7+disp
        if t in targets: print(targets[t], 'ref at', hex(tva+i))
