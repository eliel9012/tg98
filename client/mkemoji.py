"""Gera EMOJI.BMP (8 bits, fundo preto), EMOJIM.BMP (máscara 1 bit: branco = transparente) e EMOJI.H
a partir de ../gateway/emoji.txt e das imagens Twemoji 72x72 (CC-BY 4.0) numa pasta: um <nome>.png por emoji.

    python3 mkemoji.py /caminho/das/pngs

Precisa do Pillow. As imagens prontas (BMP e .H) ficam no repositório, então só é preciso rodar
isto para mudar a lista de emojis.
"""
import os
import sys

from PIL import Image

SIZE, COLS = 16, 16
HERE = os.path.dirname(os.path.abspath(__file__))
pngdir = sys.argv[1]
names = []
for line in open(os.path.join(HERE, "..", "gateway", "emoji.txt"), encoding="utf-8"):
    if line.startswith("#") or "\t" not in line:
        continue
    names.append(line.rstrip("\n").split("\t")[1])

rows = (len(names) + COLS - 1) // COLS
color = Image.new("RGB", (COLS * SIZE, rows * SIZE), (0, 0, 0))
opaque = Image.new("L", color.size, 0)
for i, name in enumerate(names):
    im = Image.open(os.path.join(pngdir, name + ".png")).convert("RGBA").resize((SIZE, SIZE), Image.LANCZOS)
    x, y = (i % COLS) * SIZE, (i // COLS) * SIZE
    px = im.load()
    for v in range(SIZE):
        for u in range(SIZE):
            r, g, b, a = px[u, v]
            if a >= 100:
                # borda semitransparente: mistura com um cinza claro (fundo típico dos balões)
                k = a / 255
                c = tuple(int(ch * k + 244 * (1 - k)) for ch in (r, g, b))
                if c == (0, 0, 0):
                    c = (1, 1, 1)
                color.putpixel((x + u, y + v), c)
                opaque.putpixel((x + u, y + v), 255)

pal = color.quantize(colors=255, method=Image.Quantize.MEDIANCUT)
palette = pal.getpalette()[:255 * 3] + [0, 0, 0]
pal.putpalette(palette)
data = pal.load()
op = opaque.load()
for v in range(color.size[1]):
    for u in range(color.size[0]):
        if not op[u, v]:
            data[u, v] = 255
pal.save(os.path.join(HERE, "EMOJI.BMP"))
opaque.point(lambda a: 0 if a else 255).convert("1").save(os.path.join(HERE, "EMOJIM.BMP"))

with open(os.path.join(HERE, "EMOJI.H"), "w", newline="\r\n") as f:
    f.write("/* Gerado por mkemoji.py a partir de gateway/emoji.txt. Nao edite. */\n")
    f.write("#define EMOJI_N %d\n#define EMOJI_COLS %d\n#define EMOJI_SIZE %d\n" % (len(names), COLS, SIZE))
    f.write("static const char *EMOJI_NAME[EMOJI_N] = {\n")
    for i in range(0, len(names), 8):
        f.write("    " + " ".join('"%s",' % n for n in names[i:i + 8]) + "\n")
    f.write("};\n")
print(len(names), "emojis,", color.size)
