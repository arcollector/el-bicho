#pragma once
#include <cstdint>
#include <string>

#include "ui/canvas.h"

// Ventana con el marco nativo del sistema (título, minimizar, maximizar, cerrar); adentro dibuja el programa.
// Una implementación por sistema: win32/window_win32.cpp (XP) y posix/window_x11.cpp (Linux).

enum Key {
  KEY_NONE = 0,
  KEY_ESC, KEY_ENTER, KEY_TAB, KEY_BACKSPACE, KEY_DELETE,
  KEY_LEFT, KEY_RIGHT, KEY_UP, KEY_DOWN, KEY_HOME, KEY_END, KEY_PGUP, KEY_PGDN,
  KEY_A, KEY_C, KEY_V, KEY_X, KEY_Y, KEY_Z,  // solo interesan con Ctrl
  KEY_F12,
};

enum Mods { KMOD_SHIFT = 1, KMOD_CTRL = 2, KMOD_ALT = 4 };

struct WinEvent {
  enum Type {
    MouseMove, MouseDown, MouseUp, MouseLeave, Wheel,
    KeyDown,     // tecla especial o atajo (key + mods)
    Char,        // carácter escrito, ya compuesto (acentos, ñ): cp
    Paste,       // llegó el texto del portapapeles pedido con clipboard_request(): text
    Timer,       // tick del timer de window_set_timer
    FocusLost,
    Resize,
    Wake,        // otro hilo llamó a window_wake() (p. ej. el escáner avanzó)
  } type = MouseMove;
  int x = 0, y = 0;   // posición del mouse, en píxeles de la ventana
  int button = 0;     // 1 = izquierdo
  int mods = 0;
  int key = KEY_NONE;
  uint32_t cp = 0;
  float wheel = 0;    // muescas: positivo = hacia arriba
  int w = 0, h = 0;   // tamaño nuevo (Resize)
  std::string text;   // Paste
};

enum MouseCursor { CURSOR_ARROW, CURSOR_IBEAM, CURSOR_HAND };

class WindowHandler {
 public:
  virtual ~WindowHandler() = default;
  virtual void on_event(const WinEvent& e) = 0;
  // Dibuja el cuadro completo para el tamaño dado y devuelve el buffer a mostrar.
  virtual const Canvas& on_paint(int w, int h) = 0;
};

// Abre la ventana y procesa eventos hasta que se cierre. Devuelve el código de salida.
int window_run(WindowHandler* handler, int w, int h, const char* title_utf8);

void window_invalidate();       // pedir que se redibuje
void window_close();
// Pide al sistema la barra de título oscura (Windows 10 1809+, GNOME/GTK). En XP no hace nada.
void window_set_dark(bool dark);
void window_set_cursor(MouseCursor c);
// Timer periódico (un solo timer por ventana). 0 lo apaga.
void window_set_timer(int ms);
// Despierta el bucle de la ventana desde otro hilo: llega un evento Wake al hilo de la ventana.
// Es lo único de esta interfaz que se puede llamar desde otro hilo.
void window_wake();

// Portapapeles. Copiar es inmediato; pegar llega después como evento Paste
// (en X11 el texto lo manda el otro programa, y puede tardar).
void clipboard_set(const std::string& utf8);
void clipboard_request();

// Abre un link externo en el navegador.
void open_url(const std::string& url);

// Tamaño mínimo del área de adentro (el mock no entra en menos). El marco del sistema va aparte.
constexpr int kWindowMinW = 760, kWindowMinH = 484;
