// Ventana para Windows XP en adelante: Win32 + GDI, sin nada de Vista.
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>

#include <string>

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
const DWORD kStyle = WS_OVERLAPPEDWINDOW;
const DWORD kExStyle = WS_EX_APPWINDOW;
const UINT WM_BICHO_WAKE = WM_APP + 1;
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

LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_SETCURSOR:
      if (LOWORD(lp) == HTCLIENT) {
        SetCursor(g_cursor ? g_cursor : LoadCursor(nullptr, IDC_ARROW));
        return TRUE;
      }
      break;

    case WM_GETMINMAXINFO: {
      RECT r{0, 0, g_min_w, g_min_h};
      AdjustWindowRectEx(&r, kStyle, FALSE, kExStyle);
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
    case WM_MOUSELEAVE: {
      g_tracking_leave = false;
      WinEvent e;
      e.type = WinEvent::MouseLeave;
      send(e);
      if (msg == WM_NCMOUSEMOVE) break;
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

    case WM_CLOSE:
      DestroyWindow(hwnd);
      return 0;

    case WM_DESTROY:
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
  AdjustWindowRectEx(&r, kStyle, FALSE, kExStyle);
  int ow = r.right - r.left, oh = r.bottom - r.top;

  // Centrada en el área de trabajo. En pantallas chicas (800x600, 1024x768) se achica para entrar.
  RECT work;
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
  int ww = work.right - work.left, wh = work.bottom - work.top;
  if (ow > ww) ow = ww;
  if (oh > wh) oh = wh;
  int x = work.left + (ww - ow) / 2;
  int y = work.top + (wh - oh) / 2;

  std::wstring title = widen(spec.title);
  g_hwnd = CreateWindowExW(kExStyle, wc.lpszClassName, title.c_str(), kStyle, x, y, ow, oh, nullptr, nullptr,
                           inst, nullptr);
  if (!g_hwnd) {
    if (error) *error = "no se pudo crear la ventana";
    return 1;
  }
  if (g_dark) window_set_dark(true);
  if (g_title_colors) apply_title_colors();
  ShowWindow(g_hwnd, SW_SHOW);
  UpdateWindow(g_hwnd);

  MSG msg;
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  g_hwnd = nullptr;
  return (int)msg.wParam;
}

void window_invalidate() {
  if (g_hwnd) InvalidateRect(g_hwnd, nullptr, FALSE);
}

void window_close() {
  if (g_hwnd) PostMessageW(g_hwnd, WM_CLOSE, 0, 0);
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
