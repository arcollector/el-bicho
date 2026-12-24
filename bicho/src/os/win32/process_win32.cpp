// Starting programs on Windows (98 and later). NT: CreateProcessW (fetched by hand), Unicode arguments;
// 9x: CreateProcessA, arguments in the system code page.
#include <windows.h>

#include "core/i18n.h"
#include "os/process.h"
#include "os/win32/utf16.h"

namespace {

// Quoting as CommandLineToArgvW reads it: backslashes before a quote are doubled.
std::wstring quote(const std::wstring& a) {
  if (!a.empty() && a.find_first_of(L" \t\"") == std::wstring::npos) return a;
  std::wstring out = L"\"";
  size_t slashes = 0;
  for (wchar_t c : a) {
    if (c == L'\\') {
      ++slashes;
      out += c;
    } else if (c == L'"') {
      out.append(slashes + 1, L'\\');  // 2n+1 backslashes before a quote
      out += c;
      slashes = 0;
    } else {
      slashes = 0;
      out += c;
    }
  }
  out.append(slashes, L'\\');  // trailing ones are doubled before the closing quote
  out += L'"';
  return out;
}

typedef BOOL(WINAPI* CreateW)(LPCWSTR, LPWSTR, LPSECURITY_ATTRIBUTES, LPSECURITY_ATTRIBUTES, BOOL, DWORD, LPVOID,
                              LPCWSTR, LPSTARTUPINFOW, LPPROCESS_INFORMATION);
CreateW create_w() {
  static const CreateW f = win_is_nt() ? win_proc<CreateW>("kernel32.dll", "CreateProcessW") : nullptr;
  return f;
}

// Runs the command line (UTF-16 here; on 9x converted to ANSI). exe may be empty (taken from the command).
BOOL create_process(const std::wstring& exe, std::wstring& cmd, BOOL inherit, DWORD flags, const std::wstring& dir,
                    HANDLE out, PROCESS_INFORMATION* pi) {
  if (create_w()) {
    STARTUPINFOW si{};
    si.cb = sizeof si;
    if (out) {
      si.dwFlags = STARTF_USESTDHANDLES;
      si.hStdOutput = out;
      si.hStdError = out;
    }
    return create_w()(exe.empty() ? nullptr : exe.c_str(), &cmd[0], nullptr, nullptr, inherit, flags, nullptr,
                      dir.empty() ? nullptr : dir.c_str(), &si, pi);
  }
  STARTUPINFOA si{};
  si.cb = sizeof si;
  if (out) {
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = out;
    si.hStdError = out;
  }
  std::string a_exe = to_ansi(narrow(exe)), a_cmd = to_ansi(narrow(cmd)), a_dir = to_ansi(narrow(dir));
  return CreateProcessA(a_exe.empty() ? nullptr : a_exe.c_str(), &a_cmd[0], nullptr, nullptr, inherit, flags, nullptr,
                        a_dir.empty() ? nullptr : a_dir.c_str(), &si, pi);
}

}  // namespace

bool spawn_process(const std::string& exe, const std::vector<std::string>& args, std::string* err) {
  std::wstring wexe = widen(exe);
  std::wstring cmd = quote(wexe);
  for (const std::string& a : args) cmd += L" " + quote(widen(a));
  PROCESS_INFORMATION pi{};
  // The working directory is the program's: Winamp looks for its plugins there.
  std::wstring dir;
  size_t cut = wexe.find_last_of(L"\\/");
  if (cut != std::wstring::npos) dir = wexe.substr(0, cut);
  if (!create_process(wexe, cmd, FALSE, 0, dir, nullptr, &pi)) {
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
  // The child must not inherit our end of the pipe. 9x has no SetHandleInformation: a non-inheritable copy.
  HANDLE self = GetCurrentProcess(), rd2 = nullptr;
  if (DuplicateHandle(self, rd, self, &rd2, 0, FALSE, DUPLICATE_SAME_ACCESS)) {
    CloseHandle(rd);
    rd = rd2;
  }
  std::wstring cmd = quote(widen(exe));
  for (const std::string& a : args) cmd += L" " + quote(widen(a));
  PROCESS_INFORMATION pi{};
  BOOL ok = create_process(std::wstring(), cmd, TRUE, CREATE_NO_WINDOW, std::wstring(), wr, &pi);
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
