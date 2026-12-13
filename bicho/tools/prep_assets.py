"""Prepara los assets que se embeben en el binario. Corre dentro del contenedor (./build.sh assets).

- Material Symbols: el TTF original pesa ~10 MB. Se fija la instancia por defecto
  (wght 400, FILL 0, GRAD 0, opsz 20) y se recorta a los íconos que usa el bicho.
- Logo: del PNG de 1024x1024 del mock sale bicho.ico (16/32/48, en BMP para que XP lo lea).
"""
import os
from fontTools.ttLib import TTFont
from fontTools.varLib import instancer
from fontTools import subset
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FONTS = os.path.join(ROOT, "assets", "fonts")
OUT = os.path.join(ROOT, "assets", "gen")
os.makedirs(OUT, exist_ok=True)

# Íconos usados (nombre -> codepoint), ver assets/fonts/MaterialSymbolsOutlined.codepoints
ICONS = {
    "add": 0xE145,
    "arrow_forward": 0xE5C8,
    "album": 0xE019,
    "check": 0xE668,
    "close": 0xE5CD,
    "content_copy": 0xE14D,
    "crop_square": 0xE3C6,
    "delete": 0xE92E,
    "edit": 0xF097,
    "expand_less": 0xE5CE,
    "expand_more": 0xE5CF,
    "more_vert": 0xE5D4,
    "pause": 0xE034,
    "play_arrow": 0xE037,
    "push_pin": 0xF10D,
    "refresh": 0xE5D5,
    "remove": 0xE15B,
    "skip_next": 0xE044,
    "skip_previous": 0xE045,
    "speed": 0xE9E4,
    "mic": 0xE31D,
    "more_horiz": 0xE5D3,
    "timer": 0xE425,
    "toll": 0xE8E0,
    "volume_off": 0xE04F,
    "volume_up": 0xE050,
}


# En el mock los íconos heredan el peso del texto (la fuente es variable): los botones de la barra
# (text-title-md, 600) y el "+" de "nuevo chat" (font-bold, 700) salen más gruesos.
ICONS_HEAVY = {
    600: ["play_arrow", "pause", "skip_next", "skip_previous", "mic", "more_horiz", "volume_up", "volume_off", "arrow_forward"],
    700: ["add"],
}


def icons_font():
    src = os.path.join(FONTS, "MaterialSymbolsOutlined.ttf")
    sets = [("icons.ttf", 400, list(ICONS.values()))]
    for wght, names in ICONS_HEAVY.items():
        sets.append(("icons-%d.ttf" % wght, wght, [ICONS[n] for n in names]))
    for name, wght, cps in sets:
        dst = os.path.join(OUT, name)
        font = TTFont(src)
        font = instancer.instantiateVariableFont(font, {"FILL": 0, "GRAD": 0, "opsz": 20, "wght": wght})
        opts = subset.Options()
        opts.layout_features = []
        opts.notdef_outline = True
        opts.name_IDs = ["*"]
        sub = subset.Subsetter(opts)
        sub.populate(unicodes=cps)
        sub.subset(font)
        font.save(dst)
        print(name, os.path.getsize(dst), "bytes")


# Nunito: la fuente variable no tiene tamaño óptico, solo peso. stb_truetype no maneja fuentes variables,
# así que se genera una instancia estática por peso (cada una sirve para todos los tamaños).
NUNITO = [400, 600, 800]  # texto, semibold (lo activo, lo que suena) y extrabold (títulos, negritas, botones)


def nunito():
    src = os.path.join(FONTS, "Nunito-Variable.ttf")
    for wght in NUNITO:
        font = TTFont(src)
        inst = instancer.instantiateVariableFont(font, {"wght": wght})
        dst = os.path.join(OUT, "Nunito-%d.ttf" % wght)
        inst.save(dst)
        print(os.path.basename(dst), os.path.getsize(dst), "bytes")


def logo():
    img = Image.open(os.path.join(ROOT, "assets", "logo.png")).convert("RGBA")
    # El dibujo ocupa el medio de un fondo transparente: se recorta a un cuadrado con un margen chico,
    # si no en 16 px no se ve nada.
    l, t, r, b = img.getchannel("A").point(lambda a: 255 if a > 16 else 0).getbbox()
    side = int(max(r - l, b - t) * 1.04)
    cx, cy = (l + r) // 2, (t + b) // 2
    img = img.crop((cx - side // 2, cy - side // 2, cx - side // 2 + side, cy - side // 2 + side))
    # Todos los tamaños que piden XP y Windows 10 (barra de tareas, Explorador en cada vista, alta
    # resolución), y todos en BMP: XP no sabe leer íconos guardados como PNG (eso es de Vista en adelante).
    write_ico(img, os.path.join(OUT, "bicho.ico"), (16, 20, 24, 32, 40, 48, 64, 96, 128, 256))
    print("bicho.ico")
    # La carita del bicho al lado de las respuestas (32 px en un círculo de 40): se guarda a 64, para
    # achicarla bien.
    img.resize((64, 64), Image.LANCZOS).save(os.path.join(OUT, "bicho-64.png"), optimize=True)
    print("bicho-64.png")


def write_ico(img, path, sizes):
    # El .ico se arma a mano: el de Pillow (bitmap_format="bmp") no trae la máscara AND ni planes = 1, y
    # con un dibujo con fondo transparente el Explorador no lo muestra. Cada imagen: BITMAPINFOHEADER con
    # el alto doble, los píxeles BGRA de abajo hacia arriba y la máscara AND (1 = transparente), cada
    # renglón rellenado a 4 bytes.
    import struct
    frames = []
    for s in sizes:
        im = img.resize((s, s), Image.LANCZOS).convert("RGBA")
        px = im.load()
        xor = bytearray()
        for y in range(s - 1, -1, -1):
            for x in range(s):
                r, g, b, a = px[x, y]
                xor += bytes((b, g, r, a))
        row = ((s + 31) // 32) * 4
        mask = bytearray()
        for y in range(s - 1, -1, -1):
            bits = bytearray(row)
            for x in range(s):
                if px[x, y][3] == 0:
                    bits[x // 8] |= 0x80 >> (x % 8)
            mask += bits
        head = struct.pack("<IiiHHIIiiII", 40, s, s * 2, 1, 32, 0, len(xor) + len(mask), 0, 0, 0, 0)
        frames.append((s, head + xor + mask))
    out = struct.pack("<HHH", 0, 1, len(frames))
    offset = 6 + 16 * len(frames)
    for s, data in frames:
        out += struct.pack("<BBBBHHII", s % 256, s % 256, 0, 0, 1, 32, len(data), offset)
        offset += len(data)
    for _, data in frames:
        out += data
    with open(path, "wb") as f:
        f.write(out)


if __name__ == "__main__":
    icons_font()
    nunito()
    logo()
