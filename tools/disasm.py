import sys, pefile, capstone
exe=sys.argv[1]; pe=pefile.PE(exe, fast_load=True); base=pe.OPTIONAL_HEADER.ImageBase; data=open(exe,'rb').read()
md=capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
for a in sys.argv[2:]:
    va,n=a.split(':'); va=int(va,16); n=int(n)
    o=pe.get_offset_from_rva(va-base); print('====',hex(va))
    for ins in md.disasm(data[o:o+n], va):
        extra=''
        if 'rip' in ins.op_str:
            import re
            m=re.search(r'rip \+ (0x[0-9a-f]+)',ins.op_str) or re.search(r'rip - (0x[0-9a-f]+)',ins.op_str)
            if m:
                d=int(m.group(1),16); t=ins.address+ins.size+(d if '+' in ins.op_str else -d); extra=' ; ->'+hex(t)
                try:
                    so=pe.get_offset_from_rva(t-base); raw=data[so:so+60].split(b'\0')[0]
                    if len(raw)>3 and raw.isascii() and raw.decode().isprintable(): extra+=' "%s"'%raw.decode()
                except Exception: pass
        print(hex(ins.address), ins.mnemonic, ins.op_str, extra)
        if ins.mnemonic=='int3': break
