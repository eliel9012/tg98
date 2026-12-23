"""Gera TG98.ICO, BOTOES.BMP (barra de ferramentas, 20x20) e SINAIS.BMP (lista e barra de status, 16x16).

Desenho original, pixel a pixel e sem suavizar, nas 16 cores do Windows. O icone tem tambem uma versao em 256 cores.
Sem bibliotecas externas."""
import math
import struct

PAL = [(0, 0, 0), (128, 0, 0), (0, 128, 0), (128, 128, 0), (0, 0, 128), (128, 0, 128), (0, 128, 128), (192, 192, 192),
       (128, 128, 128), (255, 0, 0), (0, 255, 0), (255, 255, 0), (0, 0, 255), (255, 0, 255), (0, 255, 255), (255, 255, 255)]
K, MAROON, GREEN, OLIVE, NAVY, PURPLE, TEAL, FACE, GRAY, RED, LIME, YELLOW, BLUE, PINK, CYAN, WHITE = range(16)


class Canvas:
    def __init__(self, w, h, fill):
        self.w, self.h, self.px = w, h, [[fill] * w for _ in range(h)]

    def set(self, x, y, c):
        if 0 <= x < self.w and 0 <= y < self.h:
            self.px[y][x] = c

    def rect(self, l, t, r, b, c, border=None):
        for y in range(t, b + 1):
            for x in range(l, r + 1):
                edge = x in (l, r) or y in (t, b)
                self.set(x, y, border if border is not None and edge else c)

    def line(self, x1, y1, x2, y2, c):
        n = max(abs(x2 - x1), abs(y2 - y1), 1)
        for i in range(n + 1):
            self.set(round(x1 + (x2 - x1) * i / n), round(y1 + (y2 - y1) * i / n), c)

    def disc(self, cx, cy, r, c, border=None):
        for y in range(self.h):
            for x in range(self.w):
                d = math.hypot(x - cx, y - cy)
                if d <= r:
                    self.set(x, y, border if border is not None and d > r - 1 else c)

    def map(self, x0, y0, rows, colors):
        for y, row in enumerate(rows):
            for x, ch in enumerate(row):
                if ch != ".":
                    self.set(x0 + x, y0 + y, colors[ch])


# ---------------------------------------------------------------- barra de ferramentas

def refresh(c):
    for a in range(0, 360, 3):
        if 38 < a % 180 < 168:
            for r in (6.0, 6.8):
                c.set(round(9.5 + r * math.cos(math.radians(a))), round(9.5 - r * math.sin(math.radians(a))), GREEN)
    c.map(12, 7, ["#######", ".#####.", "..###..", "...#..."], {"#": GREEN})
    c.map(1, 9, ["...#...", "..###..", ".#####.", "#######"], {"#": GREEN})


def unread(c):
    c.rect(1, 6, 15, 16, WHITE, K)
    c.line(1, 6, 8, 12, K); c.line(15, 6, 8, 12, K)
    c.line(2, 15, 6, 11, GRAY); c.line(14, 15, 10, 11, GRAY)
    c.disc(15, 5, 3.6, RED, MAROON)
    c.set(14, 4, WHITE)


def copy(c):
    def sheet(x, y):
        c.rect(x, y, x + 9, y + 11, WHITE, K)
        for i in range(3):
            c.set(x + 9 - i, y, FACE); c.set(x + 9, y + i, FACE)
        c.line(x + 7, y, x + 9, y + 2, K); c.line(x + 7, y, x + 7, y + 2, K); c.line(x + 7, y + 2, x + 9, y + 2, K)
        for i in range(3):
            c.line(x + 2, y + 4 + 2 * i, x + 7, y + 4 + 2 * i, NAVY)
    sheet(2, 2)
    sheet(8, 6)


def smile(c):
    c.disc(9.5, 9.5, 8.2, YELLOW, K)
    for x in (7, 12):
        c.rect(x, 6, x, 8, K)
    for x, y in ((5, 11), (6, 12), (7, 13), (8, 14), (9, 14), (10, 14), (11, 14), (12, 13), (13, 12), (14, 11)):
        c.set(x, y, K)
    c.line(6, 3, 4, 5, WHITE)


def computers(c):
    def pc(x, y, screen):
        c.rect(x, y, x + 9, y + 7, FACE, K)
        c.rect(x + 2, y + 2, x + 7, y + 5, screen)
        c.rect(x, y + 8, x + 9, y + 9, GRAY, K)
        c.set(x + 3, y + 3, WHITE)
    pc(1, 1, TEAL)
    pc(9, 9, BLUE)
    c.line(5, 11, 5, 15, OLIVE); c.line(5, 15, 8, 15, OLIVE)


def about(c):
    c.rect(2, 2, 17, 13, WHITE, K)
    for x, y in ((2, 2), (17, 2), (2, 13), (17, 13)):
        c.set(x, y, FACE)
    c.map(4, 13, ["WW.", "WK.", "K.."], {"W": WHITE, "K": K})
    c.set(3, 13, K); c.set(3, 14, K); c.set(3, 15, K); c.set(4, 16, K)
    c.map(7, 4, [".####.", "##..##", "....##", "...##.", "..##..", "......", "..##.."], {"#": BLUE})


# ---------------------------------------------------------------- lista e barra de status

PERSON = ["....####....", "...#HHHH#...", "...#HHHH#...", "...#HHHH#...", "....#HH#....", "..###BB###..",
          ".#BBBBBBBB#.", "#BBBBBBBBBB#", "#BBBBBBBBBB#", "############"]


def person(c):
    c.map(2, 3, PERSON, {"#": K, "H": YELLOW, "B": BLUE})
    c.set(6, 5, WHITE)


def group(c):
    small = ["..###..", ".#HHH#.", ".#HHH#.", "..#H#..", ".#BBB#.", "#BBBBB#", "#BBBBB#", "#######"]
    c.map(0, 2, small, {"#": K, "H": YELLOW, "B": TEAL})
    c.map(9, 2, small, {"#": K, "H": YELLOW, "B": PURPLE})
    c.map(4, 6, ["..####..", ".#HHHH#.", ".#HHHH#.", "..#HH#..", ".#BBBB#.", "#BBBBBB#", "#BBBBBB#", "########"],
          {"#": K, "H": YELLOW, "B": BLUE})


def notes(c):
    c.rect(2, 2, 13, 14, YELLOW, K)
    for x in range(3, 13, 2):
        c.set(x, 1, K); c.set(x, 2, FACE); c.set(x, 3, K)
    for y in (6, 8, 10):
        c.line(4, y, 11, y, NAVY)
    c.line(4, 12, 8, 12, NAVY)


def link(c, on):
    c.rect(1, 2, 14, 11, FACE, K)
    c.rect(3, 4, 12, 9, TEAL if on else GRAY)
    c.rect(4, 12, 11, 13, GRAY, K)
    if on:
        c.set(4, 5, CYAN); c.set(5, 5, CYAN); c.set(4, 6, CYAN)
        c.disc(12, 12, 2.9, LIME, GREEN)
    else:
        for i in range(6):
            c.set(9 + i, 9 + i, RED); c.set(10 + i, 9 + i, RED); c.set(14 - i, 9 + i, RED); c.set(15 - i, 9 + i, RED)


def strip(size, painters):
    out = Canvas(size * len(painters), size, FACE)
    for i, paint in enumerate(painters):
        cell = Canvas(size, size, FACE)
        paint(cell)
        for y in range(size):
            out.px[y][i * size:(i + 1) * size] = cell.px[y]
    return out


def bmp4(c):
    rows = b""
    for row in reversed(c.px):
        line = b"".join(bytes([row[i] << 4 | (row[i + 1] if i + 1 < c.w else 0)]) for i in range(0, c.w, 2))
        rows += line + b"\0" * (-len(line) % 4)
    pal = b"".join(bytes((b, g, r, 0)) for r, g, b in PAL)
    head = struct.pack("<IiiHHIIiiII", 40, c.w, c.h, 1, 4, 0, len(rows), 0, 0, 16, 0)
    return b"BM" + struct.pack("<IHHI", 14 + 40 + 64 + len(rows), 0, 0, 14 + 40 + 64) + head + pal + rows


# ---------------------------------------------------------------- icone: aviao de papel sobre um disco azul

SKY_HI, SKY, SKY_LO, INK = (96, 196, 248), (32, 144, 224), (16, 96, 176), (0, 24, 72)
RIM_HI, RIM_LO, PAPER, FOLD, UNDER = (176, 228, 255), (8, 56, 120), (255, 255, 255), (176, 204, 232), (112, 148, 196)

# em fracoes do icone: ponta, asa esquerda, dobra, asa direita, quilha
NOSE, LEFT, MID, RIGHT, KEEL = (.86, .17), (.10, .49), (.38, .60), (.70, .82), (.40, .86)
PLANE16 = ["................",
           "................",
           ".............#..",
           "...........###..",
           ".........####...",
           ".......#####....",
           ".....####+##....",
           "..######+###....",
           "..#####+###.....",
           "....##+####.....",
           "......=####.....",
           "......==###.....",
           "......=..##.....",
           "................",
           "................",
           "................"]


def inside(poly, x, y):
    c = False
    for i in range(len(poly)):
        (x1, y1), (x2, y2) = poly[i], poly[i - 1]
        if (y1 > y) != (y2 > y) and x < (x2 - x1) * (y - y1) / (y2 - y1) + x1:
            c = not c
    return c


def plane(n):
    if n == 16:
        return [[".#+=".index(ch) for ch in row] for row in PLANE16]
    out = [[0] * n for _ in range(n)]
    for y in range(n):
        for x in range(n):
            u, v = (x + .5) / n, (y + .5) / n
            if inside([NOSE, LEFT, MID], u, v):
                out[y][x] = 1
            elif inside([NOSE, (.50, .66), RIGHT], u, v):
                out[y][x] = 1
            elif inside([NOSE, MID, KEEL], u, v):
                out[y][x] = 3
            elif inside([NOSE, KEEL, (.50, .66)], u, v):
                out[y][x] = 2
    return out


def render(n, colors):
    c, radius, pl, out = n / 2, n / 2 - .1, plane(n), []
    rim = 1.0 if n < 48 else 1.6
    for y in range(n):
        row = []
        for x in range(n):
            dx, dy = x + .5 - c, y + .5 - c
            r = math.hypot(dx, dy)
            near = any(pl[j][i] for i, j in ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)) if 0 <= i < n and 0 <= j < n)
            if pl[y][x]:
                col = (None, PAPER, FOLD, UNDER)[pl[y][x]] if colors == 256 else PAL[(0, WHITE, FACE, GRAY)[pl[y][x]]]
            elif r > radius:
                col = None
            elif near:
                col = INK if colors == 256 else PAL[NAVY]
            elif r > radius - rim:
                col = (RIM_HI if dx + dy < 0 else RIM_LO) if colors == 256 else PAL[CYAN if dx + dy < 0 else NAVY]
            elif colors == 256:                      # luz de cima, a esquerda
                k = (dx + dy) / n + .5
                a, b, k = (SKY_HI, SKY, k * 2) if k < .5 else (SKY, SKY_LO, k * 2 - 1)
                k = round(k * 8) / 8
                col = tuple(int(p + (q - p) * k) for p, q in zip(a, b))
            else:
                k = (dx + dy) / n
                col = PAL[TEAL] if k < -.32 and (x + y) % 2 else PAL[NAVY] if k > .3 and (x + y) % 2 else PAL[BLUE]
            row.append(col)
        out.append(row)
    return out


def icon_image(n, colors):
    px = render(n, colors)
    if colors == 16:
        pal, bits = PAL, 4
    else:
        pal, bits = sorted({c for row in px for c in row if c} | {(0, 0, 0)}), 8
        assert len(pal) <= 256
    index = pal.index
    full = pal + [(0, 0, 0)] * ((1 << bits) - len(pal))

    def rows(values, width):
        out = b""
        for row in reversed(values):
            acc = 0
            for v in row:
                acc = acc << width | v
            line = acc.to_bytes(n * width // 8, "big")
            out += line + b"\0" * (-len(line) % 4)
        return out
    xor = rows([[index(c) if c else 0 for c in row] for row in px], bits)
    mask = rows([[0 if c else 1 for c in row] for row in px], 1)
    head = struct.pack("<IiiHHIIiiII", 40, n, n * 2, 1, bits, 0, len(xor) + len(mask), 0, 0, 0, 0)
    return n, colors, bits, head + b"".join(bytes((b, g, r, 0)) for r, g, b in full) + xor + mask


def ico():
    images = [icon_image(n, c) for c in (16, 256) for n in (32, 16, 48)]
    out, off = struct.pack("<HHH", 0, 1, len(images)), 6 + 16 * len(images)
    for n, colors, bits, data in images:
        out += struct.pack("<BBBBHHII", n, n, colors & 255, 0, 1, bits, len(data), off)
        off += len(data)
    return out + b"".join(i[3] for i in images)


if __name__ == "__main__":
    open("TG98.ICO", "wb").write(ico())
    open("BOTOES.BMP", "wb").write(bmp4(strip(20, [refresh, unread, copy, smile, computers, about])))
    open("SINAIS.BMP", "wb").write(bmp4(strip(16, [person, group, notes, lambda c: link(c, True), lambda c: link(c, False)])))
