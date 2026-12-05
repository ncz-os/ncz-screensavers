Unicode true
!include "MUI2.nsh"
!include "x64.nsh"

!ifndef VERSION
!define VERSION "0.1.0"
!endif
!ifndef STAGE
!define STAGE "stage"
!endif

Name "NCZ-OS Black Hole Screensaver"
!ifndef OUTDIR
!define OUTDIR "."
!endif
OutFile "${OUTDIR}\NCZ-BlackHole-Setup-${VERSION}.exe"
InstallDir "$PROGRAMFILES64\NCZ-OS\BlackHole"
InstallDirRegKey HKLM "Software\NCZ-OS\BlackHole" "InstallDir"
RequestExecutionLevel admin
SetCompressor /SOLID lzma

!define MUI_ABORTWARNING
!define MUI_FINISHPAGE_RUN
!define MUI_FINISHPAGE_RUN_TEXT "Prepare graphics now (about two minutes, once)"
!define MUI_FINISHPAGE_RUN_FUNCTION WarmCache
!define MUI_FINISHPAGE_SHOWREADME
!define MUI_FINISHPAGE_SHOWREADME_TEXT "Choose Black Hole as my screensaver"
!define MUI_FINISHPAGE_SHOWREADME_FUNCTION SetSaver

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${STAGE}\LICENSE.txt"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Function WarmCache
  Exec '"$INSTDIR\blackhole_gles3.exe" --warm-cache'
FunctionEnd

Function SetSaver
  WriteRegStr HKCU "Control Panel\Desktop" "SCRNSAVE.EXE" "$SYSDIR\NCZ-BlackHole.scr"
  WriteRegStr HKCU "Control Panel\Desktop" "ScreenSaveActive" "1"
FunctionEnd

Section "Install"
  SetRegView 64
  SetOutPath "$INSTDIR"
  File /r "${STAGE}\app\*"
  ${DisableX64FSRedirection}
  SetOutPath "$SYSDIR"
  File "/oname=NCZ-BlackHole.scr" "${STAGE}\NCZ-BlackHole.scr"
  ${EnableX64FSRedirection}
  WriteRegStr HKLM "Software\NCZ-OS\BlackHole" "InstallDir" "$INSTDIR"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\NCZ-BlackHole" "DisplayName" "NCZ-OS Black Hole Screensaver"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\NCZ-BlackHole" "DisplayVersion" "${VERSION}"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\NCZ-BlackHole" "Publisher" "NCZ-OS"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\NCZ-BlackHole" "URLInfoAbout" "https://www.ncz-os.com"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\NCZ-BlackHole" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  CreateDirectory "$SMPROGRAMS\NCZ-OS"
  CreateShortcut "$SMPROGRAMS\NCZ-OS\Black Hole Screensaver Settings.lnk" "$INSTDIR\blackhole_settings.exe"
  CreateShortcut "$SMPROGRAMS\NCZ-OS\Black Hole Screensaver (preview).lnk" "$INSTDIR\blackhole_gles3.exe" "/s"
SectionEnd

Section "Uninstall"
  SetRegView 64
  ${DisableX64FSRedirection}
  ReadRegStr $0 HKCU "Control Panel\Desktop" "SCRNSAVE.EXE"
  StrCmp $0 "$SYSDIR\NCZ-BlackHole.scr" 0 +3
    DeleteRegValue HKCU "Control Panel\Desktop" "SCRNSAVE.EXE"
    WriteRegStr HKCU "Control Panel\Desktop" "ScreenSaveActive" "0"
  Delete "$SYSDIR\NCZ-BlackHole.scr"
  ${EnableX64FSRedirection}
  Delete "$SMPROGRAMS\NCZ-OS\Black Hole Screensaver Settings.lnk"
  Delete "$SMPROGRAMS\NCZ-OS\Black Hole Screensaver (preview).lnk"
  RMDir "$SMPROGRAMS\NCZ-OS"
  RMDir /r "$INSTDIR"
  DeleteRegKey HKLM "Software\NCZ-OS\BlackHole"
  DeleteRegKey HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\NCZ-BlackHole"
SectionEnd
