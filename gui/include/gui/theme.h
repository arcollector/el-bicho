#pragma once
#include <cstdint>

#include "gui/canvas.h"

// Roles de color con los que dibujan los widgets. Los valores los pone el programa (el bicho: la
// paleta crema y marrón, ver plan.md, sección 1, "Temas: claro y oscuro").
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
  Color accent_bg;   // fondo de lo resaltado en acento (el tema que suena, la opción elegida)
  Color accent_fg;   // texto sobre accent_bg
  Color on_accent;   // texto e íconos sobre el acento lleno (botones)
  Color raised;      // cajas sobre el fondo: burbujas, el campo del chat
  uint8_t text_lut[256];  // corrección de cobertura del texto ("gamma"), distinta en claro y oscuro
};

