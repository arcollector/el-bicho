// Replacements for functions that the GCC runtime (libgcc, libstdc++) and third-party code (TagLib) pull in and
// that do not work on 9x: W functions, and a few that 98 does not have at all (GetFileSizeEx, _fstat64...).
//
// On 9x those functions exist in kernel32.dll but do nothing (they return an error). For example, libstdc++
// mutexes are built with CreateSemaphoreW: on 98 they would be broken. Here we define the import pointer
// (__imp__Name@N) that code uses: so the linker takes ours instead of kernel32's. On NT it calls the real W
// function; on 9x, the A one.
//
// Compiled into every binary that links the static runtime (gui.dll and the .exe files): see the CMake files.
// If a newer GCC imports another W function, tools/check_imports.sh 98 shows it and it gets added here.
#include <windows.h>

#include <sys/stat.h>

namespace {

bool is_nt() { return (GetVersion() & 0x80000000u) == 0; }

// No function-local "static" here: C++ guards its initialization with a mutex, the mutex is built with
// CreateSemaphoreW... which is this very shim, and it hangs. GetProcAddress every time costs nothing.
FARPROC real(const char* name) { return GetProcAddress(GetModuleHandleA("kernel32.dll"), name); }

// For these uses the names are ASCII (runtime DLLs, unnamed semaphores): anything else becomes '?'.
const char* to_a(LPCWSTR w, char* buf, size_t n) {
  if (!w) return nullptr;
  size_t i = 0;
  for (; w[i] && i + 1 < n; ++i) buf[i] = w[i] < 0x80 ? (char)w[i] : '?';
  buf[i] = 0;
  return buf;
}

HANDLE WINAPI shim_CreateSemaphoreW(LPSECURITY_ATTRIBUTES sa, LONG initial, LONG max, LPCWSTR name) {
  if (is_nt()) {
    typedef HANDLE(WINAPI * Fn)(LPSECURITY_ATTRIBUTES, LONG, LONG, LPCWSTR);
    const Fn f = (Fn)(void*)real("CreateSemaphoreW");
    if (f) return f(sa, initial, max, name);
  }
  char buf[MAX_PATH];
  return CreateSemaphoreA(sa, initial, max, to_a(name, buf, sizeof(buf)));
}

HMODULE WINAPI shim_GetModuleHandleW(LPCWSTR name) {
  if (is_nt()) {
    typedef HMODULE(WINAPI * Fn)(LPCWSTR);
    const Fn f = (Fn)(void*)real("GetModuleHandleW");
    if (f) return f(name);
  }
  char buf[MAX_PATH];
  return GetModuleHandleA(to_a(name, buf, sizeof(buf)));
}

HMODULE WINAPI shim_LoadLibraryW(LPCWSTR name) {
  if (is_nt()) {
    typedef HMODULE(WINAPI * Fn)(LPCWSTR);
    const Fn f = (Fn)(void*)real("LoadLibraryW");
    if (f) return f(name);
  }
  char buf[MAX_PATH];
  return LoadLibraryA(to_a(name, buf, sizeof(buf)));
}

// File names can be anything: they go through the ANSI code page.
HANDLE WINAPI shim_CreateFileW(LPCWSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disposition,
                               DWORD flags, HANDLE tmpl) {
  if (is_nt()) {
    typedef HANDLE(WINAPI * Fn)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
    const Fn f = (Fn)(void*)real("CreateFileW");
    if (f) return f(name, access, share, sa, disposition, flags, tmpl);
  }
  char buf[MAX_PATH * 2];
  if (!name || !WideCharToMultiByte(CP_ACP, 0, name, -1, buf, sizeof(buf), nullptr, nullptr)) {
    SetLastError(ERROR_FILENAME_EXCED_RANGE);
    return INVALID_HANDLE_VALUE;
  }
  return CreateFileA(buf, access, share, sa, disposition, flags, tmpl);
}

BOOL WINAPI shim_GetFileSizeEx(HANDLE h, PLARGE_INTEGER size) {
  typedef BOOL(WINAPI * Fn)(HANDLE, PLARGE_INTEGER);
  const Fn f = (Fn)(void*)real("GetFileSizeEx");
  if (f) return f(h, size);
  DWORD high = 0;
  const DWORD low = GetFileSize(h, &high);
  if (low == INVALID_FILE_SIZE && GetLastError() != NO_ERROR) return FALSE;
  size->LowPart = low;
  size->HighPart = (LONG)high;
  return TRUE;
}

BOOL WINAPI shim_SetFilePointerEx(HANDLE h, LARGE_INTEGER dist, PLARGE_INTEGER out, DWORD method) {
  typedef BOOL(WINAPI * Fn)(HANDLE, LARGE_INTEGER, PLARGE_INTEGER, DWORD);
  const Fn f = (Fn)(void*)real("SetFilePointerEx");
  if (f) return f(h, dist, out, method);
  LONG high = dist.HighPart;
  SetLastError(NO_ERROR);
  const DWORD low = SetFilePointer(h, (LONG)dist.LowPart, &high, method);
  if (low == INVALID_SET_FILE_POINTER && GetLastError() != NO_ERROR) return FALSE;
  if (out) {
    out->LowPart = low;
    out->HighPart = high;
  }
  return TRUE;
}

// libstdc++ uses it to pin its own module (FROM_ADDRESS): on 9x the module that holds the address is the
// allocation base that VirtualQuery gives. Modules are not unloaded here anyway, so there is nothing to pin.
BOOL WINAPI shim_GetModuleHandleExW(DWORD flags, LPCWSTR name, HMODULE* out) {
  if (is_nt()) {
    typedef BOOL(WINAPI * Fn)(DWORD, LPCWSTR, HMODULE*);
    const Fn f = (Fn)(void*)real("GetModuleHandleExW");
    if (f) return f(flags, name, out);
  }
  if (!out) return FALSE;
  if (flags & 0x4) {  // GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(name, &mbi, sizeof(mbi)) || !mbi.AllocationBase) return FALSE;
    *out = (HMODULE)mbi.AllocationBase;
  } else {
    char buf[MAX_PATH];
    *out = GetModuleHandleA(to_a(name, buf, sizeof(buf)));
  }
  return *out != nullptr;
}

// 98's msvcrt.dll has no _fstat64, but has _fstati64: 64-bit size, 32-bit times.
int __cdecl shim_fstat64(int fd, struct _stat64* st) {
  HMODULE crt = GetModuleHandleA("msvcrt.dll");
  typedef int(__cdecl * Fn64)(int, struct _stat64*);
  const Fn64 f = (Fn64)(void*)GetProcAddress(crt, "_fstat64");
  if (f) return f(fd, st);
  typedef int(__cdecl * Fni64)(int, struct _stat32i64*);
  const Fni64 g = (Fni64)(void*)GetProcAddress(crt, "_fstati64");
  struct _stat32i64 s;
  if (!g || g(fd, &s) != 0) return -1;
  st->st_dev = s.st_dev;
  st->st_ino = s.st_ino;
  st->st_mode = s.st_mode;
  st->st_nlink = s.st_nlink;
  st->st_uid = s.st_uid;
  st->st_gid = s.st_gid;
  st->st_rdev = s.st_rdev;
  st->st_size = s.st_size;
  st->st_atime = s.st_atime;
  st->st_mtime = s.st_mtime;
  st->st_ctime = s.st_ctime;
  return 0;
}

}  // namespace

// The import pointers, with the exact name the calling code uses (32-bit stdcall).
extern "C" {
__attribute__((used)) void* shim_imp_CreateSemaphoreW __asm__("__imp__CreateSemaphoreW@16") =
    (void*)&shim_CreateSemaphoreW;
__attribute__((used)) void* shim_imp_GetModuleHandleW __asm__("__imp__GetModuleHandleW@4") =
    (void*)&shim_GetModuleHandleW;
__attribute__((used)) void* shim_imp_LoadLibraryW __asm__("__imp__LoadLibraryW@4") = (void*)&shim_LoadLibraryW;
__attribute__((used)) void* shim_imp_CreateFileW __asm__("__imp__CreateFileW@28") = (void*)&shim_CreateFileW;
__attribute__((used)) void* shim_imp_GetFileSizeEx __asm__("__imp__GetFileSizeEx@8") = (void*)&shim_GetFileSizeEx;
__attribute__((used)) void* shim_imp_SetFilePointerEx __asm__("__imp__SetFilePointerEx@20") =
    (void*)&shim_SetFilePointerEx;
__attribute__((used)) void* shim_imp_GetModuleHandleExW __asm__("__imp__GetModuleHandleExW@12") =
    (void*)&shim_GetModuleHandleExW;
__attribute__((used)) void* shim_imp_fstat64 __asm__("__imp___fstat64") = (void*)&shim_fstat64;
}
