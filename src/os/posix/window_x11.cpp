// Ventana para Linux: X11 pelado, sin decoraciones del gestor de ventanas.
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/cursorfont.h>
#include <X11/keysym.h>
#include <spawn.h>
#include <sys/select.h>
#include <sys/wait.h>

#include <algorithm>
#include <clocale>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#include "os/window.h"

extern char** environ;

namespace {

Display* g_dpy = nullptr;
Window g_win = 0;
WindowHandler* g_handler = nullptr;
bool g_dirty = true;
bool g_running = false;
bool g_maximized = false;
int g_w = 0, g_h = 0;
GC g_gc;
Time g_last_click = 0;
XIM g_im = nullptr;
XIC g_ic = nullptr;
Cursor g_cursors[3];
int g_cursor_now = -1;

int g_timer_ms = 0;
double g_timer_next = 0;

Atom WM_DELETE, NET_WM_STATE, NET_MAX_V, NET_MAX_H, NET_MOVERESIZE;
Atom CLIPBOARD, UTF8_STRING, TARGETS, INCR, BICHO_SEL, TEXT_ATOM;

// --- Portapapeles -----------------------------------------------------------
// Lo que copiamos nosotros (somos dueños de CLIPBOARD mientras nadie más copie).
std::string g_clip;
bool g_clip_owner = false;
// Envío en partes (INCR) a otro programa que nos pidió un texto largo.
struct IncrSend {
  Window requestor;
  Atom property, target;
  size_t offset;
};
std::vector<IncrSend> g_incr_sends;
// Recepción: pedido en curso.
bool g_paste_pending = false;
bool g_paste_incr = false;
bool g_paste_tried_string = false;
std::string g_paste_buf;
size_t g_max_chunk = 0;

double now_ms() {
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

void send(WinEvent e) {
  if (g_handler) g_handler->on_event(e);
}

int mods_of(unsigned state) {
  int m = 0;
  if (state & ShiftMask) m |= KMOD_SHIFT;
  if (state & ControlMask) m |= KMOD_CTRL;
  if (state & Mod1Mask) m |= KMOD_ALT;
  return m;
}

int map_keysym(KeySym ks) {
  switch (ks) {
    case XK_Escape: return KEY_ESC;
    case XK_Return: case XK_KP_Enter: return KEY_ENTER;
    case XK_Tab: case XK_ISO_Left_Tab: return KEY_TAB;
    case XK_BackSpace: return KEY_BACKSPACE;
    case XK_Delete: case XK_KP_Delete: return KEY_DELETE;
    case XK_Left: case XK_KP_Left: return KEY_LEFT;
    case XK_Right: case XK_KP_Right: return KEY_RIGHT;
    case XK_Up: case XK_KP_Up: return KEY_UP;
    case XK_Down: case XK_KP_Down: return KEY_DOWN;
    case XK_Home: case XK_KP_Home: return KEY_HOME;
    case XK_End: case XK_KP_End: return KEY_END;
    case XK_Prior: case XK_KP_Prior: return KEY_PGUP;
    case XK_Next: case XK_KP_Next: return KEY_PGDN;
    case XK_a: case XK_A: return KEY_A;
    case XK_c: case XK_C: return KEY_C;
    case XK_v: case XK_V: return KEY_V;
    case XK_x: case XK_X: return KEY_X;
    case XK_y: case XK_Y: return KEY_Y;
    case XK_z: case XK_Z: return KEY_Z;
    case XK_F12: return KEY_F12;
    default: return KEY_NONE;
  }
}

// Direcciones de _NET_WM_MOVERESIZE.
enum { MR_TOPLEFT = 0, MR_TOP, MR_TOPRIGHT, MR_RIGHT, MR_BOTTOMRIGHT, MR_BOTTOM, MR_BOTTOMLEFT, MR_LEFT, MR_MOVE };

int edge_at(int x, int y) {
  if (g_maximized) return -1;
  bool l = x < kResizeBorder, r = x >= g_w - kResizeBorder, t = y < kResizeBorder, b = y >= g_h - kResizeBorder;
  if (t && l) return MR_TOPLEFT;
  if (t && r) return MR_TOPRIGHT;
  if (b && l) return MR_BOTTOMLEFT;
  if (b && r) return MR_BOTTOMRIGHT;
  if (l) return MR_LEFT;
  if (r) return MR_RIGHT;
  if (t) return MR_TOP;
  if (b) return MR_BOTTOM;
  return -1;
}

// Le pide al gestor de ventanas que mueva o redimensione con el mouse (como arrastrar la barra).
void start_moveresize(int root_x, int root_y, int dir) {
  XUngrabPointer(g_dpy, CurrentTime);
  XEvent ev{};
  ev.xclient.type = ClientMessage;
  ev.xclient.window = g_win;
  ev.xclient.message_type = NET_MOVERESIZE;
  ev.xclient.format = 32;
  ev.xclient.data.l[0] = root_x;
  ev.xclient.data.l[1] = root_y;
  ev.xclient.data.l[2] = dir;
  ev.xclient.data.l[3] = Button1;
  ev.xclient.data.l[4] = 1;
  XSendEvent(g_dpy, DefaultRootWindow(g_dpy), False, SubstructureRedirectMask | SubstructureNotifyMask, &ev);
  XFlush(g_dpy);
}

void paint() {
  if (!g_handler || g_w <= 0 || g_h <= 0) return;
  const Canvas& cv = g_handler->on_paint(g_w, g_h);
  XImage* img = XCreateImage(g_dpy, DefaultVisual(g_dpy, DefaultScreen(g_dpy)), 24, ZPixmap, 0,
                             (char*)cv.pixels(), cv.width(), cv.height(), 32, cv.width() * 4);
  if (img) {
    XPutImage(g_dpy, g_win, g_gc, img, 0, 0, 0, 0, cv.width(), cv.height());
    img->data = nullptr;  // el buffer es del Canvas
    XDestroyImage(img);
  }
  XFlush(g_dpy);
  g_dirty = false;
}

// --- Portapapeles: somos dueños y otro programa pide el texto -------------------------------------

void answer_selection_request(const XSelectionRequestEvent& rq) {
  XSelectionEvent ev{};
  ev.type = SelectionNotify;
  ev.requestor = rq.requestor;
  ev.selection = rq.selection;
  ev.target = rq.target;
  ev.time = rq.time;
  ev.property = None;
  Atom prop = rq.property != None ? rq.property : rq.target;  // clientes viejos mandan None

  if (rq.selection == CLIPBOARD && g_clip_owner) {
    if (rq.target == TARGETS) {
      Atom targets[] = {TARGETS, UTF8_STRING, XA_STRING, TEXT_ATOM};
      XChangeProperty(g_dpy, rq.requestor, prop, XA_ATOM, 32, PropModeReplace, (unsigned char*)targets, 4);
      ev.property = prop;
    } else if (rq.target == UTF8_STRING || rq.target == XA_STRING || rq.target == TEXT_ATOM) {
      Atom type = rq.target == TEXT_ATOM ? UTF8_STRING : rq.target;
      if (g_clip.size() <= g_max_chunk) {
        XChangeProperty(g_dpy, rq.requestor, prop, type, 8, PropModeReplace, (const unsigned char*)g_clip.data(),
                        (int)g_clip.size());
      } else {
        // Texto largo: protocolo INCR. Se anuncia el tamaño y se manda por partes cada vez que el
        // otro programa borra la propiedad.
        long size = (long)g_clip.size();
        XSelectInput(g_dpy, rq.requestor, PropertyChangeMask);
        XChangeProperty(g_dpy, rq.requestor, prop, INCR, 32, PropModeReplace, (unsigned char*)&size, 1);
        g_incr_sends.push_back({rq.requestor, prop, type, 0});
      }
      ev.property = prop;
    }
  }
  XSendEvent(g_dpy, rq.requestor, False, 0, (XEvent*)&ev);
  XFlush(g_dpy);
}

void continue_incr_send(const XPropertyEvent& pe) {
  if (pe.state != PropertyDelete) return;
  for (size_t i = 0; i < g_incr_sends.size(); ++i) {
    IncrSend& s = g_incr_sends[i];
    if (s.requestor != pe.window || s.property != pe.atom) continue;
    size_t n = std::min(g_max_chunk, g_clip.size() - std::min(s.offset, g_clip.size()));
    XChangeProperty(g_dpy, s.requestor, s.property, s.target, 8, PropModeReplace,
                    (const unsigned char*)g_clip.data() + s.offset, (int)n);
    XFlush(g_dpy);
    if (n == 0) {  // la parte vacía cierra la transferencia
      g_incr_sends.erase(g_incr_sends.begin() + i);
    } else {
      s.offset += n;
    }
    return;
  }
}

// --- Portapapeles: pedimos el texto a otro programa ------------------------------------------------

void finish_paste(bool ok) {
  WinEvent e;
  e.type = WinEvent::Paste;
  if (ok) e.text = g_paste_buf;
  g_paste_pending = g_paste_incr = false;
  g_paste_buf.clear();
  send(e);
}

void on_selection_notify(const XSelectionEvent& se) {
  if (!g_paste_pending || se.selection != CLIPBOARD) return;
  if (se.property == None) {
    // El dueño no sabe dar UTF-8: probar con STRING (Latin-1) una vez.
    if (!g_paste_tried_string) {
      g_paste_tried_string = true;
      XConvertSelection(g_dpy, CLIPBOARD, XA_STRING, BICHO_SEL, g_win, CurrentTime);
      return;
    }
    finish_paste(false);
    return;
  }
  Atom type;
  int format;
  unsigned long n, after;
  unsigned char* data = nullptr;
  XGetWindowProperty(g_dpy, g_win, BICHO_SEL, 0, 0x7FFFFFFF, True, AnyPropertyType, &type, &format, &n, &after,
                     &data);
  if (type == INCR) {
    // Viene por partes: cada PropertyNewValue trae una; la vacía es la última.
    g_paste_incr = true;
    g_paste_buf.clear();
  } else if (data) {
    if (type == XA_STRING) {
      for (unsigned long i = 0; i < n; ++i) {  // Latin-1 -> UTF-8
        unsigned char c = data[i];
        if (c < 0x80) g_paste_buf += (char)c;
        else { g_paste_buf += (char)(0xC0 | (c >> 6)); g_paste_buf += (char)(0x80 | (c & 0x3F)); }
      }
    } else {
      g_paste_buf.assign((const char*)data, n);
    }
    finish_paste(true);
  } else {
    finish_paste(false);
  }
  if (data) XFree(data);
}

void continue_incr_receive(const XPropertyEvent& pe) {
  if (!g_paste_incr || pe.window != g_win || pe.atom != BICHO_SEL || pe.state != PropertyNewValue) return;
  Atom type;
  int format;
  unsigned long n, after;
  unsigned char* data = nullptr;
  XGetWindowProperty(g_dpy, g_win, BICHO_SEL, 0, 0x7FFFFFFF, True, AnyPropertyType, &type, &format, &n, &after,
                     &data);
  if (n == 0) {
    finish_paste(true);
  } else {
    g_paste_buf.append((const char*)data, n);
  }
  if (data) XFree(data);
}

void set_cursor_shape(int c) {
  if (c == g_cursor_now) return;
  g_cursor_now = c;
  XDefineCursor(g_dpy, g_win, g_cursors[c]);
}

void handle(XEvent& ev) {
  switch (ev.type) {
    case Expose:
      if (ev.xexpose.count == 0) g_dirty = true;
      break;
    case ConfigureNotify:
      if (ev.xconfigure.width != g_w || ev.xconfigure.height != g_h) {
        g_w = ev.xconfigure.width;
        g_h = ev.xconfigure.height;
        WinEvent e;
        e.type = WinEvent::Resize;
        e.w = g_w;
        e.h = g_h;
        send(e);
        g_dirty = true;
      }
      break;
    case MotionNotify: {
      WinEvent e;
      e.type = WinEvent::MouseMove;
      e.x = ev.xmotion.x;
      e.y = ev.xmotion.y;
      e.mods = mods_of(ev.xmotion.state);
      send(e);
      break;
    }
    case LeaveNotify: {
      if (ev.xcrossing.mode != NotifyNormal) break;  // los grabs del mouse no cuentan
      WinEvent e;
      e.type = WinEvent::MouseLeave;
      send(e);
      break;
    }
    case ButtonPress:
      if (ev.xbutton.button == Button4 || ev.xbutton.button == Button5) {
        WinEvent e;
        e.type = WinEvent::Wheel;
        e.x = ev.xbutton.x;
        e.y = ev.xbutton.y;
        e.wheel = ev.xbutton.button == Button4 ? 1.0f : -1.0f;
        e.mods = mods_of(ev.xbutton.state);
        send(e);
      } else if (ev.xbutton.button == Button1) {
        int edge = edge_at(ev.xbutton.x, ev.xbutton.y);
        if (edge >= 0) {
          start_moveresize(ev.xbutton.x_root, ev.xbutton.y_root, edge);
        } else if (g_handler && g_handler->on_hittest(ev.xbutton.x, ev.xbutton.y) == HIT_CAPTION) {
          if (ev.xbutton.time - g_last_click < 400) {
            window_toggle_maximize();
            g_last_click = 0;
          } else {
            g_last_click = ev.xbutton.time;
            start_moveresize(ev.xbutton.x_root, ev.xbutton.y_root, MR_MOVE);
          }
        } else {
          WinEvent e;
          e.type = WinEvent::MouseDown;
          e.button = 1;
          e.x = ev.xbutton.x;
          e.y = ev.xbutton.y;
          e.mods = mods_of(ev.xbutton.state);
          send(e);
        }
      }
      break;
    case ButtonRelease:
      if (ev.xbutton.button == Button1) {
        WinEvent e;
        e.type = WinEvent::MouseUp;
        e.button = 1;
        e.x = ev.xbutton.x;
        e.y = ev.xbutton.y;
        e.mods = mods_of(ev.xbutton.state);
        send(e);
      }
      break;
    case KeyPress: {
      char buf[64];
      KeySym ks = 0;
      Status st = 0;
      int n;
      if (g_ic) {
        n = Xutf8LookupString(g_ic, &ev.xkey, buf, sizeof buf - 1, &ks, &st);
        if (st == XLookupNone) n = 0;
        if (st == XLookupChars) ks = 0;
      } else {
        n = XLookupString(&ev.xkey, buf, sizeof buf - 1, &ks, nullptr);
      }
      int mods = mods_of(ev.xkey.state);
      int key = map_keysym(ks);
      // Atajos y teclas especiales.
      bool special = key != KEY_NONE && (key < KEY_A || key > KEY_Z || (mods & KMOD_CTRL));
      if (special) {
        WinEvent e;
        e.type = WinEvent::KeyDown;
        e.key = key;
        e.mods = mods;
        send(e);
        break;
      }
      if (mods & KMOD_CTRL) break;
      // Texto: puede venir más de un carácter (composición).
      size_t i = 0;
      while ((int)i < n) {
        unsigned char c = (unsigned char)buf[i];
        uint32_t cp;
        int extra = c < 0x80 ? 0 : c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
        cp = extra == 0 ? c : (c & (0x3F >> extra));
        for (int k = 0; k < extra && (int)(i + 1) < n; ++k) cp = (cp << 6) | (buf[++i] & 0x3F);
        ++i;
        if (cp < 0x20 || cp == 0x7F) continue;
        WinEvent e;
        e.type = WinEvent::Char;
        e.cp = cp;
        send(e);
      }
      break;
    }
    case FocusIn:
      if (g_ic) XSetICFocus(g_ic);
      break;
    case FocusOut: {
      if (g_ic) XUnsetICFocus(g_ic);
      WinEvent e;
      e.type = WinEvent::FocusLost;
      send(e);
      break;
    }
    case SelectionRequest:
      answer_selection_request(ev.xselectionrequest);
      break;
    case SelectionClear:
      if (ev.xselectionclear.selection == CLIPBOARD) g_clip_owner = false;
      break;
    case SelectionNotify:
      on_selection_notify(ev.xselection);
      break;
    case PropertyNotify:
      continue_incr_send(ev.xproperty);
      continue_incr_receive(ev.xproperty);
      break;
    case ClientMessage:
      if ((Atom)ev.xclient.data.l[0] == WM_DELETE) g_running = false;
      break;
  }
}

}  // namespace

int window_run(WindowHandler* handler, int w, int h, const char* title_utf8) {
  g_handler = handler;
  // Necesario para que XIM componga teclas muertas (á, ñ) según el teclado del usuario.
  std::setlocale(LC_CTYPE, "");
  XSetLocaleModifiers("");

  g_dpy = XOpenDisplay(nullptr);
  if (!g_dpy) return 1;
  int scr = DefaultScreen(g_dpy);
  if (DefaultDepth(g_dpy, scr) < 24) return 2;

  int sw = DisplayWidth(g_dpy, scr), sh = DisplayHeight(g_dpy, scr);
  g_w = w;
  g_h = h;
  g_win = XCreateSimpleWindow(g_dpy, RootWindow(g_dpy, scr), (sw - w) / 2, (sh - h) / 2, w, h, 0, 0, 0);
  long mask = ExposureMask | StructureNotifyMask | PointerMotionMask | ButtonPressMask | ButtonReleaseMask |
              LeaveWindowMask | KeyPressMask | FocusChangeMask | PropertyChangeMask;

  WM_DELETE = XInternAtom(g_dpy, "WM_DELETE_WINDOW", False);
  NET_WM_STATE = XInternAtom(g_dpy, "_NET_WM_STATE", False);
  NET_MAX_V = XInternAtom(g_dpy, "_NET_WM_STATE_MAXIMIZED_VERT", False);
  NET_MAX_H = XInternAtom(g_dpy, "_NET_WM_STATE_MAXIMIZED_HORZ", False);
  NET_MOVERESIZE = XInternAtom(g_dpy, "_NET_WM_MOVERESIZE", False);
  CLIPBOARD = XInternAtom(g_dpy, "CLIPBOARD", False);
  UTF8_STRING = XInternAtom(g_dpy, "UTF8_STRING", False);
  TARGETS = XInternAtom(g_dpy, "TARGETS", False);
  INCR = XInternAtom(g_dpy, "INCR", False);
  TEXT_ATOM = XInternAtom(g_dpy, "TEXT", False);
  BICHO_SEL = XInternAtom(g_dpy, "BICHO_SEL", False);
  XSetWMProtocols(g_dpy, g_win, &WM_DELETE, 1);

  // Tamaño máximo de una propiedad de una sola vez (más grande va por INCR).
  long max_req = XExtendedMaxRequestSize(g_dpy);
  if (!max_req) max_req = XMaxRequestSize(g_dpy);
  g_max_chunk = (size_t)max_req * 4 - 1024;
  if (g_max_chunk > 256 * 1024) g_max_chunk = 256 * 1024;

  // Sin decoraciones: la barra de título la dibujamos nosotros.
  struct { unsigned long flags, functions, decorations; long input_mode; unsigned long status; } hints{2, 0, 0, 0, 0};
  Atom motif = XInternAtom(g_dpy, "_MOTIF_WM_HINTS", False);
  XChangeProperty(g_dpy, g_win, motif, motif, 32, PropModeReplace, (unsigned char*)&hints, 5);

  // Título (UTF-8) y nombre de clase.
  Atom net_name = XInternAtom(g_dpy, "_NET_WM_NAME", False);
  XChangeProperty(g_dpy, g_win, net_name, UTF8_STRING, 8, PropModeReplace, (const unsigned char*)title_utf8,
                  (int)std::strlen(title_utf8));
  XStoreName(g_dpy, g_win, title_utf8);
  XClassHint ch{(char*)"bicho", (char*)"Bicho"};
  XSetClassHint(g_dpy, g_win, &ch);

  XSizeHints* sz = XAllocSizeHints();
  sz->flags = PMinSize;
  sz->min_width = kWindowMinW;
  sz->min_height = kWindowMinH;
  XSetWMNormalHints(g_dpy, g_win, sz);
  XFree(sz);

  // Método de entrada (teclas muertas, composición).
  g_im = XOpenIM(g_dpy, nullptr, nullptr, nullptr);
  if (g_im) {
    g_ic = XCreateIC(g_im, XNInputStyle, XIMPreeditNothing | XIMStatusNothing, XNClientWindow, g_win, XNFocusWindow,
                     g_win, nullptr);
    if (g_ic) {
      long im_mask = 0;
      XGetICValues(g_ic, XNFilterEvents, &im_mask, nullptr);
      mask |= im_mask;
    }
  }
  XSelectInput(g_dpy, g_win, mask);

  g_cursors[CURSOR_ARROW] = XCreateFontCursor(g_dpy, XC_left_ptr);
  g_cursors[CURSOR_IBEAM] = XCreateFontCursor(g_dpy, XC_xterm);
  g_cursors[CURSOR_HAND] = XCreateFontCursor(g_dpy, XC_hand2);

  g_gc = XCreateGC(g_dpy, g_win, 0, nullptr);
  XMapWindow(g_dpy, g_win);

  int fd = ConnectionNumber(g_dpy);
  g_running = true;
  while (g_running) {
    if (g_dirty && !XPending(g_dpy)) paint();
    if (!XPending(g_dpy)) {
      // Esperar eventos de X o el próximo tick del timer.
      fd_set fds;
      FD_ZERO(&fds);
      FD_SET(fd, &fds);
      timeval tv, *tvp = nullptr;
      if (g_timer_ms > 0) {
        double wait = g_timer_next - now_ms();
        if (wait < 0) wait = 0;
        tv.tv_sec = (long)(wait / 1000);
        tv.tv_usec = (long)((wait - tv.tv_sec * 1000) * 1000);
        tvp = &tv;
      }
      select(fd + 1, &fds, nullptr, nullptr, tvp);
      if (g_timer_ms > 0 && now_ms() >= g_timer_next) {
        g_timer_next = now_ms() + g_timer_ms;
        WinEvent e;
        e.type = WinEvent::Timer;
        send(e);
        continue;
      }
      if (!XPending(g_dpy)) continue;
    }
    XEvent ev;
    XNextEvent(g_dpy, &ev);
    if (XFilterEvent(&ev, None)) continue;  // el método de entrada se lo quedó (tecla muerta)
    handle(ev);
  }
  if (g_ic) XDestroyIC(g_ic);
  if (g_im) XCloseIM(g_im);
  XFreeGC(g_dpy, g_gc);
  XDestroyWindow(g_dpy, g_win);
  XCloseDisplay(g_dpy);
  g_dpy = nullptr;
  return 0;
}

void window_invalidate() { g_dirty = true; }

void window_minimize() {
  if (g_dpy) XIconifyWindow(g_dpy, g_win, DefaultScreen(g_dpy));
}

void window_toggle_maximize() {
  if (!g_dpy) return;
  g_maximized = !g_maximized;
  XEvent ev{};
  ev.xclient.type = ClientMessage;
  ev.xclient.window = g_win;
  ev.xclient.message_type = NET_WM_STATE;
  ev.xclient.format = 32;
  ev.xclient.data.l[0] = 2;  // _NET_WM_STATE_TOGGLE
  ev.xclient.data.l[1] = (long)NET_MAX_V;
  ev.xclient.data.l[2] = (long)NET_MAX_H;
  ev.xclient.data.l[3] = 1;
  XSendEvent(g_dpy, DefaultRootWindow(g_dpy), False, SubstructureRedirectMask | SubstructureNotifyMask, &ev);
  XFlush(g_dpy);
}

bool window_is_maximized() { return g_maximized; }

void window_close() { g_running = false; }

void window_set_cursor(MouseCursor c) {
  if (g_dpy) set_cursor_shape((int)c);
}

void window_set_timer(int ms) {
  g_timer_ms = ms;
  g_timer_next = now_ms() + ms;
}

void clipboard_set(const std::string& utf8) {
  if (!g_dpy) return;
  g_clip = utf8;
  XSetSelectionOwner(g_dpy, CLIPBOARD, g_win, CurrentTime);
  g_clip_owner = XGetSelectionOwner(g_dpy, CLIPBOARD) == g_win;
}

void clipboard_request() {
  if (!g_dpy) return;
  if (g_clip_owner) {  // copiado por nosotros: no hace falta ir a X
    WinEvent e;
    e.type = WinEvent::Paste;
    e.text = g_clip;
    send(e);
    return;
  }
  if (XGetSelectionOwner(g_dpy, CLIPBOARD) == None) {
    WinEvent e;
    e.type = WinEvent::Paste;
    send(e);
    return;
  }
  g_paste_pending = true;
  g_paste_incr = false;
  g_paste_tried_string = false;
  g_paste_buf.clear();
  XConvertSelection(g_dpy, CLIPBOARD, UTF8_STRING, BICHO_SEL, g_win, CurrentTime);
  XFlush(g_dpy);
}

void open_url(const std::string& url) {
  pid_t pid;
  const char* argv[] = {"xdg-open", url.c_str(), nullptr};
  if (posix_spawnp(&pid, "xdg-open", nullptr, nullptr, (char* const*)argv, environ) == 0) {
    // No esperamos: xdg-open vuelve enseguida. Se recoge para no dejar zombis.
    waitpid(pid, nullptr, WNOHANG);
  }
}
