#pragma once
#include "gui/canvas.h"

// Una imagen pegada arriba de todo en el escritorio (las letras del tema, por ejemplo): con transparencia
// por píxel, no toma el foco, no aparece en la barra de tareas y los clics pasan a lo de abajo. Va en el
// mismo hilo que window_run. Solo Windows (XP en adelante); en Linux overlay_show devuelve false.

// Muestra `img` (RGBA, alfa sin premultiplicar) con la esquina de arriba a la izquierda en (x, y) de la
// pantalla. Si ya está a la vista, la cambia (y la mueve).
bool overlay_show(const Image& img, int x, int y);
void overlay_hide();
bool overlay_visible();

// El área de trabajo del monitor principal (la pantalla sin la barra de tareas). En Linux, la pantalla
// entera si hay una ventana abierta; si no, 1920 x 1080.
Rect screen_work_area();

// Lo mismo dibujado sobre negro y sobre blanco da el color y la transparencia de cada píxel: así se
// arma la imagen del overlay con lo que ya dibuja Canvas (que no tiene alfa). Mismo tamaño las dos.
Image image_from_black_white(const Canvas& on_black, const Canvas& on_white);
