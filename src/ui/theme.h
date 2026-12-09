#pragma once
#include <cstdint>

#include "ui/canvas.h"

// Roles de color del mock (ver plan.md, sección 1, "Temas: claro y oscuro"). Desde la fase 7,
// la paleta crema y marrón de mockups/el_bicho_leyendo_tu_hdd.html.
struct Theme {
  const char* name;
  Color bg;          // fondo del contenido
  Color sidebar;     // columna izquierda y barra de título
  Color hover;       // hover de botones, barra de progreso vacía
  Color line;        // bordes de 1 px
  Color text;        // texto principal
  Color text2;       // texto secundario
  Color accent;      // links activos, progreso
  Color close_bg;    // hover del botón cerrar
  Color close_fg;
  Color error;
  Color selection;   // fondo del texto seleccionado (fase 2)
  Color bar_bg;      // barra de reproducción
  Color bar_fg;
  Color bar_line;
  Color disc_line;   // borde del CD de la barra
  uint8_t text_lut[256];  // corrección de cobertura del texto ("gamma"), distinta en claro y oscuro
};

const Theme& theme_light();
const Theme& theme_dark();
