#include <windows.h>

#include "core/i18n.h"
#include "os/process.h"
#include "os/win32/utf16.h"

namespace {

// Comillas de CommandLineToArgvW: las barras antes de una comilla se duplican.
std::wstring quote(const std::wstring& a) {
  if (!a.empty() && a.find_first_of(L" \t\"") == std::wstring::npos) return a;
  std::wstring out = L"\"";
  size_t slashes = 0;
  for (wchar_t c : a) {
    if (c == L'\\') {
      ++slashes;
      out += c;
    } else if (c == L'"') {
      out.append(slashes + 1, L'\\');  // 2n+1 barras antes de una comilla
      out += c;
      slashes = 0;
    } else {
      slashes = 0;
      out += c;
    }
  }
  out.append(slashes, L'\\');  // las del final se duplican antes de la comilla de cierre
  out += L'"';
  return out;
}

}  // namespace

bool spawn_process(const std::string& exe, const std::vector<std::string>& args, std::string* err) {
  std::wstring wexe = widen(exe);
  std::wstring cmd = quote(wexe);
  for (const std::string& a : args) cmd += L" " + quote(widen(a));
  STARTUPINFOW si{};
  si.cb = sizeof si;
  PROCESS_INFORMATION pi{};
  // El directorio de trabajo es el del programa: Winamp busca sus plugins ahí.
  std::wstring dir;
  size_t cut = wexe.find_last_of(L"\\/");
  if (cut != std::wstring::npos) dir = wexe.substr(0, cut);
  if (!CreateProcessW(wexe.c_str(), &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, dir.empty() ? nullptr : dir.c_str(),
                      &si, &pi)) {
    if (err) {
      DWORD e = GetLastError();
      *err = e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND ? t("os.not_found") : t("os.wont_start", {{"code", std::to_string(e)}});
    }
    return false;
  }
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  return true;
}

bool run_capture(const std::string& exe, const std::vector<std::string>& args, std::string& out, int timeout_ms,
                 const std::atomic<bool>* cancel) {
  out.clear();
  SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
  HANDLE rd = nullptr, wr = nullptr;
  if (!CreatePipe(&rd, &wr, &sa, 0)) return false;
  SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
  std::wstring cmd = quote(widen(exe));
  for (const std::string& a : args) cmd += L" " + quote(widen(a));
  STARTUPINFOW si{};
  si.cb = sizeof si;
  si.dwFlags = STARTF_USESTDHANDLES;
  si.hStdOutput = wr;
  si.hStdError = wr;
  PROCESS_INFORMATION pi{};
  BOOL ok = CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
  CloseHandle(wr);
  if (!ok) {
    CloseHandle(rd);
    return false;
  }
  char buf[4096];
  DWORD n = 0;
  DWORD start = GetTickCount();
  for (;;) {
    DWORD avail = 0;
    if (PeekNamedPipe(rd, nullptr, 0, nullptr, &avail, nullptr) && avail) {
      if (ReadFile(rd, buf, sizeof buf, &n, nullptr) && n) out.append(buf, n);
      continue;
    }
    if (WaitForSingleObject(pi.hProcess, 20) == WAIT_OBJECT_0) {
      while (PeekNamedPipe(rd, nullptr, 0, nullptr, &avail, nullptr) && avail &&
             ReadFile(rd, buf, sizeof buf, &n, nullptr) && n)
        out.append(buf, n);
      break;
    }
    if ((int)(GetTickCount() - start) > timeout_ms || (cancel && *cancel)) {
      TerminateProcess(pi.hProcess, 1);
      break;
    }
  }
  DWORD code = 1;
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  CloseHandle(rd);
  return code == 0;
}
