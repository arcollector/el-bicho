// Files, folders and threads on Windows (98 and later). The program speaks UTF-8.
//   NT (2000, XP and newer): the W API, fetched by hand (so the .exe does not import it), with UTF-16 paths:
//     accents and any language work, and long paths with the \\?\ prefix.
//   9x (98, Me): the A API, with paths in the system code page (the W functions exist there but do nothing).
//     What 9x lacks (MoveFileEx, FILE_APPEND_DATA, SHGetFolderPath, GetUserDefaultUILanguage) is replaced.
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <new>

#include "core/i18n.h"
#include "gui/win_text.h"
#include "os/fs.h"
#include "os/thread.h"

namespace {

// The W functions, only on NT (see above).
struct WApi {
  HANDLE(WINAPI* find_first)(LPCWSTR, LPWIN32_FIND_DATAW) = nullptr;
  BOOL(WINAPI* find_next)(HANDLE, LPWIN32_FIND_DATAW) = nullptr;
  BOOL(WINAPI* attributes_ex)(LPCWSTR, GET_FILEEX_INFO_LEVELS, LPVOID) = nullptr;
  DWORD(WINAPI* full_path)(LPCWSTR, DWORD, LPWSTR, LPWSTR*) = nullptr;
  HANDLE(WINAPI* create_file)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE) = nullptr;
  BOOL(WINAPI* move_file_ex)(LPCWSTR, LPCWSTR, DWORD) = nullptr;
  BOOL(WINAPI* delete_file)(LPCWSTR) = nullptr;
  BOOL(WINAPI* create_dir)(LPCWSTR, LPSECURITY_ATTRIBUTES) = nullptr;
  BOOL(WINAPI* remove_dir)(LPCWSTR) = nullptr;
  DWORD(WINAPI* module_file)(HMODULE, LPWSTR, DWORD) = nullptr;
  DWORD(WINAPI* temp_path)(DWORD, LPWSTR) = nullptr;
  UINT(WINAPI* drive_type)(LPCWSTR) = nullptr;
  int(WINAPI* compare)(LCID, DWORD, LPCWSTR, int, LPCWSTR, int) = nullptr;
  LPWSTR(WINAPI* command_line)() = nullptr;
  LPWSTR*(WINAPI* argv)(LPCWSTR, int*) = nullptr;
  HRESULT(WINAPI* folder_path)(HWND, int, HANDLE, DWORD, LPWSTR) = nullptr;
  LONG(WINAPI* reg_open)(HKEY, LPCWSTR, DWORD, REGSAM, PHKEY) = nullptr;
  LONG(WINAPI* reg_create)(HKEY, LPCWSTR, DWORD, LPWSTR, DWORD, REGSAM, LPSECURITY_ATTRIBUTES, PHKEY, LPDWORD) = nullptr;
  LONG(WINAPI* reg_query)(HKEY, LPCWSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD) = nullptr;
  LONG(WINAPI* reg_set)(HKEY, LPCWSTR, DWORD, DWORD, const BYTE*, DWORD) = nullptr;
  LONG(WINAPI* reg_delete)(HKEY, LPCWSTR) = nullptr;
  bool ok = false;  // NT and every one of the above is there
};

const WApi& wapi() {
  static const WApi a = [] {
    WApi r;
    if (!win_is_nt()) return r;
    const char* k = "kernel32.dll";
    r.find_first = win_proc<decltype(r.find_first)>(k, "FindFirstFileW");
    r.find_next = win_proc<decltype(r.find_next)>(k, "FindNextFileW");
    r.attributes_ex = win_proc<decltype(r.attributes_ex)>(k, "GetFileAttributesExW");
    r.full_path = win_proc<decltype(r.full_path)>(k, "GetFullPathNameW");
    r.create_file = win_proc<decltype(r.create_file)>(k, "CreateFileW");
    r.move_file_ex = win_proc<decltype(r.move_file_ex)>(k, "MoveFileExW");
    r.delete_file = win_proc<decltype(r.delete_file)>(k, "DeleteFileW");
    r.create_dir = win_proc<decltype(r.create_dir)>(k, "CreateDirectoryW");
    r.remove_dir = win_proc<decltype(r.remove_dir)>(k, "RemoveDirectoryW");
    r.module_file = win_proc<decltype(r.module_file)>(k, "GetModuleFileNameW");
    r.temp_path = win_proc<decltype(r.temp_path)>(k, "GetTempPathW");
    r.drive_type = win_proc<decltype(r.drive_type)>(k, "GetDriveTypeW");
    r.compare = win_proc<decltype(r.compare)>(k, "CompareStringW");
    r.command_line = win_proc<decltype(r.command_line)>(k, "GetCommandLineW");
    r.argv = win_proc<decltype(r.argv)>("shell32.dll", "CommandLineToArgvW");
    r.folder_path = win_proc<decltype(r.folder_path)>("shell32.dll", "SHGetFolderPathW");
    const char* a = "advapi32.dll";
    r.reg_open = win_proc<decltype(r.reg_open)>(a, "RegOpenKeyExW");
    r.reg_create = win_proc<decltype(r.reg_create)>(a, "RegCreateKeyExW");
    r.reg_query = win_proc<decltype(r.reg_query)>(a, "RegQueryValueExW");
    r.reg_set = win_proc<decltype(r.reg_set)>(a, "RegSetValueExW");
    r.reg_delete = win_proc<decltype(r.reg_delete)>(a, "RegDeleteValueW");
    r.ok = r.find_first && r.find_next && r.attributes_ex && r.full_path && r.create_file && r.move_file_ex &&
           r.delete_file && r.create_dir && r.remove_dir && r.module_file && r.temp_path && r.drive_type &&
           r.compare && r.reg_open && r.reg_create && r.reg_query && r.reg_set && r.reg_delete;
    return r;
  }();
  return a;
}

bool nt() { return wapi().ok; }

// 100 ns since 1601 -> seconds since 1970.
int64_t filetime_to_unix(const FILETIME& ft) {
  int64_t t = ((int64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
  return t / 10000000 - 11644473600LL;
}

std::string win_error(DWORD e) {
  switch (e) {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND: return t("os.not_found");
    case ERROR_ACCESS_DENIED: return t("os.no_permission");
    case ERROR_NOT_READY: return t("os.drive_not_ready");
    case ERROR_DIRECTORY: return t("os.not_folder");
    case ERROR_BAD_NETPATH:
    case ERROR_NETNAME_DELETED: return t("os.no_network");
    default: break;
  }
  char buf[32];
  std::snprintf(buf, sizeof buf, "error %lu", (unsigned long)e);
  return buf;
}

// NT: paths longer than 260 characters work in the W API with the \\?\ prefix (XP included).
std::wstring long_path(const std::string& p) {
  std::wstring w = widen(p);
  for (wchar_t& c : w)
    if (c == L'/') c = L'\\';
  if (w.size() < MAX_PATH - 12 || w.rfind(L"\\\\", 0) == 0) return w;
  if (w.size() > 2 && w[1] == L':') return L"\\\\?\\" + w;
  return w;
}

// 9x: the path in the system code page.
std::string ansi_path(const std::string& p) {
  std::string a = to_ansi(p);
  for (char& c : a)
    if (c == '/') c = '\\';
  return a;
}

bool is_sep(char c) { return c == '\\' || c == '/'; }

HANDLE open_file(const std::string& path, DWORD access, DWORD share, DWORD disposition, DWORD flags) {
  if (nt()) return wapi().create_file(long_path(path).c_str(), access, share, nullptr, disposition, flags, nullptr);
  return CreateFileA(ansi_path(path).c_str(), access, share, nullptr, disposition, flags, nullptr);
}

bool delete_path(const std::string& path) {
  return nt() ? wapi().delete_file(long_path(path).c_str()) != 0 : DeleteFileA(ansi_path(path).c_str()) != 0;
}

// Replaces `to` with `from`. 9x has no MoveFileEx: delete the old one, then move.
bool replace_file(const std::string& from, const std::string& to, bool write_through) {
  if (nt())
    return wapi().move_file_ex(long_path(from).c_str(), long_path(to).c_str(),
                               MOVEFILE_REPLACE_EXISTING | (write_through ? MOVEFILE_WRITE_THROUGH : 0)) != 0;
  std::string f = ansi_path(from), t = ansi_path(to);
  DeleteFileA(t.c_str());
  return MoveFileA(f.c_str(), t.c_str()) != 0;
}

// A special folder (CSIDL_APPDATA, CSIDL_PERSONAL). 9x: SHGetSpecialFolderPathA (shell32 4.71, in 98).
std::string special_folder(int csidl) {
  if (nt() && wapi().folder_path) {
    wchar_t buf[MAX_PATH] = {};
    if (SUCCEEDED(wapi().folder_path(nullptr, csidl, nullptr, 0, buf))) return narrow(buf, wcslen(buf));
    return "";
  }
  typedef BOOL(WINAPI * SpecialA)(HWND, LPSTR, int, BOOL);
  static const SpecialA special = win_proc<SpecialA>("shell32.dll", "SHGetSpecialFolderPathA");
  char buf[MAX_PATH] = {};
  if (special && special(nullptr, buf, csidl, TRUE) && buf[0]) return from_ansi(buf, strlen(buf));
  return "";
}

UINT drive_type(char letter) {
  if (nt()) {
    wchar_t root[4] = {(wchar_t)letter, L':', L'\\', 0};
    return wapi().drive_type(root);
  }
  char root[4] = {letter, ':', '\\', 0};
  return GetDriveTypeA(root);
}

}  // namespace

bool list_dir(const std::string& path, std::vector<DirEntry>& out, std::string* err) {
  out.clear();
  // No "insert a disk in the drive" dialog for a CD drive or an empty card reader.
  UINT old_mode = SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
  auto add = [&](const std::string& name, DWORD attr, DWORD size_hi, DWORD size_lo, const FILETIME& mtime) {
    DirEntry d;
    d.name = name;
    d.is_dir = (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
    d.is_link = (attr & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
    d.hidden = (attr & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) != 0;
    d.size = ((int64_t)size_hi << 32) | size_lo;
    d.mtime = filetime_to_unix(mtime);
    out.push_back(std::move(d));
  };
  HANDLE h;
  if (nt()) {
    std::wstring pat = long_path(path);
    if (!pat.empty() && pat.back() != L'\\') pat += L'\\';
    pat += L'*';
    WIN32_FIND_DATAW fd;
    h = wapi().find_first(pat.c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
      do {
        const wchar_t* n = fd.cFileName;
        if (n[0] == L'.' && (n[1] == 0 || (n[1] == L'.' && n[2] == 0))) continue;
        add(narrow(n, wcslen(n)), fd.dwFileAttributes, fd.nFileSizeHigh, fd.nFileSizeLow, fd.ftLastWriteTime);
      } while (wapi().find_next(h, &fd));
    }
  } else {
    std::string pat = ansi_path(path);
    if (!pat.empty() && pat.back() != '\\') pat += '\\';
    pat += '*';
    WIN32_FIND_DATAA fd;
    h = FindFirstFileA(pat.c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
      do {
        const char* n = fd.cFileName;
        if (n[0] == '.' && (n[1] == 0 || (n[1] == '.' && n[2] == 0))) continue;
        add(from_ansi(n, strlen(n)), fd.dwFileAttributes, fd.nFileSizeHigh, fd.nFileSizeLow, fd.ftLastWriteTime);
      } while (FindNextFileA(h, &fd));
    }
  }
  if (h == INVALID_HANDLE_VALUE) {
    DWORD e = GetLastError();
    SetErrorMode(old_mode);
    if (e == ERROR_FILE_NOT_FOUND || e == ERROR_NO_MORE_FILES) return true;  // empty folder (an empty drive's root)
    if (err) *err = win_error(e);
    return false;
  }
  FindClose(h);
  SetErrorMode(old_mode);
  return true;
}

FileInfo file_info(const std::string& path) {
  FileInfo fi;
  WIN32_FILE_ATTRIBUTE_DATA a;
  UINT old_mode = SetErrorMode(SEM_FAILCRITICALERRORS);
  BOOL ok = nt() ? wapi().attributes_ex(long_path(path).c_str(), GetFileExInfoStandard, &a)
                 : GetFileAttributesExA(ansi_path(path).c_str(), GetFileExInfoStandard, &a);
  SetErrorMode(old_mode);
  if (!ok) return fi;
  fi.exists = true;
  fi.is_dir = (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
  fi.size = ((int64_t)a.nFileSizeHigh << 32) | a.nFileSizeLow;
  fi.mtime = filetime_to_unix(a.ftLastWriteTime);
  return fi;
}

std::string absolute_path(const std::string& p) {
  if (p.empty()) return p;
  if (nt()) {
    std::wstring w = widen(p);
    DWORD n = wapi().full_path(w.c_str(), 0, nullptr, nullptr);
    if (!n) return p;
    std::wstring out(n, L'\0');
    n = wapi().full_path(w.c_str(), n, &out[0], nullptr);
    if (!n || n >= out.size()) return p;
    out.resize(n);
    return narrow(out);
  }
  std::string a = ansi_path(p);
  char buf[MAX_PATH * 2];
  DWORD n = GetFullPathNameA(a.c_str(), sizeof buf, buf, nullptr);
  if (!n || n >= sizeof buf) return p;
  return from_ansi(buf, n);
}

bool FileReader::open(const std::string& path) {
  close();
  HANDLE h = open_file(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN);
  if (h == INVALID_HANDLE_VALUE) return false;
  h_ = (intptr_t)h;
  return true;
}

long FileReader::read(char* buf, size_t n) {
  if (h_ == -1) return -1;
  DWORD got = 0;
  if (!ReadFile((HANDLE)h_, buf, (DWORD)std::min<size_t>(n, 1u << 30), &got, nullptr)) return -1;
  return (long)got;
}

void FileReader::close() {
  if (h_ != -1) CloseHandle((HANDLE)h_);
  h_ = -1;
}

bool FileWriter::open(const std::string& path) {
  close();
  HANDLE h = open_file(path, GENERIC_WRITE, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN);
  if (h == INVALID_HANDLE_VALUE) return false;
  h_ = (intptr_t)h;
  return true;
}

bool FileWriter::write(const char* data, size_t n) {
  if (h_ == -1) return false;
  while (n > 0) {
    DWORD put = 0;
    if (!WriteFile((HANDLE)h_, data, (DWORD)std::min<size_t>(n, 1u << 30), &put, nullptr) || !put) return false;
    data += put;
    n -= put;
  }
  return true;
}

void FileWriter::close() {
  if (h_ != -1) CloseHandle((HANDLE)h_);
  h_ = -1;
}

bool rename_file(const std::string& from, const std::string& to) { return replace_file(from, to, false); }

bool read_file(const std::string& path, std::string& out, size_t max) {
  out.clear();
  HANDLE h = open_file(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN);
  if (h == INVALID_HANDLE_VALUE) return false;
  char buf[65536];
  DWORD got = 0;
  bool ok = true;
  while (out.size() < max) {
    DWORD want = (DWORD)std::min<size_t>(sizeof buf, max - out.size());
    if (!ReadFile(h, buf, want, &got, nullptr)) {
      ok = false;
      break;
    }
    if (!got) break;
    out.append(buf, got);
  }
  CloseHandle(h);
  return ok;
}

bool write_file_atomic(const std::string& path, const std::string& data) {
  std::string tmp = path + ".tmp";
  HANDLE h = open_file(tmp, GENERIC_WRITE, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL);
  if (h == INVALID_HANDLE_VALUE) return false;
  DWORD put = 0;
  bool ok = data.empty() || (WriteFile(h, data.data(), (DWORD)data.size(), &put, nullptr) && put == data.size());
  ok = FlushFileBuffers(h) && ok;
  CloseHandle(h);
  if (ok) ok = replace_file(tmp, path, true);
  if (!ok) delete_path(tmp);
  return ok;
}

bool append_file(const std::string& path, const std::string& data) {
  // NT: FILE_APPEND_DATA (every write goes to the end, even with another writer). 9x: open and go to the end.
  HANDLE h = nt() ? open_file(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL)
                  : open_file(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL);
  if (h == INVALID_HANDLE_VALUE) return false;
  if (!nt()) SetFilePointer(h, 0, nullptr, FILE_END);
  DWORD put = 0;
  bool ok = data.empty() || (WriteFile(h, data.data(), (DWORD)data.size(), &put, nullptr) && put == data.size());
  CloseHandle(h);
  return ok;
}

bool make_dirs(const std::string& path) {
  std::string p = clean_path(path);
  if (p.empty()) return false;
  FileInfo fi = file_info(p);
  if (fi.exists) return fi.is_dir;
  std::string parent = path_parent(p);
  if (!parent.empty() && parent != p && !make_dirs(parent)) return false;
  BOOL ok = nt() ? wapi().create_dir(long_path(p).c_str(), nullptr) : CreateDirectoryA(ansi_path(p).c_str(), nullptr);
  return ok || GetLastError() == ERROR_ALREADY_EXISTS;
}

bool remove_file(const std::string& path) { return delete_path(path); }

std::string exe_dir() {
  if (nt()) {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = wapi().module_file(nullptr, buf, MAX_PATH * 2);
    return path_parent(narrow(buf, n));
  }
  char buf[MAX_PATH];
  DWORD n = GetModuleFileNameA(nullptr, buf, MAX_PATH);
  return path_parent(from_ansi(buf, n));
}

std::string home_dir() {
  std::string d = special_folder(CSIDL_PERSONAL);
  return d.empty() ? "C:\\" : d;
}

std::string data_dir() {
  // Installed (the installer leaves "installed" next to the .exe): always %APPDATA%\bicho, per user.
  // Otherwise portable: next to the .exe if it can be written there. Tested by creating a file.
  std::string dir = exe_dir();
  bool installed = file_info(join_path(dir, "installed")).exists;
  std::string probe = join_path(dir, "bicho.write-test");
  HANDLE h = installed ? INVALID_HANDLE_VALUE : open_file(probe, GENERIC_WRITE, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY);
  if (h != INVALID_HANDLE_VALUE) {
    CloseHandle(h);
    delete_path(probe);
    return dir;
  }
  std::string app = special_folder(CSIDL_APPDATA);
  if (!app.empty()) {
    std::string d = join_path(app, "bicho");
    make_dirs(d);
    return d;
  }
  return dir;
}

std::vector<std::string> all_disk_roots() {
  std::vector<std::string> out;
  DWORD mask = GetLogicalDrives();
  for (int i = 2; i < 26; ++i) {  // from C: (A: and B: are floppy drives)
    if (!(mask & (1u << i))) continue;
    char letter = (char)('A' + i);
    if (drive_type(letter) == DRIVE_FIXED) out.push_back(std::string(1, letter) + ":\\");
  }
  return out;
}

std::string clean_path(const std::string& in) {
  std::string p;
  p.reserve(in.size());
  for (char c : in) {
    if (is_sep(c)) {
      // "\\server\share": the two leading slashes are kept.
      if (!p.empty() && p.back() == '\\' && p.size() > 1) continue;
      p += '\\';
    } else {
      p += c;
    }
  }
  while (p.size() > 1 && p.back() == '\\' && !(p.size() == 3 && p[1] == ':')) p.pop_back();
  if (p.size() == 2 && p[1] == ':') p += '\\';
  return p;
}

std::string join_path(const std::string& a, const std::string& b) {
  if (a.empty()) return b;
  if (is_sep(a.back())) return a + b;
  return a + '\\' + b;
}

std::string path_name(const std::string& p) {
  size_t e = p.size();
  while (e > 0 && is_sep(p[e - 1])) --e;
  size_t s = e;
  while (s > 0 && !is_sep(p[s - 1])) --s;
  return p.substr(s, e - s);
}

std::string path_parent(const std::string& p) {
  size_t e = p.size();
  while (e > 0 && is_sep(p[e - 1])) --e;
  while (e > 0 && !is_sep(p[e - 1])) --e;
  if (e == 0) return "";
  if (e == 3 && p[1] == ':') return p.substr(0, 3);  // "C:\"
  while (e > 1 && is_sep(p[e - 1])) --e;
  return p.substr(0, e);
}

namespace {
// Case-insensitive comparison of the first `n` characters (-1: all), the way Windows compares file names.
// NT: Unicode, invariant locale. 9x: in the system code page.
bool same_ignoring_case(const std::string& a, const std::string& b, bool prefix_only) {
  if (nt()) {
    std::wstring wa = widen(a), wb = widen(b);
    int n = prefix_only ? (int)wb.size() : -1;
    if (prefix_only && wa.size() < wb.size()) return false;
    return wapi().compare(LOCALE_INVARIANT, NORM_IGNORECASE, wa.c_str(), n, wb.c_str(), n) == CSTR_EQUAL;
  }
  std::string aa = to_ansi(a), ab = to_ansi(b);
  int n = prefix_only ? (int)ab.size() : -1;
  if (prefix_only && aa.size() < ab.size()) return false;
  return CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, aa.c_str(), n, ab.c_str(), n) == CSTR_EQUAL;
}
}  // namespace

bool path_equal(const std::string& a, const std::string& b) {
  return same_ignoring_case(clean_path(a), clean_path(b), false);
}

bool path_under(const std::string& p0, const std::string& root0, std::string* rel) {
  std::string p = clean_path(p0), root = clean_path(root0);
  if (p.size() < root.size() || !same_ignoring_case(p, root, true)) return false;
  // Same characters, so in UTF-8 the root is the first root.size() bytes of p only if they match byte by byte
  // after case folding of ASCII; for the cut, count the root's characters in p.
  size_t cut = 0, chars = 0, root_chars = 0;
  for (unsigned char c : root)
    if ((c & 0xC0) != 0x80) ++root_chars;
  while (cut < p.size() && chars < root_chars) {
    ++cut;
    while (cut < p.size() && ((unsigned char)p[cut] & 0xC0) == 0x80) ++cut;
    ++chars;
  }
  if (p.size() > cut) {
    if (root.back() != '\\') {
      if (p[cut] != '\\') return false;
      ++cut;
    }
  }
  if (rel) *rel = p.substr(cut);
  return true;
}

std::vector<std::string> utf8_args(int argc, char** argv) {
  std::vector<std::string> out;
  int n = 0;
  LPWSTR* w = nt() && wapi().argv && wapi().command_line ? wapi().argv(wapi().command_line(), &n) : nullptr;
  if (!w) {
    // 9x: argv comes in the system code page.
    for (int i = 0; i < argc; ++i) out.push_back(from_ansi(argv[i], strlen(argv[i])));
    return out;
  }
  for (int i = 0; i < n; ++i) out.push_back(narrow(w[i], wcslen(w[i])));
  LocalFree(w);
  return out;
}

void console_utf8() { SetConsoleOutputCP(CP_UTF8); }

// --- Threads --------------------------------------------------------------------

static_assert(sizeof(CRITICAL_SECTION) <= 64, "Mutex::storage_ too small");

Mutex::Mutex() { InitializeCriticalSection(new (storage_) CRITICAL_SECTION); }
Mutex::~Mutex() { DeleteCriticalSection(reinterpret_cast<CRITICAL_SECTION*>(storage_)); }
void Mutex::lock() { EnterCriticalSection(reinterpret_cast<CRITICAL_SECTION*>(storage_)); }
void Mutex::unlock() { LeaveCriticalSection(reinterpret_cast<CRITICAL_SECTION*>(storage_)); }

struct ThreadEntry {
  static DWORD WINAPI run(LPVOID p) {
    Thread::entry(static_cast<Thread*>(p));
    return 0;
  }
};

bool Thread::start(std::function<void()> fn) {
  join();
  fn_ = std::move(fn);
  // 1 MB of stack: TagLib and SQLite do not need more. 9x wants a thread id pointer.
  DWORD id = 0;
  handle_ = CreateThread(nullptr, 1 << 20, ThreadEntry::run, this, 0, &id);
  return handle_ != nullptr;
}

void Thread::join() {
  if (!handle_) return;
  WaitForSingleObject((HANDLE)handle_, INFINITE);
  CloseHandle((HANDLE)handle_);
  handle_ = nullptr;
}

Thread::~Thread() { join(); }

void sleep_ms(int ms) { Sleep((DWORD)ms); }

bool remove_tree(const std::string& path) {
  auto remove_dir = [](const std::string& p) {
    return nt() ? wapi().remove_dir(long_path(p).c_str()) != 0 : RemoveDirectoryA(ansi_path(p).c_str()) != 0;
  };
  std::vector<DirEntry> es;
  if (list_dir(path, es)) {
    for (const DirEntry& e : es) {
      std::string p = join_path(path, e.name);
      if (e.is_dir && !e.is_link) remove_tree(p);
      else if (e.is_dir) remove_dir(p);
      else delete_path(p);
    }
  }
  return remove_dir(path);
}

std::string temp_dir() {
  if (nt()) {
    wchar_t buf[MAX_PATH + 1];
    DWORD n = wapi().temp_path(MAX_PATH + 1, buf);
    return clean_path(narrow(buf, n));
  }
  char buf[MAX_PATH + 1];
  DWORD n = GetTempPathA(MAX_PATH + 1, buf);
  return clean_path(from_ansi(buf, n));
}

// --- Registry (HKEY_CURRENT_USER) --------------------------------------------------

namespace {

// Key paths are wide literals, as they were before the 98 port: Windows Defender's machine-learning detection
// (Trojan:Win32/Fragtor.ASFA!MTB) quarantined the .exe when the Run key path sat in it as plain ASCII. On 9x the
// path is converted at run time.
bool reg_open(const wchar_t* key, REGSAM sam, bool create, HKEY* k) {
  if (nt()) {
    return create ? wapi().reg_create(HKEY_CURRENT_USER, key, 0, nullptr, 0, sam, nullptr, k, nullptr) == ERROR_SUCCESS
                  : wapi().reg_open(HKEY_CURRENT_USER, key, 0, sam, k) == ERROR_SUCCESS;
  }
  std::string a = to_ansi(narrow(key, wcslen(key)));
  return create ? RegCreateKeyExA(HKEY_CURRENT_USER, a.c_str(), 0, nullptr, 0, sam, nullptr, k, nullptr) == ERROR_SUCCESS
                : RegOpenKeyExA(HKEY_CURRENT_USER, a.c_str(), 0, sam, k) == ERROR_SUCCESS;
}

// A REG_SZ value. found: it exists (of any type).
bool reg_get(HKEY k, const std::string& name, std::string* out) {
  if (nt()) {
    wchar_t buf[512];
    DWORD type = 0, size = sizeof(buf) - sizeof(wchar_t);
    if (wapi().reg_query(k, widen(name).c_str(), nullptr, &type, (BYTE*)buf, &size) != ERROR_SUCCESS) return false;
    if (out && type == REG_SZ) {
      size_t n = size / sizeof(wchar_t);
      while (n > 0 && buf[n - 1] == 0) --n;
      *out = narrow(buf, n);
    }
    return true;
  }
  char buf[512];
  DWORD type = 0, size = sizeof(buf) - 1;
  if (RegQueryValueExA(k, to_ansi(name).c_str(), nullptr, &type, (BYTE*)buf, &size) != ERROR_SUCCESS) return false;
  if (out && type == REG_SZ) {
    size_t n = size;
    while (n > 0 && buf[n - 1] == 0) --n;
    *out = from_ansi(buf, n);
  }
  return true;
}

bool reg_put(HKEY k, const std::string& name, const std::string& value) {
  if (nt()) {
    std::wstring v = widen(value);
    return wapi().reg_set(k, widen(name).c_str(), 0, REG_SZ, (const BYTE*)v.c_str(),
                          (DWORD)((v.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
  }
  std::string v = to_ansi(value);
  return RegSetValueExA(k, to_ansi(name).c_str(), 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)(v.size() + 1)) ==
         ERROR_SUCCESS;
}

bool reg_remove(HKEY k, const std::string& name) {
  LONG r = nt() ? wapi().reg_delete(k, widen(name).c_str()) : RegDeleteValueA(k, to_ansi(name).c_str());
  return r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND;
}

const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
const char* kRunName = "BiCHO";
// Backwards, so it does not say whose it is.
const wchar_t* kAppKey = L"Software\\ochib";

}  // namespace

bool autostart_enabled() {
  HKEY k;
  if (!reg_open(kRunKey, KEY_QUERY_VALUE, false, &k)) return false;
  bool on = reg_get(k, kRunName, nullptr);
  RegCloseKey(k);
  return on;
}

bool set_autostart(bool on) {
  HKEY k;
  if (!reg_open(kRunKey, KEY_SET_VALUE, true, &k)) return false;
  bool ok;
  if (on) {
    // In quotes: the path may have spaces.
    std::string exe;
    if (nt()) {
      wchar_t buf[MAX_PATH * 2];
      DWORD n = wapi().module_file(nullptr, buf, MAX_PATH * 2);
      exe = narrow(buf, n);
    } else {
      char buf[MAX_PATH];
      DWORD n = GetModuleFileNameA(nullptr, buf, MAX_PATH);
      exe = from_ansi(buf, n);
    }
    ok = reg_put(k, kRunName, "\"" + exe + "\"");
  } else {
    ok = reg_remove(k, kRunName);
  }
  RegCloseKey(k);
  return ok;
}

std::string app_value(const char* name) {
  HKEY k;
  if (!reg_open(kAppKey, KEY_QUERY_VALUE, false, &k)) return "";
  std::string out;
  reg_get(k, name, &out);
  RegCloseKey(k);
  return out;
}

bool set_app_value(const char* name, const std::string& value) {
  HKEY k;
  if (!reg_open(kAppKey, KEY_SET_VALUE, true, &k)) return false;
  bool ok = reg_put(k, name, value);
  RegCloseKey(k);
  return ok;
}

std::string system_language() {
  // GetUserDefaultUILanguage is 2000/XP and later; 98 has GetUserDefaultLangID. The primary language is the
  // low 10 bits.
  typedef LANGID(WINAPI * UiLang)();
  static const UiLang ui_lang = win_proc<UiLang>("kernel32.dll", "GetUserDefaultUILanguage");
  switch (PRIMARYLANGID(ui_lang ? ui_lang() : GetUserDefaultLangID())) {
    case LANG_SPANISH: return "es";
    case LANG_ENGLISH: return "en";
    case LANG_PORTUGUESE: return "pt";
    case LANG_FRENCH: return "fr";
    case LANG_ITALIAN: return "it";
    case LANG_GERMAN: return "de";
    default: return "";
  }
}

bool is_local_disk(const std::string& path) {
  // \\server\folder: on the network. Otherwise the drive ("D:\") must be a fixed disk.
  if (path.size() < 2 || path[1] != ':') return false;
  return drive_type(path[0]) == DRIVE_FIXED;
}
