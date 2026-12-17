; windows/uranographia.nsi — el instalador de Uranographia para Windows 7 en adelante, con NSIS (makensis corre en
; Linux). Lo arma la acción .github/workflows/windows.yml con cada cambio en main; a mano:
;   sh observatorium/windows/make-app.sh uranographia .        → la carpeta uranographia-win7-i686 (y su zip)
;   makensis -DSRC=<esa carpeta> -DVER=0.2 -DOUT=uranographia-win7-setup.exe windows/uranographia.nsi
; Instala en Program Files\Sculptor Observatorium\Uranographia, con acceso en el menú Inicio (carpeta «Sculptor
; Observatorium») y en el escritorio. El desinstalador sigue la regla de Linux: borra el programa y pregunta si
; borra también los archivos del usuario (%LOCALAPPDATA%\uranographia; por omisión, no). El idioma compartido
; (%LOCALAPPDATA%\sculptor-astro-soft) no lo toca: es de la suite.
!ifndef ICON
!define ICON "../art/icon/uranographia.ico"
!endif
Unicode true
SetCompressor /SOLID lzma
!include "MUI2.nsh"

!define APP      "Uranographia"
!define APPID    "uranographia"
!define SUITE    "Sculptor Observatorium"
!define PUB      "Sculptor Astro Soft"
!define UNKEY    "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPID}"

Name "${APP} ${VER}"
OutFile "${OUT}"
InstallDir "$PROGRAMFILES\${SUITE}\${APP}"
InstallDirRegKey HKLM "${UNKEY}" "InstallLocation"
RequestExecutionLevel admin
BrandingText "${PUB}"
!ifndef VIVER
!define VIVER "${VER}.0.0"   ; cuatro números: 0.2 → 0.2.0.0
!endif
VIProductVersion "${VIVER}"
VIAddVersionKey "ProductName" "${APP}"
VIAddVersionKey "CompanyName" "${PUB}"
VIAddVersionKey "FileVersion" "${VER}"
VIAddVersionKey "FileDescription" "Instalador de ${APP}"
VIAddVersionKey "LegalCopyright" "GPL v3"

!define MUI_ICON "${ICON}"
!define MUI_UNICON "${ICON}"
!define MUI_ABORTWARNING
!define MUI_FINISHPAGE_RUN "$INSTDIR\bin\${APPID}.exe"
!insertmacro MUI_PAGE_LICENSE "$(LicenseFile)"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "Spanish"
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "French"
!insertmacro MUI_LANGUAGE "PortugueseBR"
LicenseLangString LicenseFile ${LANG_SPANISH} "${SRC}\LICENSE.txt"
LicenseLangString LicenseFile ${LANG_ENGLISH} "${SRC}\LICENSE.txt"
LicenseLangString LicenseFile ${LANG_FRENCH} "${SRC}\LICENSE.txt"
LicenseLangString LicenseFile ${LANG_PORTUGUESEBR} "${SRC}\LICENSE.txt"

LangString KeepData ${LANG_SPANISH} "¿Borrar también tus mapas, campos y paquetes de estrellas?$\n$\n(Están en $LOCALAPPDATA\${APPID}. Si respondés No, quedan para una instalación nueva.)"
LangString KeepData ${LANG_ENGLISH} "Also delete your charts, fields and star packs?$\n$\n(They are in $LOCALAPPDATA\${APPID}. If you answer No, they stay for a new installation.)"
LangString KeepData ${LANG_FRENCH} "Effacer aussi vos cartes, champs et paquets d’étoiles ?$\n$\n(Ils sont dans $LOCALAPPDATA\${APPID}. Si vous répondez Non, ils restent pour une nouvelle installation.)"
LangString KeepData ${LANG_PORTUGUESEBR} "Apagar também seus mapas, campos e pacotes de estrelas?$\n$\n(Estão em $LOCALAPPDATA\${APPID}. Se responder Não, ficam para uma nova instalação.)"

Function .onInit
  !insertmacro MUI_LANGDLL_DISPLAY
FunctionEnd

Section "${APP}"
  SetShellVarContext all
  SetOutPath "$INSTDIR"
  File /r /x LEEME.txt "${SRC}\*.*"   ; LEEME.txt es el del zip portable
  WriteUninstaller "$INSTDIR\desinstalar.exe"
  CreateDirectory "$SMPROGRAMS\${SUITE}"
  CreateShortcut "$SMPROGRAMS\${SUITE}\${APP}.lnk" "$INSTDIR\bin\${APPID}.exe" "" "$INSTDIR\bin\${APPID}.exe" 0
  CreateShortcut "$DESKTOP\${APP}.lnk" "$INSTDIR\bin\${APPID}.exe" "" "$INSTDIR\bin\${APPID}.exe" 0
  WriteRegStr HKLM "${UNKEY}" "DisplayName" "${APP} ${VER}"
  WriteRegStr HKLM "${UNKEY}" "DisplayVersion" "${VER}"
  WriteRegStr HKLM "${UNKEY}" "Publisher" "${PUB}"
  WriteRegStr HKLM "${UNKEY}" "URLInfoAbout" "https://sculptor-astro.net/"
  WriteRegStr HKLM "${UNKEY}" "DisplayIcon" "$INSTDIR\bin\${APPID}.exe"
  WriteRegStr HKLM "${UNKEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${UNKEY}" "UninstallString" '"$INSTDIR\desinstalar.exe"'
  WriteRegDWORD HKLM "${UNKEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNKEY}" "NoRepair" 1
SectionEnd

Function un.onInit
  !insertmacro MUI_UNGETLANGUAGE
FunctionEnd

Section "Uninstall"
  SetShellVarContext all
  Delete "$SMPROGRAMS\${SUITE}\${APP}.lnk"
  RMDir "$SMPROGRAMS\${SUITE}"
  Delete "$DESKTOP\${APP}.lnk"
  RMDir /r "$INSTDIR"
  RMDir "$PROGRAMFILES\${SUITE}"
  DeleteRegKey HKLM "${UNKEY}"
  ; los archivos del usuario quedan, salvo que diga que sí (como uninstall.sh en Linux)
  SetShellVarContext current
  MessageBox MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2 "$(KeepData)" /SD IDNO IDNO keep
    RMDir /r "$LOCALAPPDATA\${APPID}"
  keep:
SectionEnd
