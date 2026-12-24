"""fnstart.py <exe> <rva>... : the start of the function holding each address (from .pdata)."""
import sys, pefile, struct
pe = pefile.PE(sys.argv[1], fast_load=True)
pe.parse_data_directories([pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_EXCEPTION']])
d = pe.OPTIONAL_HEADER.DATA_DIRECTORY[3]
raw = pe.get_data(d.VirtualAddress, d.Size)
fns = [struct.unpack_from('<III', raw, i) for i in range(0, len(raw) - 11, 12)]
for a in sys.argv[2:]:
    v = int(a, 16)
    hit = [f for f in fns if f[0] <= v < f[1]]
    print(a, ' '.join(hex(f[0]) for f in hit) or 'none')
