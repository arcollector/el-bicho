// Ventana para Windows XP en adelante: Win32 + GDI. Lo de Vista en adelante (barra oscura, botones en la
// barra de tareas) se carga a mano y en XP no hace nada.
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <shlobj.h>
#include <ole2.h>

#include <string>

#include "gui/popup.h"
#include "gui/window.h"
#include "utf16.h"

#ifndef WM_MOUSEWHEEL
#define WM_MOUSEWHEEL 0x020A
#endif

namespace {

int g_min_w = 0, g_min_h = 0;

HWND g_hwnd = nullptr;
WindowHandler* g_handler = nullptr;
bool g_tracking_leave = false;
HCURSOR g_cursor = nullptr;
wchar_t g_high_surrogate = 0;
bool g_dark = false;
bool g_title_colors = false;
DWORD g_title[3];  // COLORREF: fondo, texto, borde
void apply_title_colors();
// Los botones de la miniatura en la barra de tareas (ITaskbarList3, Windows 7+).
std::vector<ThumbButton> g_thumbs;
UINT g_taskbar_created = 0;  // el mensaje "TaskbarButtonCreated": recién ahí se pueden agregar
bool g_taskbar_ready = false, g_thumbs_added = false;
void apply_thumbs();
WindowPlace g_place;  // dónde estaba al cerrarse

WindowPlace read_place(HWND hwnd) {
  WindowPlace p;
  WINDOWPLACEMENT wp{};
  wp.length = sizeof(wp);
  if (!GetWindowPlacement(hwnd, &wp)) return p;
  const RECT& r = wp.rcNormalPosition;
  p.x = r.left;
  p.y = r.top;
  p.w = r.right - r.left;
  p.h = r.bottom - r.top;
  p.maximized = wp.showCmd == SW_SHOWMAXIMIZED || (wp.showCmd == SW_SHOWMINIMIZED && (wp.flags & WPF_RESTORETOMAXIMIZED));
  return p;
}
const DWORD kStyle = WS_OVERLAPPEDWINDOW;
const DWORD kExStyle = WS_EX_APPWINDOW;
bool g_own_title = false;  // sin la barra del sistema (Windows 10 en adelante)

// GetVersionEx miente desde Windows 8.1 si el .exe no tiene manifiesto: se le pregunta a ntdll.
bool windows_10() {
  typedef LONG(WINAPI * GetVer)(OSVERSIONINFOW*);
  HMODULE nt = GetModuleHandleW(L"ntdll.dll");
  GetVer get = nt ? (GetVer)(void*)GetProcAddress(nt, "RtlGetVersion") : nullptr;
  OSVERSIONINFOW v{};
  v.dwOSVersionInfoSize = sizeof(v);
  return get && get(&v) == 0 && v.dwMajorVersion >= 10;
}

// El alto del borde de arriba (con el relleno de Vista en adelante): para estirar la ventana, y lo que sobra
// fuera de la pantalla cuando está maximizada.
int top_frame() { return GetSystemMetrics(SM_CYSIZEFRAME) + GetSystemMetrics(92 /* SM_CXPADDEDBORDER */); }

// De w x h de adentro al rectángulo de afuera.
void outer_rect(RECT* r) {
  AdjustWindowRectEx(r, WS_OVERLAPPEDWINDOW, FALSE, WS_EX_APPWINDOW);
  if (g_own_title) r->top = 0;
}

// Si la barra de tareas de ese monitor se esconde sola contra `edge`.
bool autohide_taskbar(HWND hwnd, UINT edge) {
  MONITORINFO mi{};
  mi.cbSize = sizeof(mi);
  if (!GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) return false;
  APPBARDATA ab{};
  ab.cbSize = sizeof(ab);
  ab.uEdge = edge;
  ab.rc = mi.rcMonitor;
  return SHAppBarMessage(0x0000000B /* ABM_GETAUTOHIDEBAREX */, &ab) != 0;
}

const UINT WM_BICHO_WAKE = WM_APP + 1;
const UINT WM_BICHO_HOTBTN = WM_APP + 2;  // del hook del mouse: wParam 1 = apretado, 0 = soltado
int g_hot_button = 0;
HHOOK g_mouse_hook = nullptr;
// El hook va en un hilo propio, con su propia cola: Windows le pasa cada movimiento del mouse de todo el
// sistema y espera la respuesta. En el hilo de la ventana, mientras se dibuja, el mouse de la PC se trababa.
RECT g_paint{};  // lo que pide redibujar el WM_PAINT en curso
HANDLE g_hook_thread = nullptr;
DWORD g_hook_tid = 0;
void stop_hook_thread();
void apply_hot_button();
volatile LONG g_wake_pending = 0;

void send(WinEvent e) {
  if (g_handler) g_handler->on_event(e);
}

int current_mods() {
  int m = 0;
  if (GetKeyState(VK_SHIFT) & 0x8000) m |= KMOD_SHIFT;
  if (GetKeyState(VK_CONTROL) & 0x8000) m |= KMOD_CTRL;
  if (GetKeyState(VK_MENU) & 0x8000) m |= KMOD_ALT;
  return m;
}

int map_key(WPARAM vk) {
  switch (vk) {
    case VK_ESCAPE: return KEY_ESC;
    case VK_RETURN: return KEY_ENTER;
    case VK_TAB: return KEY_TAB;
    case VK_BACK: return KEY_BACKSPACE;
    case VK_DELETE: return KEY_DELETE;
    case VK_LEFT: return KEY_LEFT;
    case VK_RIGHT: return KEY_RIGHT;
    case VK_UP: return KEY_UP;
    case VK_DOWN: return KEY_DOWN;
    case VK_HOME: return KEY_HOME;
    case VK_END: return KEY_END;
    case VK_PRIOR: return KEY_PGUP;
    case VK_NEXT: return KEY_PGDN;
    case 'A': return KEY_A;
    case 'C': return KEY_C;
    case 'V': return KEY_V;
    case 'X': return KEY_X;
    case 'Y': return KEY_Y;
    case 'Z': return KEY_Z;
    case VK_F12: return KEY_F12;
    default: return KEY_NONE;
  }
}

WinEvent mouse_event(WinEvent::Type t, LPARAM lp) {
  WinEvent e;
  e.type = t;
  e.x = GET_X_LPARAM(lp);
  e.y = GET_Y_LPARAM(lp);
  e.mods = current_mods();
  return e;
}

// Lo mismo para los mensajes de la zona que no es del cliente, que vienen en coordenadas de pantalla.
WinEvent nc_mouse_event(HWND hwnd, WinEvent::Type t, LPARAM lp) {
  POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
  ScreenToClient(hwnd, &pt);
  WinEvent e;
  e.type = t;
  e.x = pt.x;
  e.y = pt.y;
  e.mods = current_mods();
  return e;
}

LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  if (g_taskbar_created && msg == g_taskbar_created) {
    g_taskbar_ready = true;
    g_thumbs_added = false;  // Explorer se reinició: hay que agregarlos de nuevo
    apply_thumbs();
    return 0;
  }
  switch (msg) {
    case WM_SETCURSOR:
      if (LOWORD(lp) == HTCLIENT) {
        SetCursor(g_cursor ? g_cursor : LoadCursor(nullptr, IDC_ARROW));
        return TRUE;
      }
      break;

    case WM_NCCALCSIZE: {
      if (!g_own_title || !wp) break;
      // Los bordes de los costados y de abajo quedan (con ellos, la sombra, estirarla y pegarla a los lados);
      // la barra de título pasa a ser parte de lo de adentro.
      RECT& r = reinterpret_cast<NCCALCSIZE_PARAMS*>(lp)->rgrc[0];
      LONG top = r.top;
      LRESULT res = DefWindowProcW(hwnd, msg, wp, lp);
      if (res != 0) return res;
      r.top = top;
      if (IsZoomed(hwnd)) {
        r.top += top_frame();  // maximizada, Windows la pone un borde más afuera de la pantalla
        // Con la barra de tareas que se esconde sola hay que dejarle 2 px, o no vuelve a aparecer.
        if (autohide_taskbar(hwnd, ABE_TOP)) r.top += 2;
        if (autohide_taskbar(hwnd, ABE_BOTTOM)) r.bottom -= 2;
        if (autohide_taskbar(hwnd, ABE_LEFT)) r.left += 2;
        if (autohide_taskbar(hwnd, ABE_RIGHT)) r.right -= 2;
      }
      return 0;
    }

    case WM_NCHITTEST: {
      if (!g_own_title) break;
      LRESULT res = DefWindowProcW(hwnd, msg, wp, lp);
      if (res != HTCLIENT) return res;  // los bordes de los costados y de abajo
      POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
      ScreenToClient(hwnd, &pt);
      WindowHit hit = g_handler ? g_handler->on_hit(pt.x, pt.y) : HIT_CLIENT;
      // Arriba de todo se estira; sobre lo que se clickea, solo el primer par de píxeles.
      if (!IsZoomed(hwnd) && pt.y < (hit == HIT_TITLE ? top_frame() - 2 : 2)) return HTTOP;
      return hit == HIT_TITLE ? HTCAPTION : hit == HIT_MAXIMIZE ? HTMAXBUTTON : HTCLIENT;
    }

    // El botón de maximizar es HTMAXBUTTON para Windows (los diseños de Windows 11): sus mensajes llegan por
    // acá y se pasan como los de adentro; si no, Windows dibujaría el suyo encima.
    case WM_NCLBUTTONDOWN:
    case WM_NCLBUTTONDBLCLK:
    case WM_NCLBUTTONUP: {
      if (!g_own_title || wp != HTMAXBUTTON) break;
      WinEvent e = nc_mouse_event(hwnd, msg == WM_NCLBUTTONUP ? WinEvent::MouseUp : WinEvent::MouseDown, lp);
      e.button = 1;
      send(e);
      return 0;
    }

    case WM_GETMINMAXINFO: {
      RECT r{0, 0, g_min_w, g_min_h};
      outer_rect(&r);
      MINMAXINFO* mm = reinterpret_cast<MINMAXINFO*>(lp);
      mm->ptMinTrackSize.x = r.right - r.left;
      mm->ptMinTrackSize.y = r.bottom - r.top;
      return 0;
    }

    case WM_SIZE: {
      WinEvent e;
      e.type = WinEvent::Resize;
      e.w = LOWORD(lp);
      e.h = HIWORD(lp);
      send(e);
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    }

    case WM_ERASEBKGND:
      return 1;

    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC dc = BeginPaint(hwnd, &ps);
      RECT rc;
      GetClientRect(hwnd, &rc);
      g_paint = ps.rcPaint;
      if (g_handler && rc.right > 0 && rc.bottom > 0) {
        const Canvas& cv = g_handler->on_paint(rc.right, rc.bottom);
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
        bi.bmiHeader.biWidth = cv.width();
        bi.bmiHeader.biHeight = -cv.height();  // de arriba hacia abajo
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        SetDIBitsToDevice(dc, 0, 0, cv.width(), cv.height(), 0, 0, 0, cv.height(), cv.pixels(), &bi,
                          DIB_RGB_COLORS);
      }
      EndPaint(hwnd, &ps);
      return 0;
    }

    case WM_MOUSEMOVE:
      if (!g_tracking_leave) {
        TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, hwnd, 0};
        TrackMouseEvent(&t);
        g_tracking_leave = true;
      }
      send(mouse_event(WinEvent::MouseMove, lp));
      return 0;

    case WM_NCMOUSEMOVE:
      if (g_own_title && wp == HTMAXBUTTON) {
        TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE | TME_NONCLIENT, hwnd, 0};
        TrackMouseEvent(&t);
        g_tracking_leave = false;
        send(nc_mouse_event(hwnd, WinEvent::MouseMove, lp));
        return 0;
      }
      // fallthrough
    case WM_NCMOUSELEAVE:
    case WM_MOUSELEAVE: {
      g_tracking_leave = false;
      WinEvent e;
      e.type = WinEvent::MouseLeave;
      send(e);
      if (msg != WM_MOUSELEAVE) break;
      return 0;
    }

    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP: {
      if (msg == WM_LBUTTONDOWN) {
        SetCapture(hwnd);
        SetFocus(hwnd);
      } else {
        ReleaseCapture();
      }
      WinEvent e = mouse_event(msg == WM_LBUTTONDOWN ? WinEvent::MouseDown : WinEvent::MouseUp, lp);
      e.button = 1;
      send(e);
      return 0;
    }

    case WM_MOUSEWHEEL: {
      POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};  // viene en coordenadas de pantalla
      ScreenToClient(hwnd, &pt);
      WinEvent e;
      e.type = WinEvent::Wheel;
      e.x = pt.x;
      e.y = pt.y;
      e.wheel = (short)HIWORD(wp) / 120.0f;
      e.mods = current_mods();
      send(e);
      return 0;
    }

    case WM_KEYDOWN:
    case WM_SYSKEYDOWN: {
      WinEvent e;
      e.type = WinEvent::KeyDown;
      e.key = map_key(wp);
      e.mods = current_mods();
      if (e.key != KEY_NONE) send(e);
      if (msg == WM_SYSKEYDOWN) break;  // Alt+F4 y compañía siguen funcionando
      return 0;
    }

    case WM_CHAR: {
      // WM_CHAR llega en UTF-16, ya compuesto por Windows (teclas muertas incluidas).
      wchar_t c = (wchar_t)wp;
      if (c >= 0xD800 && c <= 0xDBFF) {
        g_high_surrogate = c;
        return 0;
      }
      uint32_t cp = c;
      if (c >= 0xDC00 && c <= 0xDFFF) {
        if (!g_high_surrogate) return 0;
        cp = 0x10000 + (((uint32_t)g_high_surrogate - 0xD800) << 10) + (c - 0xDC00);
        g_high_surrogate = 0;
      }
      if (cp < 0x20 || cp == 0x7F) return 0;  // controles: se manejan en WM_KEYDOWN
      if ((GetKeyState(VK_CONTROL) & 0x8000) && !(GetKeyState(VK_MENU) & 0x8000)) return 0;
      WinEvent e;
      e.type = WinEvent::Char;
      e.cp = cp;
      send(e);
      return 0;
    }

    case WM_TIMER: {
      WinEvent e;
      e.type = WinEvent::Timer;
      send(e);
      return 0;
    }

    case WM_BICHO_WAKE: {
      InterlockedExchange(&g_wake_pending, 0);
      WinEvent e;
      e.type = WinEvent::Wake;
      send(e);
      return 0;
    }

    case WM_KILLFOCUS: {
      WinEvent e;
      e.type = WinEvent::FocusLost;
      send(e);
      return 0;
    }

    case WM_COMMAND:
      if (HIWORD(wp) == THBN_CLICKED) {
        WinEvent e;
        e.type = WinEvent::ThumbButton;
        e.button = LOWORD(wp);
        send(e);
        return 0;
      }
      break;

    case WM_CLOSE:
      g_place = read_place(hwnd);
      DestroyWindow(hwnd);
      return 0;

    case WM_BICHO_HOTBTN: {
      WinEvent e;
      e.type = wp ? WinEvent::HotButtonDown : WinEvent::HotButtonUp;
      send(e);
      return 0;
    }

    case WM_DESTROY:
      popup_close();
      stop_hook_thread();
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

int window_run(WindowHandler* handler, const WindowSpec& spec, std::string* error) {
  g_handler = handler;
  g_min_w = spec.min_w;
  g_min_h = spec.min_h;
  g_own_title = spec.own_title && windows_10();
  int w = spec.w, h = spec.h;
  std::wstring cls = widen(spec.app_id);
  HINSTANCE inst = GetModuleHandleW(nullptr);

  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = wnd_proc;
  wc.hInstance = inst;
  wc.hCursor = nullptr;  // lo pone WM_SETCURSOR
  wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
  wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, 16, 16, 0);
  wc.lpszClassName = cls.c_str();
  RegisterClassExW(&wc);

  // w x h es el área de adentro: el marco del sistema se suma alrededor.
  RECT r{0, 0, w, h};
  outer_rect(&r);
  int ow = r.right - r.left, oh = r.bottom - r.top;

  // Centrada en el área de trabajo. En pantallas chicas (800x600, 1024x768) se achica para entrar.
  RECT work;
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
  int ww = work.right - work.left, wh = work.bottom - work.top;
  if (ow > ww) ow = ww;
  if (oh > wh) oh = wh;
  int x = work.left + (ww - ow) / 2;
  int y = work.top + (wh - oh) / 2;

  g_taskbar_created = RegisterWindowMessageW(L"TaskbarButtonCreated");
  std::wstring title = widen(spec.title);
  g_hwnd = CreateWindowExW(kExStyle, wc.lpszClassName, title.c_str(), kStyle, x, y, ow, oh, nullptr, nullptr,
                           inst, nullptr);
  if (!g_hwnd) {
    if (error) *error = "no se pudo crear la ventana";
    return 1;
  }
  // Al crearla, Windows calcula el marco sin preguntar: que lo haga de nuevo, sin la barra.
  if (g_own_title)
    SetWindowPos(g_hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
  if (g_dark) window_set_dark(true);
  if (g_title_colors) apply_title_colors();
  apply_hot_button();
  // Donde quedó la última vez, si sigue entrando en algún monitor (si no, centrada).
  const WindowPlace& p = spec.place;
  RECT pr{p.x, p.y, p.x + p.w, p.y + p.h};
  if (p.w > 0 && p.h > 0 && MonitorFromRect(&pr, MONITOR_DEFAULTTONULL)) {
    WINDOWPLACEMENT wp{};
    wp.length = sizeof(wp);
    // Minimizada: al restaurarla vuelve a como estaba (maximizada o no).
    wp.showCmd = spec.minimized ? SW_SHOWMINNOACTIVE : p.maximized ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL;
    if (spec.minimized && p.maximized) wp.flags = WPF_RESTORETOMAXIMIZED;
    wp.rcNormalPosition = pr;
    SetWindowPlacement(g_hwnd, &wp);
  } else {
    ShowWindow(g_hwnd, spec.minimized ? SW_SHOWMINNOACTIVE : SW_SHOW);
  }
  UpdateWindow(g_hwnd);

  MSG msg;
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  g_hwnd = nullptr;
  return (int)msg.wParam;
}

WindowPlace window_place() { return g_hwnd ? read_place(g_hwnd) : g_place; }

void window_invalidate() {
  if (g_hwnd) InvalidateRect(g_hwnd, nullptr, FALSE);
}

void window_invalidate_rect(int x, int y, int w, int h) {
  RECT r{x, y, x + w, y + h};
  if (g_hwnd) InvalidateRect(g_hwnd, &r, FALSE);
}

void window_paint_rect(int* x, int* y, int* w, int* h) {
  *x = g_paint.left;
  *y = g_paint.top;
  *w = g_paint.right - g_paint.left;
  *h = g_paint.bottom - g_paint.top;
}

void window_close() {
  if (g_hwnd) PostMessageW(g_hwnd, WM_CLOSE, 0, 0);
}

bool window_own_title() { return g_own_title; }

void window_minimize() {
  if (g_hwnd) ShowWindow(g_hwnd, SW_MINIMIZE);
}

bool window_maximized() { return g_hwnd && IsZoomed(g_hwnd); }

void window_toggle_maximize() {
  if (g_hwnd) ShowWindow(g_hwnd, IsZoomed(g_hwnd) ? SW_RESTORE : SW_MAXIMIZE);
}

void window_set_dark(bool dark) {
  g_dark = dark;
  if (!g_hwnd) return;
  // DwmSetWindowAttribute(DWMWA_USE_IMMERSIVE_DARK_MODE). dwmapi.dll no existe en XP: se carga
  // a mano para que el .exe no dependa de ella. Atributo 20 desde Windows 10 20H1, 19 antes.
  typedef HRESULT(WINAPI * SetAttr)(HWND, DWORD, LPCVOID, DWORD);
  static HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
  if (!dwm) return;
  SetAttr set = (SetAttr)(void*)GetProcAddress(dwm, "DwmSetWindowAttribute");
  if (!set) return;
  BOOL on = dark ? TRUE : FALSE;
  if (FAILED(set(g_hwnd, 20, &on, sizeof(on)))) set(g_hwnd, 19, &on, sizeof(on));
  // Windows no repinta la barra hasta que cambia la activación: se fuerza.
  SetWindowPos(g_hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
  if (GetActiveWindow() == g_hwnd) {
    DefWindowProcW(g_hwnd, WM_NCACTIVATE, FALSE, 0);
    DefWindowProcW(g_hwnd, WM_NCACTIVATE, TRUE, 0);
  }
}

static DWORD colorref(uint32_t rgb) { return ((rgb >> 16) & 0xFF) | (rgb & 0xFF00) | ((rgb & 0xFF) << 16); }

namespace {
void apply_title_colors() {
  if (!g_hwnd) return;
  // DWMWA_CAPTION_COLOR (35), DWMWA_TEXT_COLOR (36), DWMWA_BORDER_COLOR (34): Windows 11 en adelante.
  // Antes la llamada falla y no pasa nada. dwmapi.dll se carga a mano (no existe en XP).
  typedef HRESULT(WINAPI * SetAttr)(HWND, DWORD, LPCVOID, DWORD);
  static HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
  if (!dwm) return;
  SetAttr set = (SetAttr)(void*)GetProcAddress(dwm, "DwmSetWindowAttribute");
  if (!set) return;
  set(g_hwnd, 35, &g_title[0], sizeof(DWORD));
  set(g_hwnd, 36, &g_title[1], sizeof(DWORD));
  set(g_hwnd, 34, &g_title[2], sizeof(DWORD));
}
}  // namespace

void window_set_title_colors(uint32_t bg, uint32_t text, uint32_t border) {
  g_title_colors = true;
  g_title[0] = colorref(bg);
  g_title[1] = colorref(text);
  g_title[2] = colorref(border);
  apply_title_colors();
}

namespace {

// RGBA → HICON de 32 bits (con alfa). nullptr si no se pudo.
HICON make_icon(const Image& im) {
  if (im.empty()) return nullptr;
  BITMAPV5HEADER bh{};
  bh.bV5Size = sizeof(bh);
  bh.bV5Width = im.w;
  bh.bV5Height = -im.h;  // de arriba hacia abajo
  bh.bV5Planes = 1;
  bh.bV5BitCount = 32;
  bh.bV5Compression = BI_BITFIELDS;
  bh.bV5RedMask = 0x00FF0000;
  bh.bV5GreenMask = 0x0000FF00;
  bh.bV5BlueMask = 0x000000FF;
  bh.bV5AlphaMask = 0xFF000000;
  void* bits = nullptr;
  HDC dc = GetDC(nullptr);
  HBITMAP color = CreateDIBSection(dc, (BITMAPINFO*)&bh, DIB_RGB_COLORS, &bits, nullptr, 0);
  ReleaseDC(nullptr, dc);
  if (!color) return nullptr;
  uint32_t* px = (uint32_t*)bits;
  for (int i = 0; i < im.w * im.h; ++i) {
    const uint8_t* s = &im.rgba[(size_t)i * 4];
    px[i] = ((uint32_t)s[3] << 24) | ((uint32_t)s[0] << 16) | ((uint32_t)s[1] << 8) | s[2];
  }
  HBITMAP mask = CreateBitmap(im.w, im.h, 1, 1, nullptr);
  ICONINFO ii{};
  ii.fIcon = TRUE;
  ii.hbmColor = color;
  ii.hbmMask = mask;
  HICON icon = CreateIconIndirect(&ii);
  DeleteObject(color);
  DeleteObject(mask);
  return icon;
}

// ITaskbarList3 se pide a COM. ole32 se carga a mano, como dwmapi: así el .exe no suma importaciones.
ITaskbarList3* taskbar() {
  static ITaskbarList3* tb = nullptr;
  static bool tried = false;
  if (tried) return tb;
  tried = true;
  typedef HRESULT(WINAPI * CoInit)(LPVOID);
  typedef HRESULT(WINAPI * CoCreate)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID*);
  HMODULE ole = LoadLibraryW(L"ole32.dll");
  if (!ole) return nullptr;
  CoInit init = (CoInit)(void*)GetProcAddress(ole, "CoInitialize");
  CoCreate create = (CoCreate)(void*)GetProcAddress(ole, "CoCreateInstance");
  if (!init || !create) return nullptr;
  init(nullptr);
  static const GUID kClsid = {0x56FDF344, 0xFD6D, 0x11D0, {0x95, 0x8A, 0x00, 0x60, 0x97, 0xC9, 0xA0, 0x90}};
  static const GUID kIid = {0xEA1AFB91, 0x9E28, 0x4B86, {0x90, 0xE9, 0x9E, 0x9F, 0x8A, 0x5E, 0xEF, 0xAF}};
  void* p = nullptr;
  if (FAILED(create(kClsid, nullptr, CLSCTX_INPROC_SERVER, kIid, &p)) || !p) return nullptr;  // XP, Vista
  tb = (ITaskbarList3*)p;
  if (FAILED(tb->HrInit())) {
    tb->Release();
    tb = nullptr;
  }
  return tb;
}

void apply_thumbs() {
  if (!g_hwnd || !g_taskbar_ready || g_thumbs.empty()) return;
  ITaskbarList3* tb = taskbar();
  if (!tb) return;
  size_t n = g_thumbs.size() > 7 ? 7 : g_thumbs.size();  // Windows acepta hasta 7
  THUMBBUTTON b[7] = {};
  for (size_t i = 0; i < n; ++i) {
    b[i].dwMask = (THUMBBUTTONMASK)(THB_ICON | THB_TOOLTIP | THB_FLAGS);
    b[i].iId = (UINT)g_thumbs[i].id;
    b[i].hIcon = make_icon(g_thumbs[i].icon);
    b[i].dwFlags = THBF_ENABLED;
    std::wstring tip = widen(g_thumbs[i].tip);
    lstrcpynW(b[i].szTip, tip.c_str(), 260);
  }
  HRESULT r = g_thumbs_added ? tb->ThumbBarUpdateButtons(g_hwnd, (UINT)n, b) : tb->ThumbBarAddButtons(g_hwnd, (UINT)n, b);
  if (SUCCEEDED(r)) g_thumbs_added = true;
  for (size_t i = 0; i < n; ++i)
    if (b[i].hIcon) DestroyIcon(b[i].hIcon);  // Windows se queda con una copia
}

}  // namespace

void window_set_thumb_buttons(const std::vector<ThumbButton>& buttons) {
  g_thumbs = buttons;
  apply_thumbs();
}

int window_thumb_icon_size() { return GetSystemMetrics(SM_CXSMICON); }

namespace {

// Un clic corto del botón (menos de esto) no era para el bicho: se le devuelve al sistema (la ruedita abre
// el link en otra pestaña, los de costado van atrás y adelante).
constexpr DWORD kHotShortMs = 1000;
constexpr UINT WM_HOOK_REPLAY = WM_APP + 7;
DWORD g_hot_down_at = 0;

// Hook de bajo nivel: ve el mouse de todo el sistema (desde XP). Solo avisa a la ventana y se queda con
// el botón; lo demás pasa de largo enseguida (Windows saca los hooks que tardan).
LRESULT CALLBACK mouse_hook(int code, WPARAM wp, LPARAM lp) {
  if (code == HC_ACTION && g_hot_button && g_hwnd) {
    const MSLLHOOKSTRUCT* m = (const MSLLHOOKSTRUCT*)lp;
    int b = 0;
    if (wp == WM_XBUTTONDOWN || wp == WM_XBUTTONUP) b = HIWORD(m->mouseData) == XBUTTON1 ? 8 : 9;
    else if (wp == WM_MBUTTONDOWN || wp == WM_MBUTTONUP) b = 2;
    // El clic que devolvemos nosotros (SendInput) pasa de largo.
    if (b && b == g_hot_button && !(m->flags & LLMHF_INJECTED)) {
      bool down = wp == WM_XBUTTONDOWN || wp == WM_MBUTTONDOWN;
      PostMessageW(g_hwnd, WM_BICHO_HOTBTN, down ? 1 : 0, 0);
      if (down) g_hot_down_at = m->time;
      else if (m->time - g_hot_down_at < kHotShortMs) PostThreadMessageW(g_hook_tid, WM_HOOK_REPLAY, (WPARAM)b, 0);
      return 1;
    }
  }
  return CallNextHookEx(g_mouse_hook, code, wp, lp);
}

// Devuelve el clic corto al sistema: apretar y soltar ese botón donde está el mouse.
void replay_click(int b) {
  INPUT in[2] = {};
  for (int i = 0; i < 2; ++i) {
    in[i].type = INPUT_MOUSE;
    if (b == 2) {
      in[i].mi.dwFlags = i == 0 ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP;
    } else {
      in[i].mi.dwFlags = i == 0 ? MOUSEEVENTF_XDOWN : MOUSEEVENTF_XUP;
      in[i].mi.mouseData = b == 8 ? XBUTTON1 : XBUTTON2;
    }
  }
  SendInput(2, in, sizeof(INPUT));
}

DWORD WINAPI hook_thread(LPVOID) {
  HMODULE mod = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                     (LPCWSTR)(void*)&mouse_hook, &mod);
  g_mouse_hook = SetWindowsHookExW(WH_MOUSE_LL, mouse_hook, mod, 0);
  MSG m;
  while (GetMessageW(&m, nullptr, 0, 0) > 0) {
    if (m.message == WM_HOOK_REPLAY) replay_click((int)m.wParam);  // fuera del hook: ahí no se manda input
  }
  if (g_mouse_hook) UnhookWindowsHookEx(g_mouse_hook);
  g_mouse_hook = nullptr;
  return 0;
}

void stop_hook_thread() {
  if (!g_hook_thread) return;
  // Recién creado puede no tener cola todavía: se reintenta un ratito.
  for (int i = 0; i < 50 && !PostThreadMessageW(g_hook_tid, WM_QUIT, 0, 0); ++i) Sleep(10);
  WaitForSingleObject(g_hook_thread, 2000);
  CloseHandle(g_hook_thread);
  g_hook_thread = nullptr;
  g_hook_tid = 0;
}

void apply_hot_button() {
  if (!g_hwnd) return;
  if (g_hot_button && !g_hook_thread) g_hook_thread = CreateThread(nullptr, 0, hook_thread, nullptr, 0, &g_hook_tid);
  else if (!g_hot_button) stop_hook_thread();
}

}  // namespace

void window_set_hot_button(int button) {
  g_hot_button = button == 2 || button == 8 || button == 9 ? button : 0;
  apply_hot_button();
}

void window_set_cursor(MouseCursor c) {
  LPCTSTR id = c == CURSOR_IBEAM ? IDC_IBEAM : c == CURSOR_HAND ? IDC_HAND : IDC_ARROW;
  HCURSOR h = LoadCursor(nullptr, id);
  if (h != g_cursor) {
    g_cursor = h;
    SetCursor(h);
  }
}

void window_set_timer(int ms) {
  if (!g_hwnd) return;
  if (ms > 0) SetTimer(g_hwnd, 1, (UINT)ms, nullptr);
  else KillTimer(g_hwnd, 1);
}

void clipboard_set(const std::string& utf8) {
  if (!g_hwnd || !OpenClipboard(g_hwnd)) return;
  EmptyClipboard();
  // Windows espera \r\n.
  std::string crlf;
  for (char c : utf8) {
    if (c == '\n') crlf += '\r';
    crlf += c;
  }
  std::wstring w = widen(crlf);
  HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, (w.size() + 1) * sizeof(wchar_t));
  if (mem) {
    wchar_t* p = (wchar_t*)GlobalLock(mem);
    memcpy(p, w.c_str(), (w.size() + 1) * sizeof(wchar_t));
    GlobalUnlock(mem);
    if (!SetClipboardData(CF_UNICODETEXT, mem)) GlobalFree(mem);
  }
  CloseClipboard();
}

void clipboard_request() {
  WinEvent e;
  e.type = WinEvent::Paste;
  if (g_hwnd && OpenClipboard(g_hwnd)) {
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (h) {
      const wchar_t* p = (const wchar_t*)GlobalLock(h);
      if (p) {
        e.text = narrow(p, wcslen(p));
        GlobalUnlock(h);
      }
    }
    CloseClipboard();
  }
  std::string clean;  // \r\n -> \n
  for (char c : e.text)
    if (c != '\r') clean += c;
  e.text = clean;
  send(e);
}

void open_url(const std::string& url) {
  ShellExecuteW(nullptr, L"open", widen(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void window_wake() {
  // Se llama desde otros hilos: varios avisos seguidos se juntan en un solo mensaje.
  HWND h = g_hwnd;
  if (h && InterlockedExchange(&g_wake_pending, 1) == 0) PostMessageW(h, WM_BICHO_WAKE, 0, 0);
}

void window_raise() {
  if (!g_hwnd) return;
  if (IsIconic(g_hwnd)) ShowWindow(g_hwnd, SW_RESTORE);
  SetForegroundWindow(g_hwnd);
}

// Al abrir el cuadro, se para en la carpeta de antes.
static int CALLBACK pick_folder_init(HWND h, UINT msg, LPARAM, LPARAM data) {
  if (msg == BFFM_INITIALIZED && data) SendMessageW(h, BFFM_SETSELECTIONW, TRUE, data);
  return 0;
}

bool window_pick_folder(const std::string& title, const std::string& start, std::string* out) {
  // El cuadro nuevo (con "crear carpeta" y que se agranda) necesita OLE en este hilo; si no, el viejo.
  HRESULT ole = OleInitialize(nullptr);
  std::wstring t = widen(title), s = widen(start);
  while (s.size() > 3 && (s.back() == L'\\' || s.back() == L'/')) s.pop_back();
  BROWSEINFOW bi = {};
  bi.hwndOwner = g_hwnd;
  bi.lpszTitle = t.c_str();
  bi.ulFlags = BIF_RETURNONLYFSDIRS | (SUCCEEDED(ole) ? BIF_NEWDIALOGSTYLE : 0);
  bi.lpfn = pick_folder_init;
  bi.lParam = s.empty() ? 0 : (LPARAM)s.c_str();
  LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
  bool ok = false;
  if (pidl) {
    wchar_t path[MAX_PATH] = {};
    if (SHGetPathFromIDListW(pidl, path) && path[0]) {
      *out = narrow(path, wcslen(path));
      ok = true;
    }
    CoTaskMemFree(pidl);
  }
  if (SUCCEEDED(ole)) OleUninitialize();
  return ok;
}
