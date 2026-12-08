import sys, pefile
exe=sys.argv[1]; pe=pefile.PE(exe, fast_load=True); base=pe.OPTIONAL_HEADER.ImageBase; data=open(exe,'rb').read()
text=[s for s in pe.sections if s.Name.startswith(b'.text')][0]
tb=data[text.PointerToRawData:text.PointerToRawData+text.SizeOfRawData]; tva=base+text.VirtualAddress
T={int(a,16) for a in sys.argv[2:]}
for i in range(len(tb)-10):
  # any instruction with modrm rip-rel: try offsets 2,3 for opcode+modrm with optional REX
  for ml in (1,2,3):
    m=tb[i+ml]
    if (m&0xC7)==0x05:
      for imm in (0,1,4):
        t=tva+i+ml+5+imm+int.from_bytes(tb[i+ml+1:i+ml+5],'little',signed=True)
        if t in T:
            j=i
            while not (tb[j-1]==0xcc and tb[j-2]==0xcc) and i-j<0x8000: j-=1
            print(hex(t),'ref~',hex(tva+i),'func~',hex(tva+j))
