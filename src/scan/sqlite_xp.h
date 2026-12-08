/* Se incluye antes de sqlite3.c al compilar para Windows (ver CMakeLists.txt).
   SQLite 3.55 usa funciones que XP no tiene (son de Vista). Acá van reemplazos.

   GetTickCount64: solo la usa para mezclar la semilla de su generador al azar,
   así que alcanza con GetTickCount.

   SRWLOCK: lo usa para sus mutex "rápidos" (los no recursivos). El SRWLOCK ocupa
   un puntero, así que ahí adentro entra un LONG que hace de candado: se toma con
   InterlockedCompareExchange y, si está ocupado, se cede el procesador. No pide
   recursos al sistema, así que no hay nada que liberar (SQLite tampoco libera
   nada al borrar un mutex rápido). La contención es baja: dos o tres hilos. */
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

#define InitializeSRWLock bicho_InitializeSRWLock
#define TryAcquireSRWLockExclusive bicho_TryAcquireSRWLockExclusive
#define AcquireSRWLockExclusive bicho_AcquireSRWLockExclusive
#define ReleaseSRWLockExclusive bicho_ReleaseSRWLockExclusive
#endif
