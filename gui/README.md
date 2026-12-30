# gui

Librería de widgets propia. Dibuja todo sobre un lienzo de píxeles: texto con fuentes TrueType, campos de texto editables, botones, pestañas y barras de progreso. Trae también la ventana (Win32 y X11). Salió de BiCHO ([`../bicho`](../bicho)) para reusarla en otros programas.

- Windows XP o más nuevo: `gui.dll`. Importa de `kernel32`, `msvcrt`, `user32`, `gdi32` y `shell32`.
- Linux: `libgui.so`. Usa la libstdc++ del sistema, la misma que el programa (con una copia en cada uno, el g++ de CentOS 7 rompe al liberar textos). No pide libX11: la carga recién al abrir una ventana, así un programa de consola que usa la librería para dibujar a imagen anda en una máquina sin pantalla.

## Qué trae

| Header (`include/gui/`) | Qué es |
|---|---|
| `canvas.h` | Lienzo de píxeles: rectángulos, máscaras (glifos), anillos y recortes. `Color` es `0xRRGGBB`. |
| `font.h` | Fuentes TrueType (stb_truetype) con caché de glifos y fuente de reserva. Se cargan desde los bytes del `.ttf`. |
| `text.h` | `TextStyle` (fuente, tamaño, interlineado), medir, dibujar y recortar texto con "…". |
| `image.h` | Imágenes (stb_image): cargar, escalar. |
| `rich_text.h` | Texto con formato (negrita, código, links), corte de líneas y selección. |
| `textedit.h` | Campo de texto editable de una o varias líneas: caret, selección, deshacer, portapapeles. |
| `keys.h` | Teclas y modificadores que la ventana le pasa al campo de texto. |
| `theme.h` | Roles de color (`Theme`): fondo, texto, acento, error, selección... Los valores los pone el programa. |
| `widgets.h` | Los widgets y las zonas clickeables (ver abajo). |
| `window.h` | La ventana con el marco del sistema: eventos de mouse y teclado, timer, cursor, portapapeles, abrir links. `window_run(handler, spec)` la abre y vuelve al cerrarse. |

## Cómo se usa

Los widgets se dibujan en cada cuadro. Cada uno deja su zona clickeable con un número que elige el programa. El programa guarda su propio estado (qué opción está elegida, qué campo tiene el foco) y, con la zona que quedó bajo el mouse, sabe qué se clickeó.

```cpp
#include "gui/widgets.h"

enum { Z_GO = 1, Z_FOLDER = 2, Z_MODES = 10 };

Zones zones;   // vive mientras viva la ventana
TextEdit folder;

void draw(Canvas& cv, const Theme& th, int hover) {
  zones.clear();
  Gui g{cv, th, zones, hover};
  g.text(body, 24, 24, "folder:", th.text2);
  g.field(folder, Z_FOLDER, 90, 24, 300, /*focused*/ true, /*caret_on*/ true);
  g.action(mono, icons, 600, 24, "escanear", 0, ICON_REFRESH, Z_GO);       // "escanear ⟳"
  g.modes(mono, 24, 80, {"todo el disco", "una carpeta"}, mode, false, Z_MODES);
  g.progress(24, 100, 560, 4, 0.54f);
}

// Al hacer clic en (x, y):
switch (zones.hit(x, y)) {
  case Z_GO: start(); break;
  ...
}
```

Widgets de `Gui` (en `widgets.h`):

- `text`, `tracked`: texto en una caja de línea; `tracked`, en mayúsculas con espacio entre letras.
- `icon`, `icon_centered`: un carácter de una fuente de íconos (por ejemplo, Material Symbols).
- `hline`, `vline`: rayas de 1 px.
- `modes`: opciones "a / b / c", con la elegida en acento y subrayada.
- `field`: un `TextEdit` con su zona.
- `action`: botón de texto "✓ texto ⟳", con íconos opcionales antes y después.
- `progress`: barra de progreso.

`Zones` guarda las zonas del cuadro: `hit(x, y)` da la de arriba de todo; `clip(desde, vista)` saca las que quedaron fuera de una parte con scroll.

Tab entre campos y botones: `field`, `modes`, `action` y `button_zone` anotan cada uno como parada de Tab, en el orden en que se dibujó, aunque después quede fuera de la vista. `next_stop(actual, para_atrás, desde, hasta, filtro)` da la siguiente o la anterior (y da la vuelta; `desde`/`hasta` con `stop_count()` limitan a una parte de la ventana), `stop(id)` dónde se dibujó entera, y `scroll_to_show(rect, vista, margen)` cuánto mover el scroll para que se vea. Con `Gui::focus` en un botón, se dibuja un borde en acento alrededor. El programa decide qué hacer al cambiar de parada (por ejemplo, guardar) y con Espacio o Enter sobre un botón (lo mismo que un clic).

## Lo que no está (todavía)

- **Widgets que pide un IDE:** barra de menú, barras de scroll, divisores entre paneles, lista con selección y editor de código.
- **Windows 3.1 (16 bits).** La idea es usar este framework para un IDE con IA que corra en Windows 3.1 de verdad. El mínimo sería Windows 3.11 para Trabajo en Grupo, en modo 386 mejorado, por el TCP/IP de Microsoft. Para eso hay que reescribirlo:
  - Compilador: Open Watcom 2.0, modelo de memoria "large", que no entiende C++17. El código tiene que ser un C++ austero que compile igual con Open Watcom, MinGW y gcc: sin STL pesada, sin excepciones ni RTTI, con su propio string y arrays.
  - Dibujo: en 16 bits no entra un lienzo propio a pantalla completa ni las fuentes TrueType embebidas. Hace falta una capa de "pintor" (rectángulo, línea, texto, medir texto, copiar imagen) con una versión GDI para Windows 3.1 y el lienzo actual para XP y Linux.
  - Memoria: en 16 bits ningún bloque pasa de 64 KB, así que el editor de código guarda el texto en pedazos.
  - Red: Winsock 1.1. HTTPS adentro de un programa de 16 bits es caro; probablemente haga falta un proxy en la red local o un LLM local por HTTP.

## Compilar

Desde la raíz del monorepo, junto con el bicho (ver [../README.md](../README.md)), o sola:

```
cmake -S gui -B out/gui -G Ninja
cmake --build out/gui
```

## Licencias

Usa stb_truetype, stb_image y stb_image_write (dominio público o MIT), que vienen en `third_party/stb`.

## El catálogo (`gui-demo`)

Como un Storybook: cada widget en todos sus estados, y los que dicen "probalo" andan de verdad. Abajo se ve lo último que pasó. Está en [`demo/main.cpp`](demo/main.cpp); usa las fuentes y el tema del bicho, y no va en los paquetes.

```
./build.sh demo                        # out/xp/gui-demo.exe y out/linux/gui-demo
gui-demo                               # la ventana
gui-demo --png CARPETA                 # cada página a un PNG
gui-demo --check CARPETA               # las dibuja de nuevo y dice cuáles cambiaron (sale con 1)
```

Antes de tocar un widget, `--png`; después, `--check`. Las fotos de Windows y las de Linux difieren en unos pocos píxeles (redondeo): cada sistema se compara con las suyas.
