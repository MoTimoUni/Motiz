; Installationsprogramm für Windows. Installiert nur für den angemeldeten Benutzer, braucht also keine Administratorrechte.
; Aufruf über tools/windows.sh: makensis -DVERSION=... -DFILES=<Ordner> -DOUT=<Datei> notizblatt.nsi
Unicode true
ManifestDPIAware true
SetCompressor /SOLID lzma
!include MUI2.nsh
!include FileFunc.nsh
!include x64.nsh

!define UNINST "Software\Microsoft\Windows\CurrentVersion\Uninstall\Notizblatt"
!define APPKEY "Software\Classes\Applications\notizblatt.exe"

Name "Notizblatt"
OutFile "${OUT}"
RequestExecutionLevel user
InstallDir "$LOCALAPPDATA\Programs\Notizblatt"
!define MUI_ICON "notizblatt.ico"
!define MUI_UNICON "notizblatt.ico"
!define MUI_FINISHPAGE_RUN "$INSTDIR\notizblatt.exe"
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "German"
VIProductVersion "${VERSION}.0"
VIAddVersionKey /LANG=1031 "ProductName" "Notizblatt"
VIAddVersionKey /LANG=1031 "FileDescription" "Notizblatt installieren"
VIAddVersionKey /LANG=1031 "FileVersion" "${VERSION}"
VIAddVersionKey /LANG=1031 "LegalCopyright" "MuPDF: AGPL-3.0"

; Solange Notizblatt läuft, lassen sich seine Dateien nicht ersetzen
!macro WAITCLOSED un
Function ${un}WaitClosed
  again:
    IfFileExists "$INSTDIR\notizblatt.exe" 0 done
    ClearErrors
    FileOpen $0 "$INSTDIR\notizblatt.exe" a
    IfErrors busy
    FileClose $0
    Goto done
  busy:
    MessageBox MB_RETRYCANCEL|MB_ICONINFORMATION "Notizblatt ist noch offen. Bitte schließen und dann auf Wiederholen tippen." /SD IDCANCEL IDRETRY again
    SetErrorLevel 2
    Quit
  done:
FunctionEnd
!macroend
!insertmacro WAITCLOSED ""
!insertmacro WAITCLOSED "un."

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "Notizblatt braucht ein 64-Bit-Windows." /SD IDOK
    Quit
  ${EndIf}
FunctionEnd

Section
  Call WaitClosed
  ; Alte Fassung vollständig ersetzen. Notizen und Einstellungen liegen woanders.
  IfFileExists "$INSTDIR\notizblatt.exe" 0 +2
    RMDir /r "$INSTDIR"
  SetOutPath "$INSTDIR"
  File /r "${FILES}\*"
  WriteUninstaller "$INSTDIR\Entfernen.exe"
  CreateShortcut "$SMPROGRAMS\Notizblatt.lnk" "$INSTDIR\notizblatt.exe"
  ; Unter "Öffnen mit" anbieten, das Standardprogramm für PDFs aber nicht ändern
  WriteRegStr HKCU "${APPKEY}" "FriendlyAppName" "Notizblatt"
  WriteRegStr HKCU "${APPKEY}\shell\open\command" "" '"$INSTDIR\notizblatt.exe" "%1"'
  WriteRegStr HKCU "${APPKEY}\SupportedTypes" ".pdf" ""
  WriteRegStr HKCU "Software\Classes\Notizblatt.pdf" "" "PDF-Dokument"
  WriteRegStr HKCU "Software\Classes\Notizblatt.pdf\shell\open\command" "" '"$INSTDIR\notizblatt.exe" "%1"'
  WriteRegStr HKCU "Software\Classes\.pdf\OpenWithProgids" "Notizblatt.pdf" ""
  WriteRegStr HKCU "${UNINST}" "DisplayName" "Notizblatt"
  WriteRegStr HKCU "${UNINST}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNINST}" "DisplayIcon" "$INSTDIR\notizblatt.exe"
  WriteRegStr HKCU "${UNINST}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNINST}" "UninstallString" '"$INSTDIR\Entfernen.exe"'
  WriteRegStr HKCU "${UNINST}" "QuietUninstallString" '"$INSTDIR\Entfernen.exe" /S'
  WriteRegDWORD HKCU "${UNINST}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINST}" "NoRepair" 1
  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  WriteRegDWORD HKCU "${UNINST}" "EstimatedSize" $0
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
SectionEnd

Section Uninstall
  Call un.WaitClosed
  Delete "$SMPROGRAMS\Notizblatt.lnk"
  DeleteRegKey HKCU "${UNINST}"
  DeleteRegKey HKCU "${APPKEY}"
  DeleteRegKey HKCU "Software\Classes\Notizblatt.pdf"
  DeleteRegValue HKCU "Software\Classes\.pdf\OpenWithProgids" "Notizblatt.pdf"
  ; Nur der Programmordner. Der Notizordner bleibt.
  IfFileExists "$INSTDIR\notizblatt.exe" 0 +2
    RMDir /r "$INSTDIR"
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
SectionEnd
