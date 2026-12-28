; The BiCHO installer for Windows 98, XP and newer. Built by ./build.sh dist-win with makensis, in the
; container: makensis -INPUTCHARSET UTF8 -DSRC=<folder with the files> -DBUILD=<number> -DOUT=<setup.exe> installer.nsi
;
; - Installs to Program Files\BiCHO (asks for administrator). bicho.ini and bicho.db don't go there: bicho
;   keeps them in %APPDATA%\bicho when it can't write next to the .exe (os/fs.h, data_dir).
; - A BiCHO folder in the Start menu (open and uninstall), a desktop shortcut, and the "Add or Remove Programs" entry.
; - Uninstalling removes the program, the shortcuts and "start with Windows"; the user's things (chats,
;   index, settings, serial) and the trial's (HKCU\Software\ochib) stay.
;
; ANSI, not Unicode: a Unicode NSIS installer crashes on Windows 98 (it calls wide APIs 9x doesn't have).

Unicode false
SetCompressor /SOLID lzma

!include "MUI2.nsh"
!include "WinVer.nsh"

!ifndef BUILD
  !define BUILD 0
!endif

Name "BiCHO"
Caption "BiCHO"
OutFile "${OUT}"
InstallDir "$PROGRAMFILES\BiCHO"
InstallDirRegKey HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\BiCHO" "InstallLocation"
RequestExecutionLevel admin
BrandingText "BiCHO ${BUILD}"

VIProductVersion "1.0.0.${BUILD}"
VIAddVersionKey /LANG=0 "ProductName" "BiCHO"
VIAddVersionKey /LANG=0 "FileDescription" "BiCHO"
VIAddVersionKey /LANG=0 "FileVersion" "${BUILD}"
VIAddVersionKey /LANG=0 "ProductVersion" "${BUILD}"
VIAddVersionKey /LANG=0 "LegalCopyright" "BiCHO"

!define MUI_ICON "${ICON}"
!define MUI_UNICON "${ICON}"
!define MUI_ABORTWARNING

; When done: open bicho (checked).
!define MUI_FINISHPAGE_RUN
!define MUI_FINISHPAGE_RUN_FUNCTION RunBicho

!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

; The installer's language follows Windows': Spanish, otherwise English.
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "Spanish"

LangString CloseFirst ${LANG_ENGLISH} "BiCHO is open. Close it and click Retry."
LangString CloseFirst ${LANG_SPANISH} "BiCHO está abierto. Cerralo y apretá Reintentar."

LangString UninstallName ${LANG_ENGLISH} "Uninstall BiCHO"
LangString UninstallName ${LANG_SPANISH} "Desinstalar BiCHO"

!define UNINST "Software\Microsoft\Windows\CurrentVersion\Uninstall\BiCHO"

; While bicho is open its files can't be replaced: ask to close it.
!macro WaitClosed
  retry:
    FindWindow $0 "bicho"
    StrCmp $0 0 done
    MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "$(CloseFirst)" IDRETRY retry
    Abort
  done:
!macroend

Section "BiCHO"
  !insertmacro WaitClosed
  SetOutPath "$INSTDIR"
  File "${SRC}\bicho.exe"
  File "${SRC}\gui.dll"
  File "${SRC}\sqlite3.dll"
  File "${SRC}\bicho-whisper.exe"
  File "${SRC}\bicho-whisper-sse.exe"
  File "${SRC}\LICENCIAS.txt"
  SetOutPath "$INSTDIR\lang"
  File "${SRC}\lang\*.json"
  SetOutPath "$INSTDIR"
  ; "installed": bicho keeps its data in each user's %APPDATA%\bicho, not in Program Files.
  FileOpen $1 "$INSTDIR\installed" w
  FileClose $1

  WriteUninstaller "$INSTDIR\uninstall.exe"

  ; For every user of the machine.
  SetShellVarContext all
  Delete "$SMPROGRAMS\BiCHO.lnk"  ; the loose shortcut of older installers
  CreateDirectory "$SMPROGRAMS\BiCHO"
  CreateShortcut "$SMPROGRAMS\BiCHO\BiCHO.lnk" "$INSTDIR\bicho.exe"
  CreateShortcut "$SMPROGRAMS\BiCHO\$(UninstallName).lnk" "$INSTDIR\uninstall.exe"
  CreateShortcut "$DESKTOP\BiCHO.lnk" "$INSTDIR\bicho.exe"

  WriteRegStr HKLM "${UNINST}" "DisplayName" "BiCHO"
  WriteRegStr HKLM "${UNINST}" "DisplayVersion" "${BUILD}"
  WriteRegStr HKLM "${UNINST}" "DisplayIcon" "$INSTDIR\bicho.exe"
  WriteRegStr HKLM "${UNINST}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${UNINST}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegDWORD HKLM "${UNINST}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINST}" "NoRepair" 1
SectionEnd

Section "Uninstall"
  !insertmacro WaitClosed
  Delete "$INSTDIR\bicho.exe"
  Delete "$INSTDIR\gui.dll"
  Delete "$INSTDIR\sqlite3.dll"
  Delete "$INSTDIR\bicho-whisper.exe"
  Delete "$INSTDIR\bicho-whisper-sse.exe"
  Delete "$INSTDIR\LICENCIAS.txt"
  Delete "$INSTDIR\installed"
  Delete "$INSTDIR\lang\*.json"
  RMDir "$INSTDIR\lang"
  ; The uninstaller runs from a copy in TEMP: the original can take a while to close, and the folder
  ; isn't removed while it is the current one.
  SetOutPath "$TEMP"
  StrCpy $1 0
  again:
    Delete "$INSTDIR\uninstall.exe"
    IfFileExists "$INSTDIR\uninstall.exe" 0 gone
    IntOp $1 $1 + 1
    Sleep 250
    IntCmp $1 20 gone again gone
  gone:
  RMDir "$INSTDIR"  ; only if it ended up empty

  SetShellVarContext all
  Delete "$SMPROGRAMS\BiCHO.lnk"
  Delete "$SMPROGRAMS\BiCHO\*.lnk"
  RMDir "$SMPROGRAMS\BiCHO"
  Delete "$DESKTOP\BiCHO.lnk"

  ; The uninstalling user's "start with Windows" (settings).
  DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "BiCHO"
  DeleteRegKey HKLM "${UNINST}"
SectionEnd

; On NT, through Explorer, so bicho starts as the user and not as administrator (the installer is).
; Windows 98 has no administrator: start it directly.
Function RunBicho
  ${If} ${IsNT}
    Exec '"$WINDIR\explorer.exe" "$INSTDIR\bicho.exe"'
  ${Else}
    Exec '"$INSTDIR\bicho.exe"'
  ${EndIf}
FunctionEnd
