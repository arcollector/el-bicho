; El instalador de BiCHO para Windows (XP y los nuevos). Lo arma ./build.sh dist-win con makensis, en
; el contenedor: makensis -DSRC=<carpeta con los archivos> -DBUILD=<número> -DOUT=<setup.exe> installer.nsi
;
; - Va a Archivos de programa\BiCHO (pide administrador). bicho.ini y bicho.db no van ahí: el bicho los
;   guarda en %APPDATA%\bicho si al lado del .exe no puede escribir (os/fs.h, data_dir).
; - Carpeta BiCHO en el menú Inicio (abrir y desinstalar), acceso en el escritorio, y la entrada en "Agregar o quitar programas".
; - Desinstalar borra el programa, los accesos y el "arrancar con Windows"; lo del usuario (sus chats, su
;   índice, sus ajustes, el serial) y lo de la prueba (HKCU\Software\ochib) quedan.

Unicode true
SetCompressor /SOLID lzma

!include "MUI2.nsh"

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

; Al terminar: abrir el bicho (marcado). Por el explorador, para que arranque como el usuario y no como
; administrador (el instalador lo es).
!define MUI_FINISHPAGE_RUN
!define MUI_FINISHPAGE_RUN_FUNCTION RunBicho

!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

; El idioma del instalador sale del de Windows: castellano o, si no, inglés.
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "Spanish"

LangString CloseFirst ${LANG_ENGLISH} "BiCHO is open. Close it and click Retry."
LangString CloseFirst ${LANG_SPANISH} "BiCHO está abierto. Cerralo y apretá Reintentar."

LangString UninstallName ${LANG_ENGLISH} "Uninstall BiCHO"
LangString UninstallName ${LANG_SPANISH} "Desinstalar BiCHO"

!define UNINST "Software\Microsoft\Windows\CurrentVersion\Uninstall\BiCHO"

; Si el bicho está abierto, sus archivos no se pueden reemplazar: se pide cerrarlo.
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
  ; "installed": el bicho guarda sus datos en %APPDATA%\bicho de cada usuario, no en Archivos de programa.
  FileOpen $1 "$INSTDIR\installed" w
  FileClose $1

  WriteUninstaller "$INSTDIR\uninstall.exe"

  ; Para todos los usuarios de la máquina.
  SetShellVarContext all
  Delete "$SMPROGRAMS\BiCHO.lnk"  ; el acceso suelto de los instaladores de antes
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
  ; El desinstalador corre desde una copia en TEMP: el original puede tardar en cerrarse, y la carpeta no
  ; se borra si es la actual.
  SetOutPath "$TEMP"
  StrCpy $1 0
  again:
    Delete "$INSTDIR\uninstall.exe"
    IfFileExists "$INSTDIR\uninstall.exe" 0 gone
    IntOp $1 $1 + 1
    Sleep 250
    IntCmp $1 20 gone again gone
  gone:
  RMDir "$INSTDIR"  ; solo si quedó vacía

  SetShellVarContext all
  Delete "$SMPROGRAMS\BiCHO.lnk"
  Delete "$SMPROGRAMS\BiCHO\*.lnk"
  RMDir "$SMPROGRAMS\BiCHO"
  Delete "$DESKTOP\BiCHO.lnk"

  ; "Arrancar con Windows" (ajustes) del que desinstala.
  DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "BiCHO"
  DeleteRegKey HKLM "${UNINST}"
SectionEnd

Function RunBicho
  Exec '"$WINDIR\explorer.exe" "$INSTDIR\bicho.exe"'
FunctionEnd
