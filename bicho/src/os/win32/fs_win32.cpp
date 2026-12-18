// Archivos, carpetas e hilos en Windows (XP en adelante). Todo con la API "W" para que las rutas
// con acentos anden: el programa habla UTF-8 y acá se pasa a UTF-16.
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <new>

#include "core/i18n.h"
#include "os/fs.h"
#include "os/thread.h"
#include "os/win32/utf16.h"

namespace {

// 100 ns desde 1601 → segundos desde 1970.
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

// Rutas de más de 260 caracteres: con el prefijo \\?\ la API W las acepta (también en XP).
std::wstring long_path(const std::string& p) {
  std::wstring w = widen(p);
  for (wchar_t& c : w)
    if (c == L'/') c = L'\\';
  if (w.size() < MAX_PATH - 12 || w.rfind(L"\\\\", 0) == 0) return w;
  if (w.size() > 2 && w[1] == L':') return L"\\\\?\\" + w;
  return w;
}

bool is_sep(char c) { return c == '\\' || c == '/'; }

}  // namespace

bool list_dir(const std::string& path, std::vector<DirEntry>& out, std::string* err) {
  out.clear();
  std::wstring pat = long_path(path);
  if (!pat.empty() && pat.back() != L'\\') pat += L'\\';
  pat += L'*';
  WIN32_FIND_DATAW fd;
  // Sin el diálogo de "inserte un disco en la unidad" si la unidad es de CD o un lector vacío.
  UINT old_mode = SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
  HANDLE h = FindFirstFileW(pat.c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE) {
    DWORD e = GetLastError();
    SetErrorMode(old_mode);
    if (e == ERROR_FILE_NOT_FOUND) return true;  // carpeta vacía (la raíz de una unidad vacía)
    if (err) *err = win_error(e);
    return false;
  }
  do {
    const wchar_t* n = fd.cFileName;
    if (n[0] == L'.' && (n[1] == 0 || (n[1] == L'.' && n[2] == 0))) continue;
    DirEntry d;
    d.name = narrow(n, wcslen(n));
    d.is_dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    d.is_link = (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
    d.hidden = (fd.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) != 0;
    d.size = ((int64_t)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
    d.mtime = filetime_to_unix(fd.ftLastWriteTime);
    out.push_back(std::move(d));
  } while (FindNextFileW(h, &fd));
  FindClose(h);
  SetErrorMode(old_mode);
  return true;
}

FileInfo file_info(const std::string& path) {
  FileInfo fi;
  WIN32_FILE_ATTRIBUTE_DATA a;
  UINT old_mode = SetErrorMode(SEM_FAILCRITICALERRORS);
  BOOL ok = GetFileAttributesExW(long_path(path).c_str(), GetFileExInfoStandard, &a);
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
  std::wstring w = widen(p);
  DWORD n = GetFullPathNameW(w.c_str(), 0, nullptr, nullptr);
  if (!n) return p;
  std::wstring out(n, L'\0');
  n = GetFullPathNameW(w.c_str(), n, &out[0], nullptr);
  if (!n || n >= out.size()) return p;
  out.resize(n);
  return narrow(out);
}

bool FileReader::open(const std::string& path) {
  close();
  HANDLE h = CreateFileW(long_path(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                         OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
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
  HANDLE h = CreateFileW(long_path(path).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                         FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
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

bool rename_file(const std::string& from, const std::string& to) {
  return MoveFileExW(long_path(from).c_str(), long_path(to).c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}

bool read_file(const std::string& path, std::string& out, size_t max) {
  out.clear();
  HANDLE h = CreateFileW(long_path(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                         OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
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
  std::wstring w = long_path(path), tmp = w + L".tmp";
  HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  DWORD put = 0;
  bool ok = data.empty() || (WriteFile(h, data.data(), (DWORD)data.size(), &put, nullptr) && put == data.size());
  ok = FlushFileBuffers(h) && ok;
  CloseHandle(h);
  // MoveFileEx con REPLACE_EXISTING existe desde NT (XP incluido).
  if (ok) ok = MoveFileExW(tmp.c_str(), w.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
  if (!ok) DeleteFileW(tmp.c_str());
  return ok;
}

bool append_file(const std::string& path, const std::string& data) {
  HANDLE h = CreateFileW(long_path(path).c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
                         FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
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
  return CreateDirectoryW(long_path(p).c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS;
}

bool remove_file(const std::string& path) { return DeleteFileW(long_path(path).c_str()) != 0; }

std::string exe_dir() {
  wchar_t buf[MAX_PATH * 2];
  DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH * 2);
  return path_parent(narrow(buf, n));
}

std::string home_dir() {
  wchar_t buf[MAX_PATH];
  if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, 0, buf))) return narrow(buf, wcslen(buf));
  return "C:\\";
}

std::string data_dir() {
  // Instalado (el instalador deja "installed" al lado del .exe): siempre %APPDATA%\bicho, de cada usuario.
  // Si no, portable: si se puede escribir al lado del .exe, ahí. Se prueba creando un archivo.
  std::string dir = exe_dir();
  bool installed = file_info(join_path(dir, "installed")).exists;
  std::string probe = join_path(dir, "bicho.escritura");
  HANDLE h = installed ? INVALID_HANDLE_VALUE
                      : CreateFileW(widen(probe).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                    FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
  if (h != INVALID_HANDLE_VALUE) {
    CloseHandle(h);
    return dir;
  }
  wchar_t buf[MAX_PATH];
  if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, buf))) {
    std::string d = join_path(narrow(buf, wcslen(buf)), "bicho");
    make_dirs(d);
    return d;
  }
  return dir;
}

std::vector<std::string> all_disk_roots() {
  std::vector<std::string> out;
  DWORD mask = GetLogicalDrives();
  for (int i = 2; i < 26; ++i) {  // desde C: (A: y B: son disqueteras)
    if (!(mask & (1u << i))) continue;
    wchar_t root[4] = {(wchar_t)(L'A' + i), L':', L'\\', 0};
    if (GetDriveTypeW(root) == DRIVE_FIXED) out.push_back(narrow(root, 3));
  }
  return out;
}

std::string clean_path(const std::string& in) {
  std::string p;
  p.reserve(in.size());
  for (char c : in) {
    if (is_sep(c)) {
      // "\\servidor\recurso": se conservan las dos barras del principio.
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

bool path_equal(const std::string& a, const std::string& b) {
  return CompareStringW(LOCALE_INVARIANT, NORM_IGNORECASE, widen(clean_path(a)).c_str(), -1,
                        widen(clean_path(b)).c_str(), -1) == CSTR_EQUAL;
}

bool path_under(const std::string& p0, const std::string& root0, std::string* rel) {
  std::wstring p = widen(clean_path(p0)), root = widen(clean_path(root0));
  if (p.size() < root.size()) return false;
  if (CompareStringW(LOCALE_INVARIANT, NORM_IGNORECASE, p.c_str(), (int)root.size(), root.c_str(),
                     (int)root.size()) != CSTR_EQUAL)
    return false;
  size_t cut = root.size();
  if (p.size() > cut) {
    if (root.back() != L'\\') {
      if (p[cut] != L'\\') return false;
      ++cut;
    }
  }
  if (rel) *rel = narrow(p.substr(cut));
  return true;
}

std::vector<std::string> utf8_args(int argc, char** argv) {
  std::vector<std::string> out;
  int n = 0;
  LPWSTR* w = CommandLineToArgvW(GetCommandLineW(), &n);
  if (!w) {
    for (int i = 0; i < argc; ++i) out.push_back(argv[i]);
    return out;
  }
  for (int i = 0; i < n; ++i) out.push_back(narrow(w[i], wcslen(w[i])));
  LocalFree(w);
  return out;
}

void console_utf8() { SetConsoleOutputCP(CP_UTF8); }

// --- Hilos ----------------------------------------------------------------------

static_assert(sizeof(CRITICAL_SECTION) <= 64, "Mutex::storage_ chico");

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
  // 1 MB de pila: TagLib y SQLite no necesitan más.
  handle_ = CreateThread(nullptr, 1 << 20, ThreadEntry::run, this, 0, nullptr);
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
  std::vector<DirEntry> es;
  if (list_dir(path, es)) {
    for (const DirEntry& e : es) {
      std::string p = join_path(path, e.name);
      if (e.is_dir && !e.is_link) remove_tree(p);
      else if (e.is_dir) RemoveDirectoryW(long_path(p).c_str());
      else DeleteFileW(long_path(p).c_str());
    }
  }
  return RemoveDirectoryW(long_path(path).c_str()) != 0;
}

std::string temp_dir() {
  wchar_t buf[MAX_PATH + 1];
  DWORD n = GetTempPathW(MAX_PATH + 1, buf);
  return clean_path(narrow(buf, n));
}

namespace {
const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
const wchar_t* kRunName = L"BiCHO";
}  // namespace

bool autostart_enabled() {
  HKEY k;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_QUERY_VALUE, &k) != ERROR_SUCCESS) return false;
  bool on = RegQueryValueExW(k, kRunName, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
  RegCloseKey(k);
  return on;
}

bool set_autostart(bool on) {
  HKEY k;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS)
    return false;
  LONG r;
  if (on) {
    // Entre comillas: la ruta puede tener espacios.
    wchar_t exe[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH * 2);
    std::wstring cmd = L"\"" + std::wstring(exe, n) + L"\"";
    r = RegSetValueExW(k, kRunName, 0, REG_SZ, (const BYTE*)cmd.c_str(), (DWORD)((cmd.size() + 1) * sizeof(wchar_t)));
  } else {
    r = RegDeleteValueW(k, kRunName);
    if (r == ERROR_FILE_NOT_FOUND) r = ERROR_SUCCESS;
  }
  RegCloseKey(k);
  return r == ERROR_SUCCESS;
}

namespace {
// Al revés, para que no diga de quién es.
const wchar_t* kAppKey = L"Software\\ochib";
}  // namespace

std::string app_value(const char* name) {
  HKEY k;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, kAppKey, 0, KEY_QUERY_VALUE, &k) != ERROR_SUCCESS) return "";
  wchar_t buf[256];
  DWORD type = 0, size = sizeof(buf) - sizeof(wchar_t);
  std::string out;
  if (RegQueryValueExW(k, widen(name).c_str(), nullptr, &type, (BYTE*)buf, &size) == ERROR_SUCCESS && type == REG_SZ) {
    size_t n = size / sizeof(wchar_t);
    while (n > 0 && buf[n - 1] == 0) --n;
    out = narrow(buf, n);
  }
  RegCloseKey(k);
  return out;
}

bool set_app_value(const char* name, const std::string& value) {
  HKEY k;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, kAppKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS)
    return false;
  std::wstring v = widen(value);
  LONG r = RegSetValueExW(k, widen(name).c_str(), 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t)));
  RegCloseKey(k);
  return r == ERROR_SUCCESS;
}

std::string system_language() {
  // GetUserDefaultUILanguage anda desde 2000/XP. El idioma principal son los 10 bits de abajo.
  switch (PRIMARYLANGID(GetUserDefaultUILanguage())) {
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
  // \\servidor\carpeta: de la red. Si no, la unidad ("D:\") tiene que ser un disco fijo.
  if (path.size() < 2 || path[1] != ':') return false;
  wchar_t root[4] = {(wchar_t)path[0], L':', L'\\', 0};
  return GetDriveTypeW(root) == DRIVE_FIXED;
}
