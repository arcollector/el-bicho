// The popup (popup.h) on Win32: a layered WS_POPUP (UpdateLayeredWindow, Windows 2000 and later)
// so the rounded corners have a smooth edge. No focus and not in the taskbar. Not on 9x.
#include <windows.h>
#include <windowsx.h>

#include <cmath>
#include <cstring>

#include "gui/popup.h"
#include "gui/win_text.h"

#ifndef WS_EX_NOACTIVATE
#define WS_EX_NOACTIVATE 0x08000000L
#endif
#ifndef WS_EX_LAYERED
#define WS_EX_LAYERED 0x00080000
#endif
#ifndef ULW_ALPHA
#define ULW_ALPHA 0x00000002
#endif

namespace {

// UpdateLayeredWindow is from Windows 2000: 9x lacks it (fetched by hand) and the layered window does not open.
typedef BOOL(WINAPI* UlwFn)(HWND, HDC, POINT*, SIZE*, HDC, POINT*, COLORREF, BLENDFUNCTION*, DWORD);
UlwFn ulw() {
  static const UlwFn f = win_proc<UlwFn>("user32.dll", "UpdateLayeredWindow");
  return f;
}

const UINT WM_POPUP_PAINT = WM_APP + 10;

HWND g_pop = nullptr;
WindowHandler* g_handler = nullptr;
PopupSpec g_spec;
bool g_paint_pending = false;
bool g_tracking = false;
bool g_dragging = false;
POINT g_grab{};  // where it was grabbed, inside the popup
HCURSOR g_cursor = nullptr;
std::string g_class;

// How much of each pixel is inside the rounded rectangle (0..255): it only changes at the corners.
uint8_t coverage(int x, int y, int w, int h, float r) {
  float cx = x + 0.5f, cy = y + 0.5f;
  float dx = cx < r ? r - cx : cx > w - r ? cx - (w - r) : 0;
  float dy = cy < r ? r - cy : cy > h - r ? cy - (h - r) : 0;
  if (dx <= 0 || dy <= 0) return 255;
  float d = std::sqrt(dx * dx + dy * dy);
  float a = r - d + 0.5f;
  return a <= 0 ? 0 : a >= 1 ? 255 : (uint8_t)std::lround(a * 255);
}

void paint_now() {
  g_paint_pending = false;
  if (!g_pop || !g_handler) return;
  int w = g_spec.w, h = g_spec.h;
  const Canvas& cv = g_handler->on_paint(w, h);
  if (cv.width() != w || cv.height() != h) return;

  BITMAPINFO bi{};
  bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
  bi.bmiHeader.biWidth = w;
  bi.bmiHeader.biHeight = -h;
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  bi.bmiHeader.biCompression = BI_RGB;
  void* bits = nullptr;
  HDC screen = GetDC(nullptr);
  HDC mem = CreateCompatibleDC(screen);
  HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (!bmp) {
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    return;
  }
  // UpdateLayeredWindow wants the color premultiplied by alpha.
  const uint32_t* src = cv.pixels();
  uint32_t* dst = (uint32_t*)bits;
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      uint32_t p = src[y * w + x];
      uint32_t a = coverage(x, y, w, h, g_spec.radius);
      if (a == 255) {
        dst[y * w + x] = 0xFF000000u | (p & 0xFFFFFF);
      } else {
        uint32_t r = ((p >> 16) & 0xFF) * a / 255, g = ((p >> 8) & 0xFF) * a / 255, b = (p & 0xFF) * a / 255;
        dst[y * w + x] = (a << 24) | (r << 16) | (g << 8) | b;
      }
    }
  HGDIOBJ old = SelectObject(mem, bmp);
  RECT wr;
  GetWindowRect(g_pop, &wr);
  POINT pos{wr.left, wr.top}, zero{0, 0};
  SIZE size{w, h};
  BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
  ulw()(g_pop, screen, &pos, &size, mem, &zero, 0, &bf, ULW_ALPHA);
  SelectObject(mem, old);
  DeleteObject(bmp);
  DeleteDC(mem);
  ReleaseDC(nullptr, screen);
}

void send(WinEvent e) {
  if (g_handler) g_handler->on_event(e);
}

WinEvent mouse(WinEvent::Type t, LPARAM lp) {
  WinEvent e;
  e.type = t;
  e.x = GET_X_LPARAM(lp);
  e.y = GET_Y_LPARAM(lp);
  return e;
}

void apply_layer() {
  if (!g_pop) return;
  if (g_spec.layer == PopupLayer::Top)
    SetWindowPos(g_pop, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
  else {
    SetWindowPos(g_pop, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    SetWindowPos(g_pop, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
  }
}

LRESULT CALLBACK pop_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_POPUP_PAINT:
      paint_now();
      return 0;

    case WM_MOUSEACTIVATE:
      return MA_NOACTIVATE;

    case WM_WINDOWPOSCHANGING:
      // At the bottom: even when touched, it does not rise above the other windows.
      if (g_spec.layer == PopupLayer::Desktop) {
        WINDOWPOS* p = (WINDOWPOS*)lp;
        if (!(p->flags & SWP_NOZORDER)) p->hwndInsertAfter = HWND_BOTTOM;
      }
      break;

    case WM_SETCURSOR:
      if (LOWORD(lp) == HTCLIENT) {
        SetCursor(g_cursor ? g_cursor : LoadCursorA(nullptr, MAKEINTRESOURCEA(32512) /* IDC_ARROW */));
        return TRUE;
      }
      break;

    case WM_MOUSEMOVE:
      if (g_dragging) {
        POINT pt;
        GetCursorPos(&pt);
        SetWindowPos(hwnd, nullptr, pt.x - g_grab.x, pt.y - g_grab.y, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
      }
      if (!g_tracking) {
        TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, hwnd, 0};
        TrackMouseEvent(&t);
        g_tracking = true;
      }
      send(mouse(WinEvent::MouseMove, lp));
      return 0;

    case WM_MOUSELEAVE: {
      g_tracking = false;
      WinEvent e;
      e.type = WinEvent::MouseLeave;
      send(e);
      return 0;
    }

    case WM_LBUTTONDOWN: {
      SetCapture(hwnd);
      WinEvent e = mouse(WinEvent::MouseDown, lp);
      e.button = 1;
      send(e);
      return 0;
    }

    case WM_LBUTTONUP: {
      ReleaseCapture();
      g_dragging = false;
      WinEvent e = mouse(WinEvent::MouseUp, lp);
      e.button = 1;
      send(e);
      return 0;
    }

    case WM_CAPTURECHANGED:
      g_dragging = false;
      return 0;

    case WM_MOUSEWHEEL: {
      POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
      ScreenToClient(hwnd, &pt);
      WinEvent e;
      e.type = WinEvent::Wheel;
      e.x = pt.x;
      e.y = pt.y;
      e.wheel = (short)HIWORD(wp) / 120.0f;
      send(e);
      return 0;
    }

    case WM_DESTROY:
      if (hwnd == g_pop) g_pop = nullptr;
      return 0;
  }
  return DefWindowProcA(hwnd, msg, wp, lp);
}

}  // namespace

bool popup_open(WindowHandler* handler, const PopupSpec& spec) {
  if (g_pop) return true;
  if (!ulw()) return false;
  g_handler = handler;
  g_spec = spec;
  HINSTANCE inst = GetModuleHandleA(nullptr);
  if (g_class.empty()) {
    g_class = spec.app_id;  // ASCII
    WNDCLASSEXA wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = pop_proc;
    wc.hInstance = inst;
    wc.lpszClassName = g_class.c_str();
    RegisterClassExA(&wc);
  }
  // Where it was, if it still fits on some monitor; otherwise, bottom right.
  int x = spec.x, y = spec.y;
  RECT r{x, y, x + spec.w, y + spec.h};
  if (!spec.has_pos || !MonitorFromRect(&r, MONITOR_DEFAULTTONULL)) {
    RECT work;
    SystemParametersInfoA(SPI_GETWORKAREA, 0, &work, 0);
    x = work.right - spec.w - 24;
    y = work.bottom - spec.h - 24;
  }
  DWORD ex = WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
  if (spec.layer == PopupLayer::Top) ex |= WS_EX_TOPMOST;
  g_pop = CreateWindowExA(ex, g_class.c_str(), "", WS_POPUP, x, y, spec.w, spec.h, nullptr, nullptr, inst, nullptr);
  if (!g_pop) return false;
  paint_now();
  ShowWindow(g_pop, SW_SHOWNOACTIVATE);
  apply_layer();
  return true;
}

void popup_close() {
  if (!g_pop) return;
  HWND h = g_pop;
  g_pop = nullptr;
  DestroyWindow(h);
  g_dragging = g_tracking = g_paint_pending = false;
}

bool popup_is_open() { return g_pop != nullptr; }

void popup_invalidate() {
  if (g_pop && !g_paint_pending) {
    g_paint_pending = true;
    PostMessageA(g_pop, WM_POPUP_PAINT, 0, 0);
  }
}

void popup_set_layer(PopupLayer layer) {
  g_spec.layer = layer;
  apply_layer();
}

void popup_set_cursor(MouseCursor c) {
  // A, by number: works on 9x and NT (32513 IDC_IBEAM, 32649 IDC_HAND, 32512 IDC_ARROW).
  HCURSOR h = LoadCursorA(nullptr, MAKEINTRESOURCEA(c == CURSOR_IBEAM ? 32513 : c == CURSOR_HAND ? 32649 : 32512));
  if (h != g_cursor) {
    g_cursor = h;
    SetCursor(h);
  }
}

void popup_begin_drag() {
  if (!g_pop) return;
  POINT pt;
  GetCursorPos(&pt);
  RECT wr;
  GetWindowRect(g_pop, &wr);
  g_grab = POINT{pt.x - wr.left, pt.y - wr.top};
  SetCapture(g_pop);
  g_dragging = true;
}

bool popup_pos(int* x, int* y) {
  if (!g_pop) return false;
  RECT wr;
  GetWindowRect(g_pop, &wr);
  *x = wr.left;
  *y = wr.top;
  return true;
}
