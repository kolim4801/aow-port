Unicode true
RequestExecutionLevel user
SetCompressor /SOLID lzma
!include "MUI2.nsh"
!ifndef VERSION
!define VERSION "1.0.1"
!endif
!ifndef STAGE
!error "STAGE is required"
!endif
!ifndef OUTPUT
!error "OUTPUT is required"
!endif
Name "Age of Wonders Native Port (${VERSION})"
OutFile "${OUTPUT}"
InstallDir "$LOCALAPPDATA\AoWPort"
InstallDirRegKey HKCU "Software\AoWPort" "InstallDir"
!define MUI_ABORTWARNING
!define MUI_FINISHPAGE_RUN "$INSTDIR\bin\aow-setup-wizard.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Launch Age of Wonders Setup Wizard now (recommended)"
!define MUI_FINISHPAGE_SHOWREADME "$INSTDIR\SETUP-WINDOWS.txt"
!define MUI_FINISHPAGE_SHOWREADME_TEXT "View 1-click setup guide"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${STAGE}\LICENSE"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"
Section "Age of Wonders Native Port & Setup Wizard"
  SetOutPath "$INSTDIR\bin"
  File "${STAGE}\bin\*.*"
  SetOutPath "$INSTDIR\manifests"
  File "${STAGE}\manifests\*.*"
  SetOutPath "$INSTDIR"
  File "${STAGE}\Play.bat"
  File "${STAGE}\Setup.bat"
  File "${STAGE}\SETUP-WINDOWS.txt"
  File "${STAGE}\README.md"
  File "${STAGE}\LICENSE"
  File "${STAGE}\LICENSE-docs"
  File "${STAGE}\LEGAL.md"
  !if /FileExists "${STAGE}\THIRD_PARTY.md"
    File "${STAGE}\THIRD_PARTY.md"
  !endif
  CreateDirectory "$SMPROGRAMS\Age of Wonders Native Port"
  CreateShortCut "$SMPROGRAMS\Age of Wonders Native Port\Age of Wonders Native Port Setup & Settings.lnk" "$INSTDIR\bin\aow-setup-wizard.exe"
  CreateShortCut "$SMPROGRAMS\Age of Wonders Native Port\Uninstall.lnk" "$INSTDIR\Uninstall.exe"
  CreateShortCut "$DESKTOP\Age of Wonders Setup Wizard.lnk" "$INSTDIR\bin\aow-setup-wizard.exe"
  WriteRegStr HKCU "Software\AoWPort" "InstallDir" "$INSTDIR"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\AoWPort" "DisplayName" "Age of Wonders Native Port"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\AoWPort" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\AoWPort" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\AoWPort" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\AoWPort" "Publisher" "Good Old Games Dev"
  WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\AoWPort" "NoModify" 1
  WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\AoWPort" "NoRepair" 1
  WriteUninstaller "$INSTDIR\Uninstall.exe"
SectionEnd
Section "Uninstall"
  Delete "$DESKTOP\Age of Wonders Setup Wizard.lnk"
  Delete "$DESKTOP\Age of Wonders Native Port.lnk"
  Delete "$SMPROGRAMS\Age of Wonders Native Port\Age of Wonders Native Port.lnk"
  Delete "$SMPROGRAMS\Age of Wonders Native Port\Age of Wonders Native Port Setup & Settings.lnk"
  Delete "$SMPROGRAMS\Age of Wonders Native Port\Uninstall.lnk"
  RMDir "$SMPROGRAMS\Age of Wonders Native Port"
  RMDir /r "$INSTDIR\bin"
  RMDir /r "$INSTDIR\manifests"
  Delete "$INSTDIR\Play.bat"
  Delete "$INSTDIR\Setup.bat"
  Delete "$INSTDIR\Play Age of Wonders Native Port.bat"
  Delete "$INSTDIR\Age of Wonders Native Port Setup.bat"
  Delete "$INSTDIR\SETUP-WINDOWS.txt"
  Delete "$INSTDIR\README.md"
  Delete "$INSTDIR\LICENSE"
  Delete "$INSTDIR\LICENSE-docs"
  Delete "$INSTDIR\CREDITS.md"
  Delete "$INSTDIR\LEGAL.md"
  Delete "$INSTDIR\THIRD_PARTY.md"
  Delete "$INSTDIR\settings.ini"
  Delete "$INSTDIR\.gogsetup-launcher.ini"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
  DeleteRegKey HKCU "Software\AoWPort"
  DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\AoWPort"
SectionEnd
