#pragma once
// Windows only. Text at the Windows API boundary. The whole program speaks UTF-8; Windows, depending on which:
//   - NT (2000, XP and newer): UTF-16, the W functions.
//   - 9x (95, 98, Me) and Win32s: the system code page (ANSI), the A functions. The W functions exist in
//     the 9x DLLs but do nothing (they return an error), so they are not used there.
// UTF-8 <-> UTF-16 is done by hand: MultiByteToWideChar(CP_UTF8) does not work on Windows 95.
#include <windows.h>

#include <cstdint>
#include <string>

// NT or 9x/Win32s. GetVersion() has the top bit set on 9x and Win32s.
inline bool win_is_nt() {
  static const bool nt = (GetVersion() & 0x80000000u) == 0;
  return nt;
}

inline std::wstring widen(const std::string& s) {
  std::wstring w;
  w.reserve(s.size());
  size_t i = 0, n = s.size();
  while (i < n) {
    uint32_t c = (unsigned char)s[i];
    int extra = c < 0x80 ? 0 : (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : (c >> 3) == 30 ? 3 : -1;
    if (extra < 0 || i + extra >= n) {  // invalid or truncated byte
      w += (wchar_t)0xFFFD;
      ++i;
      continue;
    }
    if (extra > 0) {
      c &= 0x3F >> extra;
      bool ok = true;
      for (int k = 1; k <= extra; ++k) {
        unsigned char b = (unsigned char)s[i + k];
        if ((b & 0xC0) != 0x80) ok = false;
        c = (c << 6) | (b & 0x3F);
      }
      if (!ok) {
        w += (wchar_t)0xFFFD;
        ++i;
        continue;
      }
    }
    i += extra + 1;
    if (c >= 0x10000 && c <= 0x10FFFF) {
      c -= 0x10000;
      w += (wchar_t)(0xD800 + (c >> 10));
      w += (wchar_t)(0xDC00 + (c & 0x3FF));
    } else {
      w += (wchar_t)c;
    }
  }
  return w;
}

inline std::string narrow(const wchar_t* w, size_t len) {
  std::string s;
  s.reserve(len);
  for (size_t i = 0; i < len; ++i) {
    uint32_t c = (uint16_t)w[i];
    if (c >= 0xD800 && c <= 0xDBFF && i + 1 < len && (uint16_t)w[i + 1] >= 0xDC00 && (uint16_t)w[i + 1] <= 0xDFFF) {
      c = 0x10000 + ((c - 0xD800) << 10) + ((uint16_t)w[i + 1] - 0xDC00);
      ++i;
    } else if (c >= 0xD800 && c <= 0xDFFF) {
      c = 0xFFFD;
    }
    if (c < 0x80) {
      s += (char)c;
    } else if (c < 0x800) {
      s += (char)(0xC0 | (c >> 6));
      s += (char)(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
      s += (char)(0xE0 | (c >> 12));
      s += (char)(0x80 | ((c >> 6) & 0x3F));
      s += (char)(0x80 | (c & 0x3F));
    } else {
      s += (char)(0xF0 | (c >> 18));
      s += (char)(0x80 | ((c >> 12) & 0x3F));
      s += (char)(0x80 | ((c >> 6) & 0x3F));
      s += (char)(0x80 | (c & 0x3F));
    }
  }
  return s;
}

inline std::string narrow(const std::wstring& w) { return narrow(w.data(), w.size()); }

// UTF-8 -> ANSI (the system code page, CP_ACP). Whatever does not fit becomes '?'.
inline std::string to_ansi(const std::string& utf8) {
  std::wstring w = widen(utf8);
  if (w.empty()) return std::string();
  int n = WideCharToMultiByte(CP_ACP, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
  if (n <= 0) return std::string();
  std::string s((size_t)n, '\0');
  WideCharToMultiByte(CP_ACP, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
  return s;
}

// ANSI -> UTF-8.
inline std::string from_ansi(const char* a, size_t len) {
  if (!len) return std::string();
  int n = MultiByteToWideChar(CP_ACP, 0, a, (int)len, nullptr, 0);
  if (n <= 0) return std::string();
  std::wstring w((size_t)n, L'\0');
  MultiByteToWideChar(CP_ACP, 0, a, (int)len, &w[0], n);
  return narrow(w);
}

// A function from a system DLL, if it exists (nullptr otherwise). For whatever is not in every
// version: the .exe does not import it, so it still starts where it is missing.
template <class F>
inline F win_proc(const char* dll, const char* name) {
  HMODULE m = GetModuleHandleA(dll);
  if (!m) m = LoadLibraryA(dll);
  return m ? (F)(void*)GetProcAddress(m, name) : nullptr;
}
