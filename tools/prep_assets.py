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
    "album": 0xE019,
    "check": 0xE668,
    "close": 0xE5CD,
    "content_copy": 0xE14D,
    "crop_square": 0xE3C6,
    "delete": 0xE92E,
    "edit": 0xF097,
    "expand_less": 0xE5CE,
    "expand_more": 0xE5CF,
    "pause": 0xE034,
    "play_arrow": 0xE037,
    "refresh": 0xE5D5,
    "remove": 0xE15B,
    "skip_next": 0xE044,
    "skip_previous": 0xE045,
    "speed": 0xE9E4,
    "toll": 0xE8E0,
}


# En el mock los íconos heredan el peso del texto (la fuente es variable): los botones de la barra
# (text-title-md, 600) y el "+" de "nuevo chat" (font-bold, 700) salen más gruesos.
ICONS_HEAVY = {
    600: ["play_arrow", "pause", "skip_next", "skip_previous"],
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


# DM Sans: el navegador usa la fuente variable con tamaño óptico automático (opsz = font-size).
# stb_truetype no maneja fuentes variables, así que se genera una instancia estática por token.
DMSANS = [  # (tamaño = opsz, peso)
    (12, 400),  # body-sm
    (12, 500),  # body-sm medium (chat o pantalla activa)
    (12, 700),  # body-sm en negrita ("nuevo chat")
    (14, 400),  # body-md
    (14, 700),  # body-md en negrita (markup **...** en las respuestas)
    (16, 400),  # body-lg
    (16, 700),  # body-lg en negrita
    (18, 700),  # title-lg
]


def dmsans():
    src = os.path.join(FONTS, "DMSans-Variable.ttf")
    for size, wght in DMSANS:
        font = TTFont(src)
        inst = instancer.instantiateVariableFont(font, {"opsz": size, "wght": wght})
        dst = os.path.join(OUT, "DMSans-%d-%d.ttf" % (size, wght))
        inst.save(dst)
        print(os.path.basename(dst), os.path.getsize(dst), "bytes")


def logo():
    img = Image.open(os.path.join(ROOT, "assets", "logo.png")).convert("RGBA")
    # XP no sabe leer íconos guardados como PNG (eso es de Vista en adelante): van en BMP.
    img.save(os.path.join(OUT, "bicho.ico"), sizes=[(16, 16), (32, 32), (48, 48)], bitmap_format="bmp")
    print("bicho.ico")


if __name__ == "__main__":
    icons_font()
    dmsans()
    logo()
