#pragma once
#include <string>

#include "gui/window.h"

// Una ventanita aparte de la principal, sin marco y con las esquinas redondeadas (el widget del
// escritorio). Va en el mismo hilo que window_run y se abre con la principal ya abierta. No aparece en
// la barra de tareas ni le saca el foco a lo que estás usando. Solo Windows (XP en adelante); en Linux
// popup_open devuelve false.

enum class PopupLayer {
  Desktop,  // al fondo, detrás de todas las ventanas
  Top,      // siempre arriba de todo
};

struct PopupSpec {
  int w = 380, h = 60;
  int x = 0, y = 0;
  bool has_pos = false;  // false: abajo a la derecha del área de trabajo
  float radius = 16;     // esquinas
  PopupLayer layer = PopupLayer::Desktop;
  std::string app_id = "gui-popup";
};

// Le llegan MouseMove, MouseDown, MouseUp, MouseLeave y Wheel. on_paint dibuja la ventanita entera.
bool popup_open(WindowHandler* handler, const PopupSpec& spec);
void popup_close();
bool popup_is_open();
void popup_invalidate();
void popup_set_layer(PopupLayer layer);
void popup_set_cursor(MouseCursor c);
// Desde un MouseDown: la ventanita sigue al mouse hasta que se suelta el botón.
void popup_begin_drag();
// Dónde está (pantalla). false si no está abierta.
bool popup_pos(int* x, int* y);
