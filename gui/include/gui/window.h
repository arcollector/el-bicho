#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "gui/canvas.h"
#include "gui/keys.h"

// Ventana con el marco nativo del sistema (título, minimizar, maximizar, cerrar); adentro dibuja el programa.
// En Windows 10 en adelante también puede ir sin la barra de título (WindowSpec::own_title).
// Una implementación por sistema: window_win32.cpp (XP en adelante) y window_x11.cpp (Linux). En Linux
// libX11 se carga recién al abrir la ventana: un programa que no abre ninguna anda sin escritorio.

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
    ThumbButton, // clic en un botón de la miniatura de la barra de tareas: su id en `button`
    HotButtonDown, // el botón de window_set_hot_button, apretado (aunque la ventana no esté adelante)
    HotButtonUp,   // y soltado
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

// Con la barra de título propia (WindowSpec::own_title), qué es cada punto: lo de adentro, la franja que
// arrastra la ventana (doble clic: maximiza), o el botón de maximizar (Windows 11 muestra ahí sus diseños).
enum WindowHit { HIT_CLIENT, HIT_TITLE, HIT_MAXIMIZE };

enum MouseCursor { CURSOR_ARROW, CURSOR_IBEAM, CURSOR_HAND };

class WindowHandler {
 public:
  virtual ~WindowHandler() = default;
  virtual void on_event(const WinEvent& e) = 0;
  // Dibuja el cuadro completo para el tamaño dado y devuelve el buffer a mostrar.
  virtual const Canvas& on_paint(int w, int h) = 0;
  virtual WindowHit on_hit(int x, int y) { (void)x, (void)y; return HIT_CLIENT; }
};

// Dónde está la ventana: el rectángulo de afuera (con el marco) cuando no está maximizada, y si lo está.
// En Windows, en las coordenadas de GetWindowPlacement. w = 0: no se sabe.
struct WindowPlace {
  int x = 0, y = 0, w = 0, h = 0;
  bool maximized = false;
};

struct WindowSpec {
  int w = 800, h = 600;        // el área de adentro (el marco del sistema va aparte)
  int min_w = 0, min_h = 0;    // tamaño mínimo del área de adentro
  std::string title;           // UTF-8
  std::string app_id = "gui";  // clase de la ventana: WM_CLASS en X11, la clase de Win32
  // Sin la barra de título del sistema: el programa dibuja hasta arriba, con sus botones, y dice en on_hit de
  // dónde se arrastra. Solo Windows 10 en adelante (window_own_title() dice si quedó así).
  bool own_title = false;
  WindowPlace place;           // dónde quedó la última vez (w = 0: centrada, de w x h). Solo Windows
  bool minimized = false;      // abrir minimizada (en la barra de tareas), sin robar el foco
};

// Abre la ventana y procesa eventos hasta que se cierre. Devuelve el código de salida; en Linux, 1
// si no hay pantalla o no está libX11 (`error` dice cuál).
int window_run(WindowHandler* handler, const WindowSpec& spec, std::string* error = nullptr);

// Dónde está la ventana; después de cerrarse, dónde estaba al cerrarse. En Linux, w = 0.
WindowPlace window_place();
void window_invalidate();       // pedir que se redibuje
// Solo un pedazo (el CD que gira): si nada más pidió redibujarse, window_paint_rect() lo dice en on_paint.
void window_invalidate_rect(int x, int y, int w, int h);
// Durante on_paint: lo que hay que redibujar. w = 0: todo.
void window_paint_rect(int* x, int* y, int* w, int* h);
void window_close();
bool window_own_title();        // está sin la barra del sistema
void window_minimize();
void window_toggle_maximize();
bool window_maximized();
// Trae la ventana adelante (y la restaura si estaba minimizada).
void window_raise();
// El cuadro del sistema para elegir una carpeta, abierto en `start` (UTF-8). true si se eligió una
// (`out`). En Linux no hay: devuelve false.
bool window_pick_folder(const std::string& title, const std::string& start, std::string* out);
// Pide al sistema la barra de título oscura (Windows 10 1809+, GNOME/GTK). En XP no hace nada.
void window_set_dark(bool dark);
// Colores de la barra de título (0xRRGGBB): fondo, texto y borde. Solo Windows 11; en Windows 10, XP
// y Linux no hace nada.
void window_set_title_colors(uint32_t bg, uint32_t text, uint32_t border);
void window_set_cursor(MouseCursor c);
// Botones en la miniatura de la ventana en la barra de tareas (como los de Winamp): Windows 7 en
// adelante; en XP, Vista y Linux no hace nada. Cada ícono, RGBA de window_thumb_icon_size() de lado. La
// primera vez fija cuántos botones hay; después se pueden cambiar sus íconos, no la cantidad.
struct ThumbButton {
  int id = 0;
  Image icon;
  std::string tip;  // UTF-8
};
void window_set_thumb_buttons(const std::vector<ThumbButton>& buttons);
// Un botón del mouse que avisa aunque la ventana no esté adelante (para "mantener apretado para
// hablar"): 0 = ninguno, 8 = atrás y 9 = adelante (los del costado), 2 = la ruedita. Mientras está
// asignado, en los otros programas ese botón no hace nada. Llegan HotButtonDown / HotButtonUp.
void window_set_hot_button(int button);
int window_thumb_icon_size();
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

