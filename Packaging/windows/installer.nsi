; SPDX-License-Identifier: Apache-2.0
; Per-user installer of the desktop preview. It needs no administrator rights.
;   makensis /DSTAGE=<folder from stage.py> /DOUT=<installer.exe> /DVERSION=0.1.0 installer.nsi
Unicode true
!include MUI2.nsh
!define NAME "Metropolitan Security Simulator Preview"
!define KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\MetropolitanSecurityPreview"
Name "${NAME}"
OutFile "${OUT}"
InstallDir "$LOCALAPPDATA\Programs\MetropolitanSecurityPreview"
RequestExecutionLevel user
SetCompressor /SOLID lzma

!insertmacro MUI_PAGE_LICENSE "${STAGE}\LICENSE"
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_RUN
!define MUI_FINISHPAGE_RUN_FUNCTION Start
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

; The folder is fixed, so removing it can never touch files of somebody else. Saved cities live outside it and are kept.
!define DISTRICT_ARGUMENTS '"$INSTDIR\Tools\command_centre\server.py" --open --port 0 --saves "$LOCALAPPDATA\MetropolitanSecurity\saves"'

!define TOWN_ARGUMENTS '"$INSTDIR\Tools\command_centre\server.py" --open --port 0 --town12 --saves "$LOCALAPPDATA\MetropolitanSecurity\town12-saves"'
!define REGION_ARGUMENTS '"$INSTDIR\Tools\command_centre\server.py" --open --port 0 --region --saves "$LOCALAPPDATA\MetropolitanSecurity\region-saves"'

Function Start
  Exec '"$INSTDIR\runtime\python.exe" ${TOWN_ARGUMENTS}'
FunctionEnd

Function .onInit
  StrCpy $INSTDIR "$LOCALAPPDATA\Programs\MetropolitanSecurityPreview" ; ignores /D= on the command line
FunctionEnd

Section
  RMDir /r "$INSTDIR"
  SetOutPath "$INSTDIR"
  File /r "${STAGE}\*"
  WriteUninstaller "$INSTDIR\uninstall.exe"
  CreateDirectory "$SMPROGRAMS\${NAME}"
  CreateShortCut "$SMPROGRAMS\${NAME}\Command centre.lnk" "$INSTDIR\runtime\python.exe" '${TOWN_ARGUMENTS}'
  CreateShortCut "$SMPROGRAMS\${NAME}\Greater Harrowgate (generated city).lnk" "$INSTDIR\runtime\python.exe" '${REGION_ARGUMENTS}'
  CreateShortCut "$SMPROGRAMS\${NAME}\First district.lnk" "$INSTDIR\runtime\python.exe" '${DISTRICT_ARGUMENTS}'
  CreateShortCut "$SMPROGRAMS\${NAME}\Training yard.lnk" "$INSTDIR\runtime\python.exe" '${DISTRICT_ARGUMENTS} --yard'
  CreateShortCut "$SMPROGRAMS\${NAME}\Uninstall.lnk" "$INSTDIR\uninstall.exe"
  CreateShortCut "$DESKTOP\${NAME}.lnk" "$INSTDIR\runtime\python.exe" '${TOWN_ARGUMENTS}'
  WriteRegStr HKCU "${KEY}" "DisplayName" "${NAME}"
  WriteRegStr HKCU "${KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegDWORD HKCU "${KEY}" "NoModify" 1
  WriteRegDWORD HKCU "${KEY}" "NoRepair" 1
SectionEnd

Section "Uninstall"
  RMDir /r "$LOCALAPPDATA\Programs\MetropolitanSecurityPreview"
  RMDir /r "$SMPROGRAMS\${NAME}"
  Delete "$DESKTOP\${NAME}.lnk"
  DeleteRegKey HKCU "${KEY}"
SectionEnd
