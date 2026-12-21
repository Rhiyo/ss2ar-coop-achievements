"""Map addresses from one build of the game's exe to another.

Usage: portmap.py <known exe> <other exe> code:<rva>... data:<rva>...
Code addresses are mapped by matching the containing function (relocatable fields masked).
Data addresses are mapped through the instructions that reference them."""
import sys, re, bisect, collections
import pefile, capstone, numpy as np

class Img:
    def __init__(s, path):
        s.pe = pefile.PE(path); s.base = s.pe.OPTIONAL_HEADER.ImageBase
        s.img = bytes(s.pe.get_memory_mapped_image()); s.size = s.pe.OPTIONAL_HEADER.SizeOfImage
        t = [x for x in s.pe.sections if x.Name.startswith(b'.text')][0]
        s.tlo, s.thi = t.VirtualAddress, t.VirtualAddress + t.Misc_VirtualSize
        s.funcs = sorted((f.struct.BeginAddress, f.struct.EndAddress) for f in s.pe.DIRECTORY_ENTRY_EXCEPTION)
        s.starts = [a for a, _ in s.funcs]
    def func(s, rva):
        i = bisect.bisect_right(s.starts, rva) - 1
        if i >= 0 and s.funcs[i][0] <= rva < s.funcs[i][1]: return s.funcs[i]
        return None

md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64); md.detail = True

def masked(im, lo, hi):
    """Regex for im[lo:hi] with build-dependent 32-bit fields wildcarded, and the mask positions."""
    out = bytearray(im.img[lo:hi]); wild = set()
    for ins in md.disasm(im.img[lo:hi], lo):
        o = ins.address - lo
        if ins.disp_size == 4:
            v = int.from_bytes(ins.bytes[ins.disp_offset:ins.disp_offset + 4], 'little', signed=True)
            rip = any(op.type == capstone.x86.X86_OP_MEM and op.mem.base == capstone.x86.X86_REG_RIP for op in ins.operands)
            if rip or 0x1000 <= v < im.size:
                wild.update(range(o + ins.disp_offset, o + ins.disp_offset + 4))
        if ins.imm_size == 4 and (ins.mnemonic in ('call', 'jmp') or ins.mnemonic.startswith('j')):
            wild.update(range(o + ins.imm_offset, o + ins.imm_offset + 4))
    rx = b''.join(b'.' if i in wild else re.escape(bytes([b])) for i, b in enumerate(out))
    return rx, wild

def map_func(a, b, f):
    lo, hi = f
    for n in (hi - lo, 600, 300, 150, 80, 40):
        n = min(n, hi - lo)
        rx, _ = masked(a, lo, lo + n)
        hits = [m.start() + b.tlo for m in re.finditer(rx, b.img[b.tlo:b.thi], re.S)]
        if len(hits) == 1: return hits[0], n
    return None, 0

_cache = {}
def map_code(a, b, rva):
    f = a.func(rva)
    if not f: return None, 'not in a function'
    if f not in _cache: _cache[f] = map_func(a, b, f)
    fb, n = _cache[f]
    if fb is None: return None, 'function not matched'
    off = rva - f[0]
    # the bytes around the address must agree once masked
    lo = f[0]; hi = min(f[1], rva + 48)
    rx, _ = masked(a, lo, hi)
    if not re.fullmatch(rx, b.img[fb:fb + (hi - lo)], re.S):
        return None, 'function matched at %#x but differs before %#x' % (fb, rva)
    return fb + off, 'func %#x -> %#x (matched %d bytes)' % (f[0], fb, n)

def refs(a, targets):
    """Positions of rip-relative disp32 fields in .text that point at any target."""
    t = np.frombuffer(a.img, dtype=np.uint8)[a.tlo:a.thi]
    n = len(t) - 4
    v = (t[0:n].astype(np.int64) | (t[1:n+1].astype(np.int64) << 8) | (t[2:n+2].astype(np.int64) << 16) | (t[3:n+3].astype(np.int64) << 24))
    v = np.where(v >= 2**31, v - 2**32, v)
    dest = np.arange(n, dtype=np.int64) + a.tlo + 4 + v
    out = collections.defaultdict(list)
    for tg in targets:
        for p in np.nonzero(dest == tg)[0]: out[tg].append(int(p) + a.tlo)
        # also with one trailing immediate byte / dword (cmp [rip+x], imm)
        for extra in (1, 4):
            for p in np.nonzero(dest + extra == tg)[0]: out[tg].append(-(int(p) + a.tlo) - extra * 2**40)
    return out

def map_data(a, b, rva, sites):
    votes = collections.Counter()
    for s in sites:
        extra = 0
        if s < 0:
            s = -s; extra = s >> 40; s &= (1 << 40) - 1
        m, _ = map_code(a, b, s)
        if m is None: continue
        d = int.from_bytes(b.img[m:m + 4], 'little', signed=True)
        votes[m + 4 + extra + d] += 1
    return votes

if __name__ == '__main__':
    a, b = Img(sys.argv[1]), Img(sys.argv[2])
    code = [int(x[5:], 16) for x in sys.argv[3:] if x.startswith('code:')]
    data = [int(x[5:], 16) for x in sys.argv[3:] if x.startswith('data:')]
    for r in code:
        m, why = map_code(a, b, r)
        print('code %#x -> %s   %s' % (r, hex(m) if m is not None else 'FAILED', why))
    if data:
        rf = refs(a, data)
        for r in data:
            v = map_data(a, b, r, rf[r])
            print('data %#x -> %s   (%d references, votes %s)' % (r, hex(v.most_common(1)[0][0]) if v else 'FAILED', len(rf[r]), dict((hex(k), n) for k, n in v.most_common(3))))
