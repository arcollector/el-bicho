#pragma once
// UTF-8 <-> UTF-16 en los bordes con la API de Windows (todo el programa habla UTF-8).
#include <windows.h>

#include <string>

inline std::wstring widen(const std::string& s) {
  if (s.empty()) return std::wstring();
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
  std::wstring w(n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
  return w;
}

inline std::string narrow(const wchar_t* w, size_t len) {
  if (!len) return std::string();
  int n = WideCharToMultiByte(CP_UTF8, 0, w, (int)len, nullptr, 0, nullptr, nullptr);
  std::string s(n, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w, (int)len, &s[0], n, nullptr, nullptr);
  return s;
}

inline std::string narrow(const std::wstring& w) { return narrow(w.data(), w.size()); }
