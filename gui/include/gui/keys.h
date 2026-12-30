#pragma once
// Teclas y modificadores, como los manda la ventana a los widgets.

enum Key {
  KEY_NONE = 0,
  KEY_ESC, KEY_ENTER, KEY_TAB, KEY_BACKSPACE, KEY_DELETE,
  KEY_LEFT, KEY_RIGHT, KEY_UP, KEY_DOWN, KEY_HOME, KEY_END, KEY_PGUP, KEY_PGDN,
  KEY_A, KEY_C, KEY_V, KEY_X, KEY_Y, KEY_Z,  // solo interesan con Ctrl
  KEY_F12,
  KEY_SPACE,  // also comes as a character; as a key, for a button with the keyboard on it
};

enum Mods { KMOD_SHIFT = 1, KMOD_CTRL = 2, KMOD_ALT = 4 };
