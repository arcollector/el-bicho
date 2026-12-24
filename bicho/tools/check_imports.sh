#!/bin/sh
# tools/check_imports.sh OS FILE...      OS: xp | 98 | 95
#
# Checks that the .exe and .dll files import no function that Windows lacks: if they import a missing one,
# Windows does not even start the program ("entry point not found").
#
# Source of truth: tools/exports/<os>/<dll>.txt (one function per line), taken from the DLLs of a
# real machine (see tools/exports/README.md). While they are missing, a deny list of known functions is used.
#
# On 9x (98, 95) also: no W functions from system DLLs. They exist there but do nothing (they return
# an error), so they would pass the list and fail when used. On NT the W ones are fetched by hand (gui/include/gui/win_text.h).
set -e
SYS="$1"
shift || true
case "$SYS" in xp|98|95) ;; *) echo "usage: $0 xp|98|95 FILE..."; exit 2 ;; esac
OBJDUMP=i686-w64-mingw32-objdump
DIR="$(dirname "$0")/exports/$SYS"

# Vista and later (for everyone), and 2000/XP and later (for 9x). Only used when the real list is missing.
DENY_VISTA="GetTickCount64 InitializeSRWLock AcquireSRWLockExclusive AcquireSRWLockShared ReleaseSRWLockExclusive
ReleaseSRWLockShared TryAcquireSRWLockExclusive InitializeConditionVariable SleepConditionVariableCS
SleepConditionVariableSRW WakeConditionVariable WakeAllConditionVariable InitOnceExecuteOnce
InitOnceBeginInitialize InitOnceComplete CreateSymbolicLinkW GetFinalPathNameByHandleW
GetFileInformationByHandleEx SetFileInformationByHandle CompareStringEx GetLocaleInfoEx LCMapStringEx
GetUserDefaultLocaleName CreateEventExW CreateMutexExW CreateSemaphoreExW InitializeCriticalSectionEx
FlsAlloc FlsFree FlsGetValue FlsSetValue GetCurrentProcessorNumber QueryFullProcessImageNameW
BCryptGenRandom BCryptOpenAlgorithmProvider GetSystemTimePreciseAsFileTime CancelIoEx
GetQueuedCompletionStatusEx inet_ntop inet_pton WSAPoll if_nametoindex RegGetValueW GetThreadId GetProcessId"
DENY_NT="GetModuleHandleExA GetModuleHandleExW AddVectoredExceptionHandler RemoveVectoredExceptionHandler
IsProcessorFeaturePresent GetFileSizeEx SetFilePointerEx GetNativeSystemInfo GetSystemTimes CreateHardLinkA
GetConsoleWindow AttachConsole SystemFunction036 UpdateLayeredWindow SetLayeredWindowAttributes
GetLayeredWindowAttributes PrintWindow GetLastInputInfo RegisterRawInputDevices GetRawInputData
SwitchToThread SignalObjectAndWait TryEnterCriticalSection RtlCaptureContext RtlCaptureStackBackTrace
GetProcessHeaps HeapSetInformation SetDllDirectoryA SetDllDirectoryW CheckRemoteDebuggerPresent
WTSRegisterSessionNotification ConvertFiberToThread GetTimeZoneInformationForYear"
# Windows 95 (without updates) also lacks these, which 98 has.
DENY_95="InterlockedCompareExchange InterlockedExchangeAdd TrackMouseEvent GetMonitorInfoA GetMonitorInfoW
MonitorFromWindow MonitorFromRect MonitorFromPoint EnumDisplayMonitors SendInput GetAncestor AllowSetForegroundWindow
LockSetForegroundWindow GetFileAttributesExA GetLongPathNameA CreateWaitableTimerA SetWaitableTimer IsDebuggerPresent
AlphaBlend GradientFill TransparentBlt"
# On 9x, W functions that really work.
W_OK_9X="lstrlenW ExtTextOutW TextOutW GetTextExtentPoint32W GetTextExtentPointW GetCharWidthW GetCharWidth32W
MessageBoxW MessageBoxExW"
SYSDLLS="kernel32.dll user32.dll gdi32.dll advapi32.dll shell32.dll comdlg32.dll comctl32.dll ole32.dll winmm.dll"

deny=""
case "$SYS" in
  xp) deny="$DENY_VISTA" ;;
  98) deny="$DENY_VISTA $DENY_NT" ;;
  95) deny="$DENY_VISTA $DENY_NT $DENY_95" ;;
esac

in_list() {  # $1 word, $2 space-separated list
  for x in $2; do [ "$x" = "$1" ] && return 0; done
  return 1
}

status=0
for exe in "$@"; do
  echo "== $exe ($SYS)"
  # "dll function" from the import table. objdump: "\tDLL Name: KERNEL32.dll" and then
  # "\t<vma>\t  <hint>  <name>".
  imports=$($OBJDUMP -p "$exe" | awk '
    /DLL Name:/ { dll = tolower($3); next }
    /^[^\t]/ { dll = "" }
    dll != "" && NF >= 3 && $1 ~ /^[0-9a-f]+$/ && $2 ~ /^[0-9]+$/ { print dll, $3 }')
  echo "   DLLs: $(echo "$imports" | awk '{print $1}' | sort -u | tr '\n' ' ')"
  out=$(echo "$imports" | while read -r dll fn; do
    [ -z "$fn" ] && continue
    list="$DIR/${dll%.dll}.txt"
    if [ -f "$list" ]; then
      grep -qx "$fn" "$list" || echo "   MISSING ON $SYS: $dll!$fn"
    elif in_list "$fn" "$deny"; then
      echo "   MISSING ON $SYS (deny list): $dll!$fn"
    fi
    if [ "$SYS" != xp ] && in_list "$dll" "$SYSDLLS"; then
      case "$fn" in
        *W) in_list "$fn" "$W_OK_9X" || echo "   W ON 9x (does nothing there: fetch it by hand on NT): $dll!$fn" ;;
      esac
    fi
  done)
  if [ -n "$out" ]; then
    echo "$out"
    status=1
  else
    echo "   ok ($(echo "$imports" | grep -c . || true) functions imported)"
  fi
done
if [ ! -d "$DIR" ] || [ -z "$(ls "$DIR" 2>/dev/null)" ]; then
  echo "   warning: tools/exports/$SYS/ lists are missing (only the deny list was used)"
fi
exit $status
