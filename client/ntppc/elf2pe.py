"""elf2pe.py IN.elf IMPORTS OUT.exe [FILE.rc]: a linked ELF (ld --emit-relocs, program.ld) to a Windows NT PowerPC program.
IMPORTS: lines "DLL function". FILE.rc: icons and bitmaps to put in."""
import os, re, struct, sys
from pe import checksum

ALIGN, HEADERS = 0x20, 0x260
R_NONE, R_ADDR32, R_REL24, R_REL14, R_REL32 = 0, 1, 10, 11, 26
R_RELATIVE = {R_NONE, R_REL24, 11, 12, 13, R_REL32}  # no change when the whole image moves


def pad(b, n=ALIGN):
    return b + b'\0' * (-len(b) % n)


def read_elf(b):
    assert b[:6] == b'\x7fELF\x01\x01', 'not a 32-bit little-endian ELF'
    entry, _, shoff = struct.unpack_from('<III', b, 24)
    n, stridx = struct.unpack_from('<HH', b, 48)
    raw = [struct.unpack_from('<10I', b, shoff + 40 * i) for i in range(n)]
    text = lambda tab, i: b[raw[tab][4] + i:b.index(b'\0', raw[tab][4] + i)].decode()
    secs = [dict(name=text(stridx, r[0]), type=r[1], flags=r[2], va=r[3], link=r[6],
                 data=b'\0' * r[5] if r[1] == 8 else b[r[4]:r[4] + r[5]]) for r in raw]
    symtab = next(s for s in secs if s['type'] == 2)
    syms = []
    for i in range(0, len(symtab['data']), 16):
        name, value, size, info, _, shndx = struct.unpack_from('<IIIBBH', symtab['data'], i)
        syms.append((text(symtab['link'], name), value, size, info & 15, shndx))
    return entry, secs, syms


def prologue_end(code, begin):
    """After the last instruction that saves the link register or makes the frame (what the NT unwinder undoes)."""
    end = 0
    for i in range(0, min(len(code), 160), 4):
        w, = struct.unpack_from('<I', code, i)
        if w >> 26 in (16, 18, 19):  # a branch: the prologue is over
            break
        if w & 0xfc1fffff == 0x7c0802a6 or w >> 16 == 0x9421 or w == 0x7c21016e:  # mflr; stwu r1; stwux r1
            end = i + 4
    return begin + end


def icon(b):
    """The resources of `1 ICON file.ico`: [(type, name, language, data)]."""
    n, = struct.unpack_from('<H', b, 4)
    group, out = b[:6], []
    for i in range(n):
        size, at = struct.unpack_from('<II', b, 6 + 16 * i + 8)
        group += b[6 + 16 * i:6 + 16 * i + 12] + struct.pack('<H', i + 1)
        out.append((3, i + 1, 0x409, b[at:at + size]))
    return out + [(14, 1, 0x409, group)]


def script(path):
    """The resources of a .RC file that only has lines `number ICON "file"` and `number BITMAP "file"`."""
    out = []
    for number, kind, name in re.findall(r'^(\d+)\s+(ICON|BITMAP)\s+"([^"]+)"', open(path).read(), re.M):
        with open(os.path.join(os.path.dirname(path), name), 'rb') as f:
            data = f.read()
        out += icon(data) if kind == 'ICON' else [(2, int(number), 0x409, data[14:])]
    return out


def resources(rva, items):
    """The resource section: directories of types, names and languages, then the entries, then the data."""
    tree = {}
    for kind, name, lang, data in items:
        tree.setdefault(kind, {}).setdefault(name, {})[lang] = data
    size = lambda t: 16 + 8 * len(t) + sum(size(v) if isinstance(v, dict) else 0 for v in t.values())
    dirs, entries, blobs = bytearray(size(tree)), bytearray(), b''
    first_blob = len(dirs) + 16 * len(items)
    used = 0

    def put(t):
        nonlocal used, entries, blobs
        at, used = used, used + 16 + 8 * len(t)
        struct.pack_into('<IIHHHH', dirs, at, 0, 0, 0, 0, 0, len(t))
        for i, (key, v) in enumerate(sorted(t.items())):
            if isinstance(v, dict):
                target = 0x80000000 | put(v)
            else:
                target = len(dirs) + len(entries)
                entries += struct.pack('<4I', rva + first_blob + len(blobs), len(v), 0, 0)
                blobs += pad(v, 8)
            struct.pack_into('<II', dirs, at + 16 + 8 * i, key, target)
        return at
    put(tree)
    return bytes(dirs + entries) + blobs


def convert(elf, imports, items):
    entry, secs, syms = read_elf(elf)
    S = {s['name']: s for s in secs if s['flags'] & 2 and s['data']}
    assert set(S) <= {'.text', '.rdata', '.data', '.idata'}, sorted(S)
    base = next(v for n, v, *_ in syms if n == '__ImageBase')
    order = [n for n in ('.text', '.rdata', '.data', '.idata') if n in S]
    end = max(S[n]['va'] + len(S[n]['data']) for n in order)
    assert '.idata' not in S or order[-1] == '.idata' and S['.idata']['va'] + len(S['.idata']['data']) == end

    relocs = []
    for s in secs:
        if s['type'] != 4 or not secs[struct.unpack_from('<I', elf, struct.unpack_from('<I', elf, 32)[0] +
                                                         40 * secs.index(s) + 28)[0]]['flags'] & 2:
            continue
        for i in range(0, len(s['data']), 12):
            off, info, _ = struct.unpack_from('<IIi', s['data'], i)
            kind, sym = info & 255, syms[info >> 8]
            if kind == R_ADDR32:
                if sym[4] != 0xfff1:  # SHN_ABS
                    assert off % 4 == 0
                    relocs.append(off - base)
            elif kind not in R_RELATIVE:
                sys.exit(f'relocation type {kind} at {off:#x} ({sym[0]}) cannot be expressed in a PE file')

    # Imports: the ELF holds only the address slots (compile.sh makes them, a zero ends each DLL).
    dirs = {}
    if '.idata' in S:
        idata = S['.idata']
        start = idata['va'] - base
        slots = sorted((v - base, n[6:]) for n, v, _, _, x in syms if n.startswith('__imp_') and x != 0)
        dll_of = {name: dll for dll, name in (l.split() for l in imports.splitlines() if l and l[0] != '#')}
        dlls = []
        for rva, name in slots:
            if not dlls or dlls[-1][0] != dll_of[name]:
                dlls.append((dll_of[name], []))
            assert not dlls[-1][1] or rva == dlls[-1][1][-1][0] + 4
            dlls[-1][1].append((rva, name))
        assert len({d for d, _ in dlls}) == len(dlls)
        data = bytearray(idata['data'])
        data += b'\0' * (-len(data) % 4)
        desc = len(data)
        data += b'\0' * 20 * (len(dlls) + 1)
        for i, (dll, entries) in enumerate(dlls):
            ilt = len(data)
            data += b'\0' * 4 * (len(entries) + 1)
            for j, (rva, name) in enumerate(entries):
                data += b'\0' * (len(data) & 1)
                struct.pack_into('<I', data, ilt + 4 * j, start + len(data))
                struct.pack_into('<I', data, rva - start, start + len(data))
                data += b'\0\0' + name.encode() + b'\0'
            struct.pack_into('<5I', data, desc + 20 * i, start + ilt, 0, 0, start + len(data), entries[0][0])
            data += pad(dll.encode() + b'\0', 4)
            data += b'\0' * (-len(data) % 4)
        idata['data'] = bytes(data)
        dirs[1] = (start + desc, 20 * (len(dlls) + 1))
        dirs[12] = (start, slots[-1][0] + 8 - start)

    # .pdata: one entry for each function, so that NT can unwind through the program.
    text = S['.text']
    code = lambda a, n: text['data'][a - text['va']:a - text['va'] + n]
    funcs = sorted({(v, v + z) for n, v, z, t, _ in syms
                    if t == 2 and z and text['va'] <= v < text['va'] + len(text['data'])})
    pdata = b''.join(struct.pack('<5I', a, e, 0, 0, prologue_end(code(a, e - a), a)) for a, e in funcs)

    chars = {'.text': 0x68000020, '.rdata': 0x48000040, '.data': 0xc8000040, '.idata': 0xc8000040,
             '.pdata': 0x48000040, '.reloc': 0x42000040, '.rsrc': 0x40000040}
    out = [(n, S[n]['va'] - base, S[n]['data']) for n in order]
    at = lambda: -(-(out[-1][1] + len(out[-1][2])) // ALIGN) * ALIGN
    out.append(('.pdata', at(), pdata))
    dirs[3] = (out[-1][1], len(pdata))
    for i in range(len(funcs)):
        relocs += [out[-1][1] + 20 * i + k for k in (0, 4, 16)]
    pages = {}
    for r in sorted(relocs):
        pages.setdefault(r & ~0xfff, []).append(3 << 12 | r & 0xfff)
    reloc = b''
    for page, w in pages.items():
        w += [0] * (len(w) & 1)
        reloc += struct.pack(f'<II{len(w)}H', page, 8 + 2 * len(w), *w)
    out.append(('.reloc', at(), reloc))
    dirs[5] = (out[-1][1], len(reloc))

    if items:
        out.append(('.rsrc', at(), resources(at(), items)))
        dirs[2] = (out[-1][1], len(out[-1][2]))

    size = at()
    sizes = {n: len(pad(d)) for n, _, d in out}
    h = bytearray(HEADERS)
    h[0:2] = b'MZ'
    struct.pack_into('<I', h, 60, 0x40)
    h[0x40:0x44] = b'PE\0\0'
    struct.pack_into('<HHIIIHH', h, 0x44, 0x1f0, len(out), 0, 0, 0, 224, 0x0106)
    o = 0x58
    struct.pack_into('<HBBIIIIII', h, o, 0x10b, 3, 10, sizes['.text'], size - HEADERS - sizes['.text'], 0,
                     entry - base, S['.text']['va'] - base, out[1][1])
    struct.pack_into('<III6HIIIIHH6I', h, o + 28, base, ALIGN, ALIGN, 4, 0, 4, 0, 4, 0, 0, size, HEADERS, 0, 2, 0,
                     0x40000, 0x1000, 0x100000, 0x1000, 0, 16)
    for i, d in dirs.items():
        struct.pack_into('<II', h, o + 96 + 8 * i, *d)
    assert o + 224 + 40 * len(out) <= HEADERS
    body = b''
    for i, (n, va, d) in enumerate(out):
        assert va == HEADERS + len(body), f'{n}: file offset and address differ'
        struct.pack_into('<8sIIII12xI', h, o + 224 + 40 * i, n.encode(), len(d), va, sizes[n], va, chars[n])
        body += pad(d)
    image = bytearray(h + body)
    struct.pack_into('<I', image, o + 64, checksum(bytes(image), o + 64))
    return image


if __name__ == '__main__':
    res = script(sys.argv[4]) if len(sys.argv) > 4 else []
    open(sys.argv[3], 'wb').write(convert(open(sys.argv[1], 'rb').read(), open(sys.argv[2]).read(), res))
