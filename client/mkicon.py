"""Gera TG98.ICO (32x32 e 16x16, 24 bits + mascara) sem bibliotecas externas."""
import struct

def inside(poly, x, y):
    c = False
    for i in range(len(poly)):
        (x1, y1), (x2, y2) = poly[i], poly[i - 1]
        if (y1 > y) != (y2 > y) and x < (x2 - x1) * (y - y1) / (y2 - y1) + x1:
            c = not c
    return c

def render(n):
    s = 4  # supersampling
    blue, white, shade = (0x2A, 0xA3, 0xE0), (255, 255, 255), (0xC8, 0xDA, 0xEA)
    wing = [(0.22, 0.50), (0.76, 0.28), (0.66, 0.74), (0.50, 0.62)]
    fold = [(0.44, 0.58), (0.76, 0.28), (0.47, 0.73)]
    px, mask = [], []
    for y in range(n):
        row, mrow = [], []
        for x in range(n):
            acc = [0, 0, 0]; cover = 0
            for sy in range(s):
                for sx in range(s):
                    u = (x + (sx + .5) / s) / n; v = (y + (sy + .5) / s) / n
                    if (u - .5) ** 2 + (v - .5) ** 2 <= .25:
                        cover += 1
                        col = shade if inside(fold, u, v) else white if inside(wing, u, v) else blue
                        for k in range(3): acc[k] += col[k]
            if cover * 2 >= s * s:
                row.append(tuple(a // cover for a in acc)); mrow.append(0)
            else:
                row.append((0, 0, 0)); mrow.append(1)
        px.append(row); mask.append(mrow)
    return px, mask

def bitmap(n):
    px, mask = render(n)
    xor = b""
    for row in reversed(px):
        line = b"".join(bytes((b, g, r)) for r, g, b in row)
        xor += line + b"\0" * ((4 - len(line) % 4) % 4)
    andm = b""
    for mrow in reversed(mask):
        bits = 0; line = b""
        for i, m in enumerate(mrow):
            bits = bits << 1 | m
            if i % 8 == 7: line += bytes([bits]); bits = 0
        andm += line + b"\0" * ((4 - len(line) % 4) % 4)
    head = struct.pack("<IiiHHIIiiII", 40, n, n * 2, 1, 24, 0, len(xor) + len(andm), 0, 0, 0, 0)
    return head + xor + andm

imgs = [bitmap(32), bitmap(16)]
out = struct.pack("<HHH", 0, 1, len(imgs)); off = 6 + 16 * len(imgs)
for n, b in zip((32, 16), imgs):
    out += struct.pack("<BBBBHHII", n, n, 0, 0, 1, 24, len(b), off); off += len(b)
open("TG98.ICO", "wb").write(out + b"".join(imgs))
