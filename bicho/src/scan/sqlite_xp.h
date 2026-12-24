/* Included before sqlite3.c when building for Windows (see CMakeLists.txt).
   SQLite 3.55 uses functions that XP lacks (they are Vista's), and a couple that 98 lacks. Replacements here.

   GetTickCount64: only used to mix the seed of its random generator, so GetTickCount is enough.

   SRWLOCK: used for its "fast" (non-recursive) mutexes. An SRWLOCK is one pointer wide, so a LONG fits inside
   and works as the lock: taken with InterlockedCompareExchange and, when busy, the processor is yielded. It asks
   the system for nothing, so there is nothing to release (SQLite releases nothing when it deletes a fast mutex
   either). Contention is low: two or three threads.

   GetFileSizeEx, SetFilePointerEx: 98 lacks them (they are 2000's). GetFileSize and SetFilePointer do the same
   with the 64 bits split in two.

   Windows 98: SQLite 3.55 no longer has its 9x branch: it calls W functions, which do nothing on 9x, and locks
   with LockFileEx, which 9x does not implement. The bicho_*W wrappers call the real W function on NT and the A one
   (names through the ANSI code page) on 9x. On 9x, LockFileEx becomes LockFile: there are no shared locks there,
   so a shared lock is taken as an exclusive one. Two readers then wait for each other (busy_timeout), which is
   slower but never wrong. Reads and writes use SetFilePointer instead of OVERLAPPED offsets, which 9x ignores on
   disk files: SQLITE_WIN32_NO_OVERLAPPED, set in CMakeLists.txt. The database is not put in WAL mode on 9x
   (src/scan/db.cpp). */
#ifndef BICHO_SQLITE_XP_H
#define BICHO_SQLITE_XP_H
#include <windows.h>

static ULONGLONG WINAPI bicho_GetTickCount64(void) { return (ULONGLONG)GetTickCount(); }
#define GetTickCount64 bicho_GetTickCount64

static LONG volatile *bicho_srw_word(PSRWLOCK l) { return (LONG volatile *)&l->Ptr; }

static void WINAPI bicho_InitializeSRWLock(PSRWLOCK l) { l->Ptr = 0; }

static BOOLEAN WINAPI bicho_TryAcquireSRWLockExclusive(PSRWLOCK l) {
    return InterlockedCompareExchange(bicho_srw_word(l), 1, 0) == 0;
}

static void WINAPI bicho_AcquireSRWLockExclusive(PSRWLOCK l) {
    unsigned spins = 0;
    while (InterlockedCompareExchange(bicho_srw_word(l), 1, 0) != 0) {
        ++spins;
        if (spins < 64) YieldProcessor();
        else if (spins < 128) Sleep(0);
        else Sleep(1);
    }
}

static void WINAPI bicho_ReleaseSRWLockExclusive(PSRWLOCK l) {
    InterlockedExchange(bicho_srw_word(l), 0);
}

static BOOL WINAPI bicho_GetFileSizeEx(HANDLE h, PLARGE_INTEGER size) {
    DWORD high = 0;
    DWORD low = GetFileSize(h, &high);
    if (low == INVALID_FILE_SIZE && GetLastError() != NO_ERROR) return FALSE;
    size->LowPart = low;
    size->HighPart = (LONG)high;
    return TRUE;
}

static BOOL WINAPI bicho_SetFilePointerEx(HANDLE h, LARGE_INTEGER dist, PLARGE_INTEGER out, DWORD method) {
    LONG high = dist.HighPart;
    DWORD low;
    SetLastError(NO_ERROR);
    low = SetFilePointer(h, (LONG)dist.LowPart, &high, method);
    if (low == INVALID_SET_FILE_POINTER && GetLastError() != NO_ERROR) return FALSE;
    if (out) {
        out->LowPart = low;
        out->HighPart = high;
    }
    return TRUE;
}

static int bicho_is_nt(void) { return (GetVersion() & 0x80000000u) == 0; }

static FARPROC bicho_kernel32(const char *name) {
    return GetProcAddress(GetModuleHandleA("kernel32.dll"), name);
}

/* Wide name to the ANSI code page; 0 when it does not fit. */
static int bicho_to_ansi(LPCWSTR w, char *buf, int size) {
    return w && WideCharToMultiByte(CP_ACP, 0, w, -1, buf, size, NULL, NULL) > 0;
}

/* ANSI result back to wide, with the return convention of GetFullPathName and GetTempPath. */
static DWORD bicho_back_to_wide(const char *a, DWORD alen, LPWSTR out, DWORD outlen) {
    int need;
    if (alen == 0) return 0;
    need = MultiByteToWideChar(CP_ACP, 0, a, -1, NULL, 0);
    if (need <= 0) return 0;
    if (!out || (DWORD)need > outlen) return (DWORD)need;
    MultiByteToWideChar(CP_ACP, 0, a, -1, out, (int)outlen);
    return (DWORD)need - 1;
}

static HANDLE WINAPI bicho_CreateFileW(LPCWSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa,
                                       DWORD disposition, DWORD flags, HANDLE tmpl) {
    char a[MAX_PATH * 2];
    if (bicho_is_nt()) {
        typedef HANDLE(WINAPI * Fn)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
        return ((Fn)(void *)bicho_kernel32("CreateFileW"))(name, access, share, sa, disposition, flags, tmpl);
    }
    if (!bicho_to_ansi(name, a, sizeof(a))) {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return INVALID_HANDLE_VALUE;
    }
    return CreateFileA(a, access, share, sa, disposition, flags, tmpl);
}

static HANDLE WINAPI bicho_CreateFileMappingW(HANDLE h, LPSECURITY_ATTRIBUTES sa, DWORD protect, DWORD high,
                                              DWORD low, LPCWSTR name) {
    char a[MAX_PATH * 2];
    if (bicho_is_nt()) {
        typedef HANDLE(WINAPI * Fn)(HANDLE, LPSECURITY_ATTRIBUTES, DWORD, DWORD, DWORD, LPCWSTR);
        return ((Fn)(void *)bicho_kernel32("CreateFileMappingW"))(h, sa, protect, high, low, name);
    }
    if (name && !bicho_to_ansi(name, a, sizeof(a))) return NULL;
    return CreateFileMappingA(h, sa, protect, high, low, name ? a : NULL);
}

static BOOL WINAPI bicho_DeleteFileW(LPCWSTR name) {
    char a[MAX_PATH * 2];
    if (bicho_is_nt()) {
        typedef BOOL(WINAPI * Fn)(LPCWSTR);
        return ((Fn)(void *)bicho_kernel32("DeleteFileW"))(name);
    }
    return bicho_to_ansi(name, a, sizeof(a)) && DeleteFileA(a);
}

/* On 9x there is no text for the error: SQLite then reports its number. */
static DWORD WINAPI bicho_FormatMessageW(DWORD flags, LPCVOID src, DWORD id, DWORD lang, LPWSTR buf, DWORD size,
                                         va_list *args) {
    if (bicho_is_nt()) {
        typedef DWORD(WINAPI * Fn)(DWORD, LPCVOID, DWORD, DWORD, LPWSTR, DWORD, va_list *);
        return ((Fn)(void *)bicho_kernel32("FormatMessageW"))(flags, src, id, lang, buf, size, args);
    }
    return 0;
}

static UINT WINAPI bicho_GetDriveTypeW(LPCWSTR root) {
    char a[MAX_PATH * 2];
    if (bicho_is_nt()) {
        typedef UINT(WINAPI * Fn)(LPCWSTR);
        return ((Fn)(void *)bicho_kernel32("GetDriveTypeW"))(root);
    }
    return GetDriveTypeA(root && bicho_to_ansi(root, a, sizeof(a)) ? a : NULL);
}

static BOOL WINAPI bicho_GetFileAttributesExW(LPCWSTR name, GET_FILEEX_INFO_LEVELS level, LPVOID info) {
    char a[MAX_PATH * 2];
    if (bicho_is_nt()) {
        typedef BOOL(WINAPI * Fn)(LPCWSTR, GET_FILEEX_INFO_LEVELS, LPVOID);
        return ((Fn)(void *)bicho_kernel32("GetFileAttributesExW"))(name, level, info);
    }
    return bicho_to_ansi(name, a, sizeof(a)) && GetFileAttributesExA(a, level, info);
}

static DWORD WINAPI bicho_GetFileAttributesW(LPCWSTR name) {
    char a[MAX_PATH * 2];
    if (bicho_is_nt()) {
        typedef DWORD(WINAPI * Fn)(LPCWSTR);
        return ((Fn)(void *)bicho_kernel32("GetFileAttributesW"))(name);
    }
    return bicho_to_ansi(name, a, sizeof(a)) ? GetFileAttributesA(a) : INVALID_FILE_ATTRIBUTES;
}

static DWORD WINAPI bicho_GetFullPathNameW(LPCWSTR name, DWORD size, LPWSTR buf, LPWSTR *part) {
    char a[MAX_PATH * 2], full[MAX_PATH * 2];
    DWORD n;
    if (bicho_is_nt()) {
        typedef DWORD(WINAPI * Fn)(LPCWSTR, DWORD, LPWSTR, LPWSTR *);
        return ((Fn)(void *)bicho_kernel32("GetFullPathNameW"))(name, size, buf, part);
    }
    if (part) *part = NULL; /* SQLite does not ask for it */
    if (!bicho_to_ansi(name, a, sizeof(a))) return 0;
    n = GetFullPathNameA(a, sizeof(full), full, NULL);
    if (n == 0 || n >= sizeof(full)) return 0;
    return bicho_back_to_wide(full, n, buf, size);
}

static DWORD WINAPI bicho_GetTempPathW(DWORD size, LPWSTR buf) {
    char a[MAX_PATH * 2];
    DWORD n;
    if (bicho_is_nt()) {
        typedef DWORD(WINAPI * Fn)(DWORD, LPWSTR);
        return ((Fn)(void *)bicho_kernel32("GetTempPathW"))(size, buf);
    }
    n = GetTempPathA(sizeof(a), a);
    if (n == 0 || n >= sizeof(a)) return 0;
    return bicho_back_to_wide(a, n, buf, size);
}

static BOOL WINAPI bicho_LockFileEx(HANDLE h, DWORD flags, DWORD reserved, DWORD low, DWORD high,
                                    LPOVERLAPPED ov) {
    if (bicho_is_nt()) {
        typedef BOOL(WINAPI * Fn)(HANDLE, DWORD, DWORD, DWORD, DWORD, LPOVERLAPPED);
        return ((Fn)(void *)bicho_kernel32("LockFileEx"))(h, flags, reserved, low, high, ov);
    }
    return LockFile(h, ov->Offset, ov->OffsetHigh, low, high); /* never waits: as LOCKFILE_FAIL_IMMEDIATELY */
}

static BOOL WINAPI bicho_UnlockFileEx(HANDLE h, DWORD reserved, DWORD low, DWORD high, LPOVERLAPPED ov) {
    if (bicho_is_nt()) {
        typedef BOOL(WINAPI * Fn)(HANDLE, DWORD, DWORD, DWORD, LPOVERLAPPED);
        return ((Fn)(void *)bicho_kernel32("UnlockFileEx"))(h, reserved, low, high, ov);
    }
    return UnlockFile(h, ov->Offset, ov->OffsetHigh, low, high);
}

#define InitializeSRWLock bicho_InitializeSRWLock
#define TryAcquireSRWLockExclusive bicho_TryAcquireSRWLockExclusive
#define AcquireSRWLockExclusive bicho_AcquireSRWLockExclusive
#define ReleaseSRWLockExclusive bicho_ReleaseSRWLockExclusive
#define GetFileSizeEx bicho_GetFileSizeEx
#define SetFilePointerEx bicho_SetFilePointerEx
#define CreateFileW bicho_CreateFileW
#define CreateFileMappingW bicho_CreateFileMappingW
#define DeleteFileW bicho_DeleteFileW
#define FormatMessageW bicho_FormatMessageW
#define GetDriveTypeW bicho_GetDriveTypeW
#define GetFileAttributesExW bicho_GetFileAttributesExW
#define GetFileAttributesW bicho_GetFileAttributesW
#define GetFullPathNameW bicho_GetFullPathNameW
#define GetTempPathW bicho_GetTempPathW
#define LockFileEx bicho_LockFileEx
#define UnlockFileEx bicho_UnlockFileEx
#endif
