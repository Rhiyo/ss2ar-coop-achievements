import sys, pefile
# usage: callers.py <exe> <va>...   lists call/jmp rel32 sites that target each address
exe=sys.argv[1]; pe=pefile.PE(exe, fast_load=True); base=pe.OPTIONAL_HEADER.ImageBase; data=open(exe,'rb').read()
text=[s for s in pe.sections if s.Name.startswith(b'.text')][0]
tb=data[text.PointerToRawData:text.PointerToRawData+text.SizeOfRawData]; tva=base+text.VirtualAddress
T={int(a,16) for a in sys.argv[2:]}
for i in range(len(tb)-5):
    if tb[i] in (0xe8,0xe9):
        t=tva+i+5+int.from_bytes(tb[i+1:i+5],'little',signed=True)
        if t in T:
            j=i
            while not (tb[j-1]==0xcc and tb[j-2]==0xcc) and i-j<0x8000: j-=1
            print(hex(t),'call' if tb[i]==0xe8 else 'jmp','at',hex(tva+i),'func~',hex(tva+j))
