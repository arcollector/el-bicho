#!/bin/sh
# Verifica que los .exe no importen funciones que Windows XP SP3 no tiene.
#
# Fuente de verdad: tools/xp_exports/<dll>.txt (una función por línea), sacadas de una XP SP3 real
# (ver tools/xp_exports/README.md). Para cada DLL que tenga lista, cualquier función importada que no
# esté en la lista hace fallar el build.
# Mientras no estén esas listas, se usa una lista negra de funciones conocidas de Vista en adelante.
set -e
OBJDUMP=i686-w64-mingw32-objdump
DIR="$(dirname "$0")/xp_exports"

# Funciones de Vista+ que suelen colarse con MinGW, la libstdc++ o librerías de terceros.
DENY="GetTickCount64 InitializeSRWLock AcquireSRWLockExclusive AcquireSRWLockShared ReleaseSRWLockExclusive
ReleaseSRWLockShared TryAcquireSRWLockExclusive InitializeConditionVariable SleepConditionVariableCS
SleepConditionVariableSRW WakeConditionVariable WakeAllConditionVariable InitOnceExecuteOnce
InitOnceBeginInitialize InitOnceComplete CreateSymbolicLinkW GetFinalPathNameByHandleW
GetFileInformationByHandleEx SetFileInformationByHandle CompareStringEx GetLocaleInfoEx LCMapStringEx
GetUserDefaultLocaleName CreateEventExW CreateMutexExW CreateSemaphoreExW InitializeCriticalSectionEx
FlsAlloc FlsFree FlsGetValue FlsSetValue GetCurrentProcessorNumber QueryFullProcessImageNameW
BCryptGenRandom BCryptOpenAlgorithmProvider GetSystemTimePreciseAsFileTime CancelIoEx
GetQueuedCompletionStatusEx inet_ntop inet_pton WSAPoll if_nametoindex RegGetValueW
GetThreadId GetProcessId GetTickCount64 RtlCaptureStackBackTrace__vista"

status=0
for exe in "$@"; do
  echo "== $exe"
  # Lista "DLL función" de la tabla de importaciones.
  # Formato de objdump: "\tDLL Name: KERNEL32.dll" y después "\t<vma>\t  <hint>  <nombre>".
  imports=$($OBJDUMP -p "$exe" | awk '
    /DLL Name:/ { dll = tolower($3); next }
    /^[^\t]/ { dll = "" }
    dll != "" && NF >= 3 && $1 ~ /^[0-9a-f]+$/ && $2 ~ /^[0-9]+$/ { print dll, $3 }')
  dlls=$(echo "$imports" | awk '{print $1}' | sort -u | tr '\n' ' ')
  echo "   DLLs: $dlls"
  bad=""
  echo "$imports" | while read -r dll fn; do
    [ -z "$fn" ] && continue
    list="$DIR/${dll%.dll}.txt"
    if [ -f "$list" ]; then
      if ! grep -qx "$fn" "$list"; then echo "   NO EXISTE EN XP: $dll!$fn"; fi
    fi
    for d in $DENY; do
      if [ "$fn" = "$d" ]; then echo "   NO EXISTE EN XP (lista negra): $dll!$fn"; fi
    done
  done > /tmp/xpcheck.$$
  if [ -s /tmp/xpcheck.$$ ]; then
    cat /tmp/xpcheck.$$
    status=1
  else
    n=$(echo "$imports" | grep -c . || true)
    echo "   ok ($n funciones importadas)"
  fi
  rm -f /tmp/xpcheck.$$
done
[ -d "$DIR" ] || echo "   aviso: faltan las listas de tools/xp_exports/ (se usó solo la lista negra)"
exit $status
