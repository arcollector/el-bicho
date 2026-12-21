// El overlay (overlay.h) en Win32: WS_POPUP en capas con UpdateLayeredWindow (desde Windows 2000), arriba de
// todo, transparente a los clics (WS_EX_TRANSPARENT), sin foco y fuera de la barra de tareas.
#include <windows.h>

#include "gui/overlay.h"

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

HWND g_ov = nullptr;
bool g_class = false;
const wchar_t* kClass = L"gui-overlay";

LRESULT CALLBACK ov_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_MOUSEACTIVATE:
      return MA_NOACTIVATE;
    case WM_NCHITTEST:
      return HTTRANSPARENT;
    case WM_DESTROY:
      if (hwnd == g_ov) g_ov = nullptr;
      return 0;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

bool overlay_show(const Image& img, int x, int y) {
  if (img.empty()) return false;
  HINSTANCE inst = GetModuleHandleW(nullptr);
  if (!g_class) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = ov_proc;
    wc.hInstance = inst;
    wc.lpszClassName = kClass;
    RegisterClassExW(&wc);
    g_class = true;
  }
  bool fresh = false;
  if (!g_ov) {
    DWORD ex = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    g_ov = CreateWindowExW(ex, kClass, L"", WS_POPUP, x, y, img.w, img.h, nullptr, nullptr, inst, nullptr);
    if (!g_ov) return false;
    fresh = true;
  }

  BITMAPINFO bi{};
  bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
  bi.bmiHeader.biWidth = img.w;
  bi.bmiHeader.biHeight = -img.h;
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
    return false;
  }
  // UpdateLayeredWindow quiere BGRA premultiplicado.
  uint32_t* dst = (uint32_t*)bits;
  const uint8_t* src = img.rgba.data();
  for (size_t i = 0; i < (size_t)img.w * img.h; ++i, src += 4) {
    uint32_t a = src[3];
    uint32_t r = src[0] * a / 255, g = src[1] * a / 255, b = src[2] * a / 255;
    dst[i] = (a << 24) | (r << 16) | (g << 8) | b;
  }
  HGDIOBJ old = SelectObject(mem, bmp);
  POINT pos{x, y}, zero{0, 0};
  SIZE size{img.w, img.h};
  BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
  BOOL ok = UpdateLayeredWindow(g_ov, screen, &pos, &size, mem, &zero, 0, &bf, ULW_ALPHA);
  SelectObject(mem, old);
  DeleteObject(bmp);
  DeleteDC(mem);
  ReleaseDC(nullptr, screen);
  if (fresh) ShowWindow(g_ov, SW_SHOWNOACTIVATE);
  // Otra ventana "arriba de todo" (el widget, el administrador de tareas) puede quedar encima: se vuelve a subir.
  SetWindowPos(g_ov, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
  return ok != FALSE;
}

void overlay_hide() {
  if (!g_ov) return;
  HWND h = g_ov;
  g_ov = nullptr;
  DestroyWindow(h);
}

bool overlay_visible() { return g_ov != nullptr; }

Rect screen_work_area() {
  RECT r;
  if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &r, 0)) return Rect{0, 0, 1920, 1080};
  return Rect{r.left, r.top, r.right - r.left, r.bottom - r.top};
}
