// Window for Windows 98 and later: Win32 + GDI. Vista-and-later things (dark title bar, taskbar buttons)
// are loaded by hand and do nothing on older Windows.
//
// 9x and NT: on NT the window is Unicode (W functions); on 9x it is ANSI (A functions), because there the W ones
// exist but do nothing. The W functions are fetched by hand (api()), so the .exe does not import them. What
// 98 lacks (the low-level mouse hook, GetModuleHandleEx) is fetched by hand too and skipped if missing.
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <shlobj.h>
#include <ole2.h>

#include <string>

#include "gui/popup.h"
#include "gui/win_text.h"
#include "gui/window.h"

#ifndef WM_MOUSEWHEEL
#define WM_MOUSEWHEEL 0x020A
#endif

namespace {

// Functions fetched by hand (see above). The W ones, only on NT; the rest, wherever they exist.
struct Api {
  ATOM(WINAPI* register_class_w)(const WNDCLASSEXW*) = nullptr;
  HWND(WINAPI* create_window_w)(DWORD, LPCWSTR, LPCWSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE,
                                LPVOID) = nullptr;
  LRESULT(WINAPI* def_proc_w)(HWND, UINT, WPARAM, LPARAM) = nullptr;
  BOOL(WINAPI* get_message_w)(LPMSG, HWND, UINT, UINT) = nullptr;
  LRESULT(WINAPI* dispatch_w)(const MSG*) = nullptr;
  LRESULT(WINAPI* send_message_w)(HWND, UINT, WPARAM, LPARAM) = nullptr;
  HHOOK(WINAPI* set_hook_w)(int, HOOKPROC, HINSTANCE, DWORD) = nullptr;
  HINSTANCE(WINAPI* shell_execute_w)(HWND, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, INT) = nullptr;
  LPITEMIDLIST(WINAPI* browse_folder_w)(LPBROWSEINFOW) = nullptr;
  BOOL(WINAPI* path_from_idlist_w)(LPCITEMIDLIST, LPWSTR) = nullptr;
  bool unicode = false;  // NT: all the window W functions above are there
};

const Api& api() {
  static const Api a = [] {
    Api r;
    if (win_is_nt()) {
      r.register_class_w = win_proc<decltype(r.register_class_w)>("user32.dll", "RegisterClassExW");
      r.create_window_w = win_proc<decltype(r.create_window_w)>("user32.dll", "CreateWindowExW");
      r.def_proc_w = win_proc<decltype(r.def_proc_w)>("user32.dll", "DefWindowProcW");
      r.get_message_w = win_proc<decltype(r.get_message_w)>("user32.dll", "GetMessageW");
      r.dispatch_w = win_proc<decltype(r.dispatch_w)>("user32.dll", "DispatchMessageW");
      r.send_message_w = win_proc<decltype(r.send_message_w)>("user32.dll", "SendMessageW");
      r.set_hook_w = win_proc<decltype(r.set_hook_w)>("user32.dll", "SetWindowsHookExW");
      r.shell_execute_w = win_proc<decltype(r.shell_execute_w)>("shell32.dll", "ShellExecuteW");
      r.browse_folder_w = win_proc<decltype(r.browse_folder_w)>("shell32.dll", "SHBrowseForFolderW");
      r.path_from_idlist_w = win_proc<decltype(r.path_from_idlist_w)>("shell32.dll", "SHGetPathFromIDListW");
      r.unicode = r.register_class_w && r.create_window_w && r.def_proc_w && r.get_message_w && r.dispatch_w;
    }
    return r;
  }();
  return a;
}

LRESULT def_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  return api().unicode ? api().def_proc_w(hwnd, msg, wp, lp) : DefWindowProcA(hwnd, msg, wp, lp);
}

int g_min_w = 0, g_min_h = 0;

HWND g_hwnd = nullptr;
WindowHandler* g_handler = nullptr;
bool g_tracking_leave = false;
HCURSOR g_cursor = nullptr;
wchar_t g_high_surrogate = 0;
unsigned char g_dbcs_lead = 0;  // 9x: first byte of a two-byte character (Japanese, Chinese, Korean)
bool g_dark = false;
bool g_title_colors = false;
DWORD g_title[3];  // COLORREF: background, text, border
void apply_title_colors();
// The thumbnail buttons on the taskbar (ITaskbarList3, Windows 7+).
std::vector<ThumbButton> g_thumbs;
UINT g_taskbar_created = 0;  // the "TaskbarButtonCreated" message: only then can they be added
bool g_taskbar_ready = false, g_thumbs_added = false;
void apply_thumbs();
WindowPlace g_place;  // where it was when it closed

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
bool g_own_title = false;  // without the system title bar (Windows 10 and later)

// GetVersionEx lies since Windows 8.1 when the .exe has no manifest: ask ntdll (which 9x does not have).
bool windows_10() {
  typedef LONG(WINAPI * GetVer)(OSVERSIONINFOW*);
  GetVer get = win_proc<GetVer>("ntdll.dll", "RtlGetVersion");
  OSVERSIONINFOW v{};
  v.dwOSVersionInfoSize = sizeof(v);
  return get && get(&v) == 0 && v.dwMajorVersion >= 10;
}

// Height of the top border (with Vista's padding): to resize the window, and what is left off screen when
// maximized.
int top_frame() { return GetSystemMetrics(SM_CYSIZEFRAME) + GetSystemMetrics(92 /* SM_CXPADDEDBORDER */); }

// From inner w x h to the outer rectangle.
void outer_rect(RECT* r) {
  AdjustWindowRectEx(r, WS_OVERLAPPEDWINDOW, FALSE, WS_EX_APPWINDOW);
  if (g_own_title) r->top = 0;
}

// Whether that monitor's taskbar auto-hides against `edge` (only asked with our own title bar: Windows 10+).
bool autohide_taskbar(HWND hwnd, UINT edge) {
  typedef HMONITOR(WINAPI * FromWindow)(HWND, DWORD);
  typedef BOOL(WINAPI * Info)(HMONITOR, LPMONITORINFO);
  static const FromWindow from_window = win_proc<FromWindow>("user32.dll", "MonitorFromWindow");
  static const Info info = win_proc<Info>("user32.dll", "GetMonitorInfoA");
  if (!from_window || !info) return false;
  MONITORINFO mi{};
  mi.cbSize = sizeof(mi);
  if (!info(from_window(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) return false;
  APPBARDATA ab{};
  ab.cbSize = sizeof(ab);
  ab.uEdge = edge;
  ab.rc = mi.rcMonitor;
  return SHAppBarMessage(0x0000000B /* ABM_GETAUTOHIDEBAREX */, &ab) != 0;
}

const UINT WM_BICHO_WAKE = WM_APP + 1;
const UINT WM_BICHO_HOTBTN = WM_APP + 2;  // from the mouse hook: wParam 1 = pressed, 0 = released
int g_hot_button = 0;
HHOOK g_mouse_hook = nullptr;
// The hook runs on its own thread, with its own queue: Windows hands it every mouse move of the whole system
// and waits for the answer. On the window thread, while painting, the PC's mouse got stuck.
RECT g_paint{};  // what the current WM_PAINT asks to repaint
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
    case VK_SPACE: return KEY_SPACE;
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

// The same for non-client messages, which come in screen coordinates.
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
    g_thumbs_added = false;  // Explorer restarted: they must be added again
    apply_thumbs();
    return 0;
  }
  switch (msg) {
    case WM_SETCURSOR:
      if (LOWORD(lp) == HTCLIENT) {
        SetCursor(g_cursor ? g_cursor : LoadCursorA(nullptr, MAKEINTRESOURCEA(32512) /* IDC_ARROW */));
        return TRUE;
      }
      break;

    case WM_NCCALCSIZE: {
      if (!g_own_title || !wp) break;
      // The side and bottom borders stay (with them, the shadow, resizing and snapping to the sides);
      // the title bar becomes part of the inside.
      RECT& r = reinterpret_cast<NCCALCSIZE_PARAMS*>(lp)->rgrc[0];
      LONG top = r.top;
      LRESULT res = def_proc(hwnd, msg, wp, lp);
      if (res != 0) return res;
      r.top = top;
      if (IsZoomed(hwnd)) {
        r.top += top_frame();  // maximized, Windows puts it one border beyond the screen
        // With an auto-hiding taskbar, leave it 2 px, or it never shows up again.
        if (autohide_taskbar(hwnd, ABE_TOP)) r.top += 2;
        if (autohide_taskbar(hwnd, ABE_BOTTOM)) r.bottom -= 2;
        if (autohide_taskbar(hwnd, ABE_LEFT)) r.left += 2;
        if (autohide_taskbar(hwnd, ABE_RIGHT)) r.right -= 2;
      }
      return 0;
    }

    case WM_NCHITTEST: {
      if (!g_own_title) break;
      LRESULT res = def_proc(hwnd, msg, wp, lp);
      if (res != HTCLIENT) return res;  // the side and bottom borders
      POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
      ScreenToClient(hwnd, &pt);
      WindowHit hit = g_handler ? g_handler->on_hit(pt.x, pt.y) : HIT_CLIENT;
      // The very top resizes; over clickable things, only the first couple of pixels.
      if (!IsZoomed(hwnd) && pt.y < (hit == HIT_TITLE ? top_frame() - 2 : 2)) return HTTOP;
      return hit == HIT_TITLE ? HTCAPTION : hit == HIT_MAXIMIZE ? HTMAXBUTTON : HTCLIENT;
    }

    // The maximize button is HTMAXBUTTON for Windows (Windows 11 snap layouts): its messages come through
    // here and are passed on like inside ones; otherwise Windows would draw its own on top.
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
        // Only the rows that were asked for, sent as a bitmap of their own: on a 16- or 256-color 98 the driver
        // converts every pixel it gets, and most repaints are small (the spinning CD, a streaming answer).
        int top = std::max(0, (int)ps.rcPaint.top), bottom = std::min(cv.height(), (int)ps.rcPaint.bottom);
        int left = std::max(0, (int)ps.rcPaint.left), right = std::min(cv.width(), (int)ps.rcPaint.right);
        if (bottom <= top || right <= left) top = left = 0, bottom = cv.height(), right = cv.width();
        int rows = bottom - top;
        bi.bmiHeader.biWidth = cv.width();
        bi.bmiHeader.biHeight = -rows;  // top-down
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        SetDIBitsToDevice(dc, left, top, right - left, rows, left, 0, 0, rows,
                          cv.pixels() + (size_t)top * cv.width(), &bi, DIB_RGB_COLORS);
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
      POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};  // in screen coordinates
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
      if (msg == WM_SYSKEYDOWN) break;  // Alt+F4 and friends keep working
      return 0;
    }

    case WM_CHAR: {
      // WM_CHAR arrives already composed by Windows (dead keys included): on NT in UTF-16; on 9x, a byte
      // in the system code page (or two in a row, for Japanese, Chinese and Korean).
      wchar_t c = (wchar_t)wp;
      if (!api().unicode) {
        char buf[2];
        int len = 0;
        unsigned char b = (unsigned char)wp;
        if (g_dbcs_lead) {
          buf[0] = (char)g_dbcs_lead;
          buf[1] = (char)b;
          len = 2;
          g_dbcs_lead = 0;
        } else if (IsDBCSLeadByte(b)) {
          g_dbcs_lead = b;
          return 0;
        } else {
          buf[0] = (char)b;
          len = 1;
        }
        wchar_t wc[2];
        if (MultiByteToWideChar(CP_ACP, 0, buf, len, wc, 2) < 1) return 0;
        c = wc[0];
      }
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
      if (cp < 0x20 || cp == 0x7F) return 0;  // control characters: handled in WM_KEYDOWN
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
  return def_proc(hwnd, msg, wp, lp);
}

}  // namespace

int window_run(WindowHandler* handler, const WindowSpec& spec, std::string* error) {
  g_handler = handler;
  g_min_w = spec.min_w;
  g_min_h = spec.min_h;
  g_own_title = spec.own_title && windows_10();
  int w = spec.w, h = spec.h;
  const Api& a = api();
  HINSTANCE inst = GetModuleHandleA(nullptr);
  HICON icon = LoadIconA(inst, MAKEINTRESOURCEA(1));
  HICON icon_sm = (HICON)LoadImageA(inst, MAKEINTRESOURCEA(1), IMAGE_ICON, 16, 16, 0);
  std::wstring cls_w = widen(spec.app_id), title_w = widen(spec.title);
  std::string cls_a = to_ansi(spec.app_id), title_a = to_ansi(spec.title);
  if (a.unicode) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = inst;
    wc.hCursor = nullptr;  // set by WM_SETCURSOR
    wc.hIcon = icon;
    wc.hIconSm = icon_sm;
    wc.lpszClassName = cls_w.c_str();
    a.register_class_w(&wc);
  } else {
    WNDCLASSEXA wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = inst;
    wc.hIcon = icon;
    wc.hIconSm = icon_sm;
    wc.lpszClassName = cls_a.c_str();
    RegisterClassExA(&wc);
  }

  // w x h is the inner area: the system frame is added around it.
  RECT r{0, 0, w, h};
  outer_rect(&r);
  int ow = r.right - r.left, oh = r.bottom - r.top;

  // Centered in the work area. On small screens (800x600, 1024x768) it shrinks to fit.
  RECT work;
  if (!SystemParametersInfoA(SPI_GETWORKAREA, 0, &work, 0))
    work = RECT{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
  int ww = work.right - work.left, wh = work.bottom - work.top;
  if (ow > ww) ow = ww;
  if (oh > wh) oh = wh;
  int x = work.left + (ww - ow) / 2;
  int y = work.top + (wh - oh) / 2;

  g_taskbar_created = RegisterWindowMessageA("TaskbarButtonCreated");
  if (a.unicode)
    g_hwnd = a.create_window_w(kExStyle, cls_w.c_str(), title_w.c_str(), kStyle, x, y, ow, oh, nullptr, nullptr,
                               inst, nullptr);
  else
    g_hwnd = CreateWindowExA(kExStyle, cls_a.c_str(), title_a.c_str(), kStyle, x, y, ow, oh, nullptr, nullptr, inst,
                             nullptr);
  if (!g_hwnd) {
    if (error) *error = "could not create the window";
    return 1;
  }
  // On creation Windows computes the frame without asking: make it do it again, without the title bar.
  if (g_own_title)
    SetWindowPos(g_hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
  if (g_dark) window_set_dark(true);
  if (g_title_colors) apply_title_colors();
  apply_hot_button();
  // Where it was last time, if it still fits on some monitor (otherwise, centered).
  const WindowPlace& p = spec.place;
  RECT pr{p.x, p.y, p.x + p.w, p.y + p.h};
  if (p.w > 0 && p.h > 0 && MonitorFromRect(&pr, MONITOR_DEFAULTTONULL)) {
    WINDOWPLACEMENT wp{};
    wp.length = sizeof(wp);
    // Minimized: when restored it goes back to how it was (maximized or not).
    wp.showCmd = spec.minimized ? SW_SHOWMINNOACTIVE : p.maximized ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL;
    if (spec.minimized && p.maximized) wp.flags = WPF_RESTORETOMAXIMIZED;
    wp.rcNormalPosition = pr;
    SetWindowPlacement(g_hwnd, &wp);
  } else {
    ShowWindow(g_hwnd, spec.minimized ? SW_SHOWMINNOACTIVE : SW_SHOW);
  }
  UpdateWindow(g_hwnd);

  MSG msg{};
  for (;;) {
    BOOL got = a.unicode ? a.get_message_w(&msg, nullptr, 0, 0) : GetMessageA(&msg, nullptr, 0, 0);
    if (got <= 0) break;
    TranslateMessage(&msg);
    if (a.unicode) a.dispatch_w(&msg);
    else DispatchMessageA(&msg);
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
  if (g_hwnd) PostMessageA(g_hwnd, WM_CLOSE, 0, 0);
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
  // DwmSetWindowAttribute(DWMWA_USE_IMMERSIVE_DARK_MODE). dwmapi.dll does not exist on XP or 98: loaded by
  // hand so the .exe does not depend on it. Attribute 20 since Windows 10 20H1, 19 before.
  typedef HRESULT(WINAPI * SetAttr)(HWND, DWORD, LPCVOID, DWORD);
  static const SetAttr set = win_proc<SetAttr>("dwmapi.dll", "DwmSetWindowAttribute");
  if (!set) return;
  BOOL on = dark ? TRUE : FALSE;
  if (FAILED(set(g_hwnd, 20, &on, sizeof(on)))) set(g_hwnd, 19, &on, sizeof(on));
  // Windows does not repaint the title bar until activation changes: force it.
  SetWindowPos(g_hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
  if (GetActiveWindow() == g_hwnd) {
    def_proc(g_hwnd, WM_NCACTIVATE, FALSE, 0);
    def_proc(g_hwnd, WM_NCACTIVATE, TRUE, 0);
  }
}

static DWORD colorref(uint32_t rgb) { return ((rgb >> 16) & 0xFF) | (rgb & 0xFF00) | ((rgb & 0xFF) << 16); }

namespace {
void apply_title_colors() {
  if (!g_hwnd) return;
  // DWMWA_CAPTION_COLOR (35), DWMWA_TEXT_COLOR (36), DWMWA_BORDER_COLOR (34): Windows 11 and later.
  // Before that the call fails and nothing happens. dwmapi.dll is loaded by hand.
  typedef HRESULT(WINAPI * SetAttr)(HWND, DWORD, LPCVOID, DWORD);
  static const SetAttr set = win_proc<SetAttr>("dwmapi.dll", "DwmSetWindowAttribute");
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

// RGBA -> 32-bit HICON (with alpha). nullptr if it failed.
HICON make_icon(const Image& im) {
  if (im.empty()) return nullptr;
  BITMAPV5HEADER bh{};
  bh.bV5Size = sizeof(bh);
  bh.bV5Width = im.w;
  bh.bV5Height = -im.h;  // top-down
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

// ITaskbarList3 comes from COM. ole32 is loaded by hand, like dwmapi: so the .exe does not add imports.
ITaskbarList3* taskbar() {
  static ITaskbarList3* tb = nullptr;
  static bool tried = false;
  if (tried) return tb;
  tried = true;
  typedef HRESULT(WINAPI * CoInit)(LPVOID);
  typedef HRESULT(WINAPI * CoCreate)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID*);
  CoInit init = win_proc<CoInit>("ole32.dll", "CoInitialize");
  CoCreate create = win_proc<CoCreate>("ole32.dll", "CoCreateInstance");
  if (!init || !create) return nullptr;
  init(nullptr);
  static const GUID kClsid = {0x56FDF344, 0xFD6D, 0x11D0, {0x95, 0x8A, 0x00, 0x60, 0x97, 0xC9, 0xA0, 0x90}};
  static const GUID kIid = {0xEA1AFB91, 0x9E28, 0x4B86, {0x90, 0xE9, 0x9E, 0x9F, 0x8A, 0x5E, 0xEF, 0xAF}};
  void* p = nullptr;
  if (FAILED(create(kClsid, nullptr, CLSCTX_INPROC_SERVER, kIid, &p)) || !p) return nullptr;  // 98, XP, Vista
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
  size_t n = g_thumbs.size() > 7 ? 7 : g_thumbs.size();  // Windows takes up to 7
  THUMBBUTTON b[7] = {};
  for (size_t i = 0; i < n; ++i) {
    b[i].dwMask = (THUMBBUTTONMASK)(THB_ICON | THB_TOOLTIP | THB_FLAGS);
    b[i].iId = (UINT)g_thumbs[i].id;
    b[i].hIcon = make_icon(g_thumbs[i].icon);
    b[i].dwFlags = THBF_ENABLED;
    std::wstring tip = widen(g_thumbs[i].tip);
    size_t n_tip = tip.size() < 259 ? tip.size() : 259;
    memcpy(b[i].szTip, tip.c_str(), n_tip * sizeof(wchar_t));
    b[i].szTip[n_tip] = 0;
  }
  HRESULT r = g_thumbs_added ? tb->ThumbBarUpdateButtons(g_hwnd, (UINT)n, b) : tb->ThumbBarAddButtons(g_hwnd, (UINT)n, b);
  if (SUCCEEDED(r)) g_thumbs_added = true;
  for (size_t i = 0; i < n; ++i)
    if (b[i].hIcon) DestroyIcon(b[i].hIcon);  // Windows keeps a copy
}

}  // namespace

void window_set_thumb_buttons(const std::vector<ThumbButton>& buttons) {
  g_thumbs = buttons;
  apply_thumbs();
}

int window_thumb_icon_size() { return GetSystemMetrics(SM_CXSMICON); }

namespace {

// A short click of the button (less than this) was not meant for us: it goes back to the system (the wheel
// opens the link in another tab, the side ones go back and forward).
constexpr DWORD kHotShortMs = 1000;
constexpr UINT WM_HOOK_REPLAY = WM_APP + 7;
DWORD g_hot_down_at = 0;

// Low-level hook: sees the mouse of the whole system (NT only). It only notifies the window and keeps
// the button; everything else passes through at once (Windows removes slow hooks).
LRESULT CALLBACK mouse_hook(int code, WPARAM wp, LPARAM lp) {
  if (code == HC_ACTION && g_hot_button && g_hwnd) {
    const MSLLHOOKSTRUCT* m = (const MSLLHOOKSTRUCT*)lp;
    int b = 0;
    if (wp == WM_XBUTTONDOWN || wp == WM_XBUTTONUP) b = HIWORD(m->mouseData) == XBUTTON1 ? 8 : 9;
    else if (wp == WM_MBUTTONDOWN || wp == WM_MBUTTONUP) b = 2;
    // The click we replay ourselves (SendInput) passes through.
    if (b && b == g_hot_button && !(m->flags & LLMHF_INJECTED)) {
      bool down = wp == WM_XBUTTONDOWN || wp == WM_MBUTTONDOWN;
      PostMessageA(g_hwnd, WM_BICHO_HOTBTN, down ? 1 : 0, 0);
      if (down) g_hot_down_at = m->time;
      else if (m->time - g_hot_down_at < kHotShortMs) PostThreadMessageA(g_hook_tid, WM_HOOK_REPLAY, (WPARAM)b, 0);
      return 1;
    }
  }
  return CallNextHookEx(g_mouse_hook, code, wp, lp);
}

// Gives the short click back to the system: press and release that button where the mouse is.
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
  // The module mouse_hook lives in (gui.dll): the base of the memory it was loaded at (GetModuleHandleEx is XP+).
  MEMORY_BASIC_INFORMATION mbi{};
  VirtualQuery((LPCVOID)(void*)&mouse_hook, &mbi, sizeof(mbi));
  HMODULE mod = (HMODULE)mbi.AllocationBase;
  g_mouse_hook = api().set_hook_w ? api().set_hook_w(WH_MOUSE_LL, mouse_hook, mod, 0) : nullptr;
  MSG m;
  while (GetMessageA(&m, nullptr, 0, 0) > 0) {
    if (m.message == WM_HOOK_REPLAY) replay_click((int)m.wParam);  // outside the hook: input cannot be sent from there
  }
  if (g_mouse_hook) UnhookWindowsHookEx(g_mouse_hook);
  g_mouse_hook = nullptr;
  return 0;
}

void stop_hook_thread() {
  if (!g_hook_thread) return;
  // Just created, it may not have a queue yet: retry for a little while.
  for (int i = 0; i < 50 && !PostThreadMessageA(g_hook_tid, WM_QUIT, 0, 0); ++i) Sleep(10);
  WaitForSingleObject(g_hook_thread, 2000);
  CloseHandle(g_hook_thread);
  g_hook_thread = nullptr;
  g_hook_tid = 0;
}

void apply_hot_button() {
  // The low-level hook (WH_MOUSE_LL) is NT only: on 9x there is no talk button.
  if (!g_hwnd || !api().set_hook_w) return;
  if (g_hot_button && !g_hook_thread) g_hook_thread = CreateThread(nullptr, 0, hook_thread, nullptr, 0, &g_hook_tid);
  else if (!g_hot_button) stop_hook_thread();
}

}  // namespace

void window_set_hot_button(int button) {
  g_hot_button = button == 2 || button == 8 || button == 9 ? button : 0;
  apply_hot_button();
}

void window_set_cursor(MouseCursor c) {
  // A, by number: works on 9x and NT (32513 IDC_IBEAM, 32649 IDC_HAND, 32512 IDC_ARROW).
  HCURSOR h = LoadCursorA(nullptr, MAKEINTRESOURCEA(c == CURSOR_IBEAM ? 32513 : c == CURSOR_HAND ? 32649 : 32512));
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
  // Windows expects \r\n.
  std::string crlf;
  for (char c : utf8) {
    if (c == '\n') crlf += '\r';
    crlf += c;
  }
  // NT: Unicode. 9x: the text in the system code page (CF_UNICODETEXT is not always there).
  if (api().unicode) {
    std::wstring w = widen(crlf);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, (w.size() + 1) * sizeof(wchar_t));
    if (mem) {
      wchar_t* p = (wchar_t*)GlobalLock(mem);
      memcpy(p, w.c_str(), (w.size() + 1) * sizeof(wchar_t));
      GlobalUnlock(mem);
      if (!SetClipboardData(CF_UNICODETEXT, mem)) GlobalFree(mem);
    }
  } else {
    std::string a = to_ansi(crlf);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, a.size() + 1);
    if (mem) {
      char* p = (char*)GlobalLock(mem);
      memcpy(p, a.c_str(), a.size() + 1);
      GlobalUnlock(mem);
      if (!SetClipboardData(CF_TEXT, mem)) GlobalFree(mem);
    }
  }
  CloseClipboard();
}

void clipboard_request() {
  WinEvent e;
  e.type = WinEvent::Paste;
  if (g_hwnd && OpenClipboard(g_hwnd)) {
    if (api().unicode) {
      HANDLE h = GetClipboardData(CF_UNICODETEXT);
      const wchar_t* p = h ? (const wchar_t*)GlobalLock(h) : nullptr;
      if (p) {
        e.text = narrow(p, wcslen(p));
        GlobalUnlock(h);
      }
    } else {
      HANDLE h = GetClipboardData(CF_TEXT);
      const char* p = h ? (const char*)GlobalLock(h) : nullptr;
      if (p) {
        e.text = from_ansi(p, strlen(p));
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
  if (api().shell_execute_w)
    api().shell_execute_w(nullptr, L"open", widen(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
  else
    ShellExecuteA(nullptr, "open", to_ansi(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void window_wake() {
  // Called from other threads: several notifications in a row merge into one message.
  HWND h = g_hwnd;
  if (h && InterlockedExchange(&g_wake_pending, 1) == 0) PostMessageA(h, WM_BICHO_WAKE, 0, 0);
}

void window_raise() {
  if (!g_hwnd) return;
  if (IsIconic(g_hwnd)) ShowWindow(g_hwnd, SW_RESTORE);
  SetForegroundWindow(g_hwnd);
}

// When the dialog opens, it goes to the previous folder.
static int CALLBACK pick_folder_init_w(HWND h, UINT msg, LPARAM, LPARAM data) {
  if (msg == BFFM_INITIALIZED && data) api().send_message_w(h, BFFM_SETSELECTIONW, TRUE, data);
  return 0;
}

static int CALLBACK pick_folder_init_a(HWND h, UINT msg, LPARAM, LPARAM data) {
  if (msg == BFFM_INITIALIZED && data) SendMessageA(h, BFFM_SETSELECTIONA, TRUE, data);
  return 0;
}

bool window_pick_folder(const std::string& title, const std::string& start, std::string* out) {
  const Api& a = api();
  std::string s8 = start;
  while (s8.size() > 3 && (s8.back() == '\\' || s8.back() == '/')) s8.pop_back();
  bool ok = false;
  if (a.unicode && a.browse_folder_w && a.path_from_idlist_w && a.send_message_w) {
    // The new dialog ("new folder" button, resizable) needs OLE on this thread; otherwise, the old one.
    HRESULT ole = OleInitialize(nullptr);
    std::wstring t = widen(title), s = widen(s8);
    BROWSEINFOW bi = {};
    bi.hwndOwner = g_hwnd;
    bi.lpszTitle = t.c_str();
    bi.ulFlags = BIF_RETURNONLYFSDIRS | (SUCCEEDED(ole) ? BIF_NEWDIALOGSTYLE : 0);
    bi.lpfn = pick_folder_init_w;
    bi.lParam = s.empty() ? 0 : (LPARAM)s.c_str();
    LPITEMIDLIST pidl = a.browse_folder_w(&bi);
    if (pidl) {
      wchar_t path[MAX_PATH] = {};
      if (a.path_from_idlist_w(pidl, path) && path[0]) {
        *out = narrow(path, wcslen(path));
        ok = true;
      }
      CoTaskMemFree(pidl);
    }
    if (SUCCEEDED(ole)) OleUninitialize();
  } else {
    std::string t = to_ansi(title), s = to_ansi(s8);
    BROWSEINFOA bi = {};
    bi.hwndOwner = g_hwnd;
    bi.lpszTitle = t.c_str();
    bi.ulFlags = BIF_RETURNONLYFSDIRS;
    bi.lpfn = pick_folder_init_a;
    bi.lParam = s.empty() ? 0 : (LPARAM)s.c_str();
    LPITEMIDLIST pidl = SHBrowseForFolderA(&bi);
    if (pidl) {
      char path[MAX_PATH] = {};
      if (SHGetPathFromIDListA(pidl, path) && path[0]) {
        *out = from_ansi(path, strlen(path));
        ok = true;
      }
      CoTaskMemFree(pidl);
    }
  }
  return ok;
}
