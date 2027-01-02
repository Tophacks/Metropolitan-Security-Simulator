; SPDX-License-Identifier: Apache-2.0
; Per-user installer of the desktop preview. It needs no administrator rights.
;   makensis /DSTAGE=<folder from stage.py> /DOUT=<installer.exe> /DVERSION=0.1.0 installer.nsi
Unicode true
!include MUI2.nsh
!define NAME "Metropolitan Security Simulator Preview"
!define STAGED_SUFFIX ".installing"
!define BACKUP_SUFFIX ".previous"
!define KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\MetropolitanSecurityPreview"
Name "${NAME}"
OutFile "${OUT}"
InstallDir "$LOCALAPPDATA\Programs\MetropolitanSecurityPreview"
RequestExecutionLevel user
SetCompressor /SOLID lzma

; Use the same original artwork for Setup, uninstaller, wizard and installed links.
!define MUI_ICON "${STAGE}\branding\MetropolitanSecurity.ico"
!define MUI_UNICON "${STAGE}\branding\MetropolitanSecurity.ico"
!define MUI_HEADERIMAGE
!define MUI_HEADERIMAGE_RIGHT
!define MUI_HEADERIMAGE_BITMAP "${STAGE}\branding\header.bmp"
!define MUI_HEADERIMAGE_UNBITMAP "${STAGE}\branding\header.bmp"
!define MUI_WELCOMEFINISHPAGE_BITMAP "${STAGE}\branding\wizard.bmp"

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${STAGE}\LICENSE"
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_RUN
!define MUI_FINISHPAGE_RUN_FUNCTION Start
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

VIProductVersion "0.1.1.0"
VIAddVersionKey /LANG=1033 "ProductName" "${NAME}"
VIAddVersionKey /LANG=1033 "CompanyName" "TopHacks"
VIAddVersionKey /LANG=1033 "FileDescription" "Metropolitan Security Simulator Setup"
VIAddVersionKey /LANG=1033 "ProductVersion" "${VERSION}"
VIAddVersionKey /LANG=1033 "FileVersion" "${VERSION}"
VIAddVersionKey /LANG=1033 "OriginalFilename" "MetropolitanSecurityPreview-Setup.exe"

; The folder is fixed, so removing it can never touch files of somebody else. Saved cities live outside it and are kept.
!define DISTRICT_ARGUMENTS '"$INSTDIR\Tools\command_centre\server.py" --open --port 0 --saves "$LOCALAPPDATA\MetropolitanSecurity\saves"'

!define TOWN_ARGUMENTS '"$INSTDIR\Tools\command_centre\server.py" --open --port 0 --town12 --saves "$LOCALAPPDATA\MetropolitanSecurity\town12-saves"'
!define REGION_ARGUMENTS '"$INSTDIR\Tools\command_centre\server.py" --open --port 0 --region --saves "$LOCALAPPDATA\MetropolitanSecurity\region-saves"'

Function Start
  Exec '"$INSTDIR\runtime\python.exe" ${TOWN_ARGUMENTS}'
FunctionEnd

Function .onInit
  StrCpy $INSTDIR "$LOCALAPPDATA\Programs\MetropolitanSecurityPreview" ; ignores /D= on the command line
  System::Call 'kernel32::CreateMutexW(p 0, i 0, w "Local\MetropolitanSecurityPreviewInstaller") p.r0 ?e'
  Pop $1
  StrCmp $0 0 busy
  StrCmp $1 183 busy ready
  busy:
    MessageBox MB_OK|MB_ICONEXCLAMATION "Another preview installation is running. Try again when it finishes." /SD IDOK
    SetErrorLevel 1
    Quit
  ready:
FunctionEnd

Section
  ; Stage the complete new package beside the current installation first.
  ; Never delete the active version before extraction succeeds.
  SetOutPath "$LOCALAPPDATA\Programs"
  IfFileExists "$INSTDIR${BACKUP_SUFFIX}\." 0 prepare
  IfFileExists "$INSTDIR\." cleanup_previous
  ClearErrors
  Rename "$INSTDIR${BACKUP_SUFFIX}" "$INSTDIR"
  IfErrors failed
  Goto prepare
  cleanup_previous:
  ClearErrors
  RMDir /r "$INSTDIR${BACKUP_SUFFIX}"
  IfErrors failed
  prepare:
  ClearErrors
  RMDir /r "$INSTDIR${STAGED_SUFFIX}"
  IfFileExists "$INSTDIR${STAGED_SUFFIX}\." failed
  SetOutPath "$INSTDIR${STAGED_SUFFIX}"
  ClearErrors
  File /r "${STAGE}\*"
  IfErrors failed
  WriteUninstaller "$INSTDIR${STAGED_SUFFIX}\uninstall.exe"
  IfErrors failed
  SetOutPath "$LOCALAPPDATA\Programs"

  ; The old installation is still intact if this rename fails (e.g. it is in use).
  IfFileExists "$INSTDIR\." 0 activate
  IfFileExists "$INSTDIR\uninstall.exe" existing
  IfFileExists "$INSTDIR\COMMIT.txt" existing failed
  existing:
  ClearErrors
  Rename "$INSTDIR" "$INSTDIR${BACKUP_SUFFIX}"
  IfErrors failed
  activate:
  ClearErrors
  Rename "$INSTDIR${STAGED_SUFFIX}" "$INSTDIR"
  IfErrors rollback
  RMDir /r "$INSTDIR${BACKUP_SUFFIX}"
  SetOutPath "$INSTDIR"
  CreateDirectory "$SMPROGRAMS\${NAME}"
  CreateShortCut "$SMPROGRAMS\${NAME}\Command centre.lnk" "$INSTDIR\runtime\python.exe" '${TOWN_ARGUMENTS}' "$INSTDIR\branding\MetropolitanSecurity.ico" 0
  CreateShortCut "$SMPROGRAMS\${NAME}\Greater Harrowgate (generated city).lnk" "$INSTDIR\runtime\python.exe" '${REGION_ARGUMENTS}' "$INSTDIR\branding\MetropolitanSecurity.ico" 0
  CreateShortCut "$SMPROGRAMS\${NAME}\First district.lnk" "$INSTDIR\runtime\python.exe" '${DISTRICT_ARGUMENTS}' "$INSTDIR\branding\MetropolitanSecurity.ico" 0
  CreateShortCut "$SMPROGRAMS\${NAME}\Training yard.lnk" "$INSTDIR\runtime\python.exe" '${DISTRICT_ARGUMENTS} --yard' "$INSTDIR\branding\MetropolitanSecurity.ico" 0
  CreateShortCut "$SMPROGRAMS\${NAME}\Uninstall.lnk" "$INSTDIR\uninstall.exe" '' "$INSTDIR\branding\MetropolitanSecurity.ico" 0
  CreateShortCut "$DESKTOP\${NAME}.lnk" "$INSTDIR\runtime\python.exe" '${TOWN_ARGUMENTS}' "$INSTDIR\branding\MetropolitanSecurity.ico" 0
  WriteRegStr HKCU "${KEY}" "DisplayName" "${NAME}"
  WriteRegStr HKCU "${KEY}" "DisplayIcon" "$INSTDIR\branding\MetropolitanSecurity.ico,0"
  WriteRegStr HKCU "${KEY}" "Publisher" "TopHacks"
  WriteRegStr HKCU "${KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegDWORD HKCU "${KEY}" "NoModify" 1
  WriteRegDWORD HKCU "${KEY}" "NoRepair" 1
  WriteRegStr HKCU "${KEY}" "InstallLocation" "$INSTDIR"
  Goto done

  rollback:
    ; Keep the original installation available if activation fails. If recovery
    ; itself fails, the next installer restores the .previous directory.
    IfFileExists "$INSTDIR${BACKUP_SUFFIX}\." 0 failed
    Rename "$INSTDIR${BACKUP_SUFFIX}" "$INSTDIR"
  failed:
    SetOutPath "$LOCALAPPDATA\Programs"
    RMDir /r "$INSTDIR${STAGED_SUFFIX}"
    MessageBox MB_OK|MB_ICONEXCLAMATION "Setup could not replace the preview. Close the simulator and try again. Existing saved cities have not been removed." /SD IDOK
    SetErrorLevel 1
    Quit
  done:
SectionEnd

Section "Uninstall"
  RMDir /r "$LOCALAPPDATA\Programs\MetropolitanSecurityPreview"
  RMDir /r "$SMPROGRAMS\${NAME}"
  Delete "$DESKTOP\${NAME}.lnk"
  DeleteRegKey HKCU "${KEY}"
SectionEnd
