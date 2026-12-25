; Installationsprogramm für Windows. Installiert nur für den angemeldeten Benutzer, braucht also keine Administratorrechte.
; Aufruf über tools/windows.sh: makensis -DVERSION=... -DFILES=<Ordner> -DOUT=<Datei> motiz.nsi
Unicode true
ManifestDPIAware true
SetCompressor /SOLID lzma
!include MUI2.nsh
!include FileFunc.nsh
!include x64.nsh
!include LogicLib.nsh

!define UNINST "Software\Microsoft\Windows\CurrentVersion\Uninstall\Motiz"
!define APPKEY "Software\Classes\Applications\motiz.exe"
; Bis 0.4 hieß das Programm Notizblatt
!define OLDUNINST "Software\Microsoft\Windows\CurrentVersion\Uninstall\Notizblatt"
Var Old

Name "Motiz"
OutFile "${OUT}"
RequestExecutionLevel user
InstallDir "$LOCALAPPDATA\Programs\Motiz"
!define MUI_ICON "motiz.ico"
!define MUI_UNICON "motiz.ico"
!define MUI_FINISHPAGE_RUN "$INSTDIR\motiz.exe"
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English" ; die erste gilt für alle anderen Sprachen
!insertmacro MUI_LANGUAGE "German"
VIProductVersion "${VERSION}.0"
!macro VERSIONINFO lang description
  VIAddVersionKey /LANG=${lang} "ProductName" "Motiz"
  VIAddVersionKey /LANG=${lang} "FileDescription" "${description}"
  VIAddVersionKey /LANG=${lang} "FileVersion" "${VERSION}"
  VIAddVersionKey /LANG=${lang} "LegalCopyright" "Copyright (C) 2026 MoTimo. AGPL-3.0-or-later"
  VIAddVersionKey /LANG=${lang} "CompanyName" "MoTimo"
!macroend
!insertmacro VERSIONINFO 1033 "Motiz Setup"
!insertmacro VERSIONINFO 1031 "Motiz installieren"
!macro TEXT name german english
  LangString ${name} 1031 "${german}"
  LangString ${name} 1033 "${english}"
!macroend
!insertmacro TEXT StillOpen "Motiz ist noch offen. Bitte schließen und dann auf Wiederholen tippen." "Motiz is still open. Please close it, then choose Retry."
!insertmacro TEXT Needs64 "Motiz braucht ein 64-Bit-Windows." "Motiz needs 64-bit Windows."
!insertmacro TEXT NoSpace "Motiz ließ sich nicht entpacken. Ist noch genug Platz frei?" "Motiz could not be unpacked. Is there enough free space?"
!insertmacro TEXT InUse "Der Programmordner ist gerade in Benutzung. Die alte Version bleibt, bitte später noch einmal versuchen." "The program folder is in use. The old version stays, please try again later."
!insertmacro TEXT NoSwap "Motiz ließ sich nicht austauschen. Die alte Version bleibt." "Motiz could not be replaced. The old version stays."
!insertmacro TEXT PdfType "PDF-Dokument" "PDF document"

; Solange Motiz läuft, lassen sich seine Dateien nicht ersetzen. Ohne Fenster (Update aus dem Programm heraus)
; bis zu 60 Sekunden warten, sonst nachfragen. $3: die Programmdatei
!macro WAITCLOSED un
Function ${un}WaitClosed
  StrCpy $1 0
  again:
    IfFileExists "$3" 0 done
    ClearErrors
    FileOpen $0 "$3" a
    IfErrors busy
    FileClose $0
    Goto done
  busy:
    IntOp $1 $1 + 1
    ${If} ${Silent}
    ${AndIf} $1 < 240
      Sleep 250
      Goto again
    ${EndIf}
    MessageBox MB_RETRYCANCEL|MB_ICONINFORMATION "$(StillOpen)" /SD IDCANCEL IDRETRY again
    RMDir /r "$INSTDIR.neu"
    SetErrorLevel 2
    Quit
  done:
FunctionEnd
!macroend
!insertmacro WAITCLOSED ""
!insertmacro WAITCLOSED "un."

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "$(Needs64)" /SD IDOK
    Quit
  ${EndIf}
  ReadRegStr $Old HKCU "${OLDUNINST}" "InstallLocation"
  ${IfNot} ${FileExists} "$Old\notizblatt.exe"
    StrCpy $Old ""
  ${EndIf}
FunctionEnd

; Eine vorhandene Fassung wird ersetzt, ohne sie vorher zu entfernen. Notizen und Einstellungen liegen woanders.
; Erst daneben auspacken, dann die Ordner tauschen: Bricht etwas ab, läuft die alte Fassung weiter.
Section
  RMDir /r "$INSTDIR.neu"
  SetOutPath "$INSTDIR.neu"
  ClearErrors
  File /r "${FILES}\*"
  SetOutPath "$TEMP" ; sonst hält das Installationsprogramm den Ordner fest
  ${If} ${Errors}
    RMDir /r "$INSTDIR.neu"
    MessageBox MB_ICONSTOP "$(NoSpace)" /SD IDOK
    SetErrorLevel 3
    Quit
  ${EndIf}
  ${If} $Old != ""
    StrCpy $3 "$Old\notizblatt.exe"
    Call WaitClosed
  ${EndIf}
  StrCpy $3 "$INSTDIR\motiz.exe"
  Call WaitClosed
  RMDir /r "$INSTDIR.alt"
  StrCpy $1 0
  swap:
    ClearErrors
    ${If} ${FileExists} "$INSTDIR\*.*"
      Rename "$INSTDIR" "$INSTDIR.alt"
    ${EndIf}
    ${If} ${Errors} ; ein Virenscanner oder Explorer schaut noch hinein
      IntOp $1 $1 + 1
      ${If} $1 < 40
        Sleep 250
        Goto swap
      ${EndIf}
      RMDir /r "$INSTDIR.neu"
      MessageBox MB_ICONSTOP "$(InUse)" /SD IDOK
      SetErrorLevel 4
      Quit
    ${EndIf}
  ClearErrors
  Rename "$INSTDIR.neu" "$INSTDIR"
  ${If} ${Errors}
    Rename "$INSTDIR.alt" "$INSTDIR"
    MessageBox MB_ICONSTOP "$(NoSwap)" /SD IDOK
    SetErrorLevel 4
    Quit
  ${EndIf}
  RMDir /r "$INSTDIR.alt"
  SetOutPath "$INSTDIR"
  WriteUninstaller "$INSTDIR\Entfernen.exe"
  CreateShortcut "$SMPROGRAMS\Motiz.lnk" "$INSTDIR\motiz.exe"
  ; Unter "Öffnen mit" anbieten, das Standardprogramm für PDFs aber nicht ändern
  WriteRegStr HKCU "${APPKEY}" "FriendlyAppName" "Motiz"
  WriteRegStr HKCU "${APPKEY}\shell\open\command" "" '"$INSTDIR\motiz.exe" "%1"'
  WriteRegStr HKCU "${APPKEY}\SupportedTypes" ".pdf" ""
  WriteRegStr HKCU "Software\Classes\Motiz.pdf" "" "$(PdfType)"
  WriteRegStr HKCU "Software\Classes\Motiz.pdf\shell\open\command" "" '"$INSTDIR\motiz.exe" "%1"'
  WriteRegStr HKCU "Software\Classes\.pdf\OpenWithProgids" "Motiz.pdf" ""
  WriteRegStr HKCU "${UNINST}" "DisplayName" "Motiz"
  WriteRegStr HKCU "${UNINST}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNINST}" "DisplayIcon" "$INSTDIR\motiz.exe"
  WriteRegStr HKCU "${UNINST}" "Publisher" "MoTimo"
  WriteRegStr HKCU "${UNINST}" "URLInfoAbout" "https://motiz.piepwatch.de"
  WriteRegStr HKCU "${UNINST}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNINST}" "UninstallString" '"$INSTDIR\Entfernen.exe"'
  WriteRegStr HKCU "${UNINST}" "QuietUninstallString" '"$INSTDIR\Entfernen.exe" /S'
  WriteRegDWORD HKCU "${UNINST}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINST}" "NoRepair" 1
  ; Das alte Notizblatt ablösen. Einstellungen holt sich Motiz beim ersten Start, Notizen liegen woanders.
  ${If} $Old != ""
    RMDir /r "$Old"
    Delete "$SMPROGRAMS\Notizblatt.lnk"
    DeleteRegKey HKCU "${OLDUNINST}"
    DeleteRegKey HKCU "Software\Classes\Applications\notizblatt.exe"
    DeleteRegKey HKCU "Software\Classes\Notizblatt.pdf"
    DeleteRegValue HKCU "Software\Classes\.pdf\OpenWithProgids" "Notizblatt.pdf"
  ${EndIf}
  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  WriteRegDWORD HKCU "${UNINST}" "EstimatedSize" $0
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
  ; „Jetzt neu starten“ im Programm
  ${GetParameters} $0
  ClearErrors
  ${GetOptions} $0 "/START" $1
  ${IfNot} ${Errors}
    Exec '"$INSTDIR\motiz.exe"'
  ${EndIf}
SectionEnd

Section Uninstall
  StrCpy $3 "$INSTDIR\motiz.exe"
  Call un.WaitClosed
  Delete "$SMPROGRAMS\Motiz.lnk"
  DeleteRegKey HKCU "${UNINST}"
  DeleteRegKey HKCU "${APPKEY}"
  DeleteRegKey HKCU "Software\Classes\Motiz.pdf"
  DeleteRegValue HKCU "Software\Classes\.pdf\OpenWithProgids" "Motiz.pdf"
  ; Nur der Programmordner. Der Notizordner bleibt.
  IfFileExists "$INSTDIR\motiz.exe" 0 +2
    RMDir /r "$INSTDIR"
  ; Vorschaubilder und der Text, den sich die Suche in allen Dateien gemerkt hat. Die Ordner darüber nur, wenn sie leer sind.
  RMDir /r "$LOCALAPPDATA\Motiz\Motiz\cache"
  RMDir "$LOCALAPPDATA\Motiz\Motiz"
  RMDir "$LOCALAPPDATA\Motiz"
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
SectionEnd
