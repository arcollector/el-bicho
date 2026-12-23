"""Prepara los assets que se embeben en el binario. Corre dentro del contenedor (./build.sh assets).

- Material Symbols: el TTF original pesa ~10 MB. Se fija la instancia por defecto
  (wght 400, FILL 0, GRAD 0, opsz 20) y se recorta a los íconos que usa el bicho.
- Logo: del PNG de 1024x1024 del mock sale bicho.ico (16/32/48, en BMP para que XP lo lea).
"""
import os
import sys
from fontTools.ttLib import TTFont
from fontTools.varLib import instancer
from fontTools import subset
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FONTS = os.path.join(ROOT, "assets", "fonts")
OUT = os.path.join(ROOT, "assets", "gen")
os.makedirs(OUT, exist_ok=True)

# Íconos usados (nombre -> codepoint), los códigos están en fonts.google.com/icons
ICONS = {
    "add": 0xE145,
    "arrow_forward": 0xE5C8,
    "check": 0xE668,
    "chevron_left": 0xE5CB,
    "chevron_right": 0xE5CC,
    "close": 0xE5CD,
    "content_copy": 0xE14D,
    "delete": 0xE92E,
    "edit": 0xF097,
    "expand_less": 0xE5CE,
    "expand_more": 0xE5CF,
    "more_vert": 0xE5D4,
    "pause": 0xE034,
    "playlist_add": 0xE03B,
    "library_music": 0xE030,
    "play_arrow": 0xE037,
    "push_pin": 0xF10D,
    "refresh": 0xE5D5,
    "skip_next": 0xE044,
    "skip_previous": 0xE045,
    "speed": 0xE9E4,
    "mic": 0xE31D,
    "more_horiz": 0xE5D3,
    "timer": 0xE425,
    "toll": 0xE8E0,
    "volume_off": 0xE04F,
    "volume_up": 0xE050,
    "warning": 0xE002,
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


BLACK_THRESH = int(os.environ.get("BLACK_THRESH", "6"))


def baila(frames_dir):
    # BiCHO dancing while it thinks, from bicho/mockups/thinking.mp4. Frames come from ffmpeg
    # (not in the Docker image): ffmpeg -i thinking.mp4 frames/%03d.png, keep only 007-046 (the video jumps
    # between 074 and 075 and from 150 back to 001; 046 -> 007 is as smooth as two neighbor frames); then
    # python3 prep_assets.py baila frames
    # The background (white or black, whatever the corners are) is removed only where it touches the edges
    # (flood fill from outside), so the highlights and dark parts inside stay: the drawing has an outline.
    from PIL import ImageDraw, ImageChops
    files = sorted(f for f in os.listdir(frames_dir) if f.endswith(".png"))
    frames = []
    for f in files:
        im = Image.open(os.path.join(frames_dir, f)).convert("RGB")
        w, h = im.size
        mark = im.copy()
        key = (255, 0, 255)
        for x, y in [(0, 0), (w - 1, 0), (0, h - 1), (w - 1, h - 1), (w // 2, 0), (w // 2, h - 1), (0, h // 2), (w - 1, h // 2)]:
            px = mark.getpixel((x, y))
            if px == key:
                continue
            if min(px) > 200:
                ImageDraw.floodfill(mark, (x, y), key, thresh=60)
            elif max(px) < 8:
                # Black: the headphones are almost black too, so barely any tolerance.
                ImageDraw.floodfill(mark, (x, y), key, thresh=BLACK_THRESH)
        bg = ImageChops.difference(mark, Image.new("RGB", mark.size, key)).convert("L").point(lambda v: 255 if v < 8 else 0)
        alpha = ImageChops.invert(bg)
        rgba = im.convert("RGBA")
        rgba.putalpha(alpha)
        frames.append(rgba)
    # One crop for every frame (square, small margin, like the logo).
    box = None
    for fr in frames:
        b = fr.getchannel("A").getbbox()
        box = b if box is None else (min(box[0], b[0]), min(box[1], b[1]), max(box[2], b[2]), max(box[3], b[3]))
    l, t, r, b = box
    side = int(max(r - l, b - t) * 1.04)
    cx, cy = (l + r) // 2, (t + b) // 2
    crop = (cx - side // 2, cy - side // 2, cx - side // 2 + side, cy - side // 2 + side)
    # A sheet of 48 px frames (drawn at 32), 12 per row. Scaled with premultiplied alpha, or the
    # removed background leaves a halo.
    cols, size = 12, 48
    rows = (len(frames) + cols - 1) // cols
    sheet = Image.new("RGBA", (cols * size, rows * size), (0, 0, 0, 0))
    for i, fr in enumerate(frames):
        small = fr.crop(crop).convert("RGBa").resize((size, size), Image.LANCZOS).convert("RGBA")
        sheet.paste(small, ((i % cols) * size, (i // cols) * size))
    sheet.save(os.path.join(OUT, "bicho-baila.png"), optimize=True)
    print("bicho-baila.png", len(frames), "frames")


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
    if len(sys.argv) == 3 and sys.argv[1] == "baila":
        baila(sys.argv[2])
        sys.exit(0)
    icons_font()
    nunito()
    logo()
