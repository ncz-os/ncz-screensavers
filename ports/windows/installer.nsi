Unicode true
!include "MUI2.nsh"
!include "x64.nsh"
!include "FileFunc.nsh"
!include "Sections.nsh"
!include "LogicLib.nsh"

!ifndef VERSION
!define VERSION "0.1.0"
!endif
!ifndef STAGE
!define STAGE "stage"
!endif
!ifndef OUTDIR
!define OUTDIR "."
!endif

; One installer for everyone (NSIS MultiUser).
;   Just me   (default) : no admin, files under %LOCALAPPDATA%, only HKCU is written
;   All users           : needs administrator rights; .scr goes to System32
; Silent: /S /CURRENTUSER (default) or /S /ALLUSERS (needs an elevated prompt).
OutFile "${OUTDIR}\NCZ-BlackHole-Setup-${VERSION}.exe"
!define MULTIUSER_EXECUTIONLEVEL Highest
!define MULTIUSER_MUI
!define MULTIUSER_INSTALLMODE_COMMANDLINE
!define MULTIUSER_INSTALLMODE_DEFAULT_CURRENTUSER
!define MULTIUSER_INSTALLMODE_64_BIT 1
!define MULTIUSER_INSTALLMODE_INSTDIR "NCZ-OS\BlackHole"
!define MULTIUSER_INSTALLMODE_INSTDIR_REGISTRY_KEY "Software\NCZ-OS\BlackHole"
!define MULTIUSER_INSTALLMODE_INSTDIR_REGISTRY_VALUENAME "InstallDir"
!include "MultiUser.nsh"
; Registry root follows the chosen mode (SHCTX = HKLM for all users, HKCU for just me).
!define ROOT SHCTX
Var SCR

Name "NCZ-OS Black Hole Screensaver"
SetCompressor /SOLID lzma

!define DESK "Control Panel\Desktop"
!define PREV "Software\NCZ-OS\BlackHole\Prev"
!define UNK "Software\Microsoft\Windows\CurrentVersion\Uninstall\NCZ-BlackHole"

Var WarmWait

!define MUI_ABORTWARNING
!define MUI_WELCOMEPAGE_TEXT "This installs the NCZ-OS Black Hole screensaver.$\r$\n$\r$\nIntegrated graphics use the light voxel engine and need no preparation. On faster graphics cards the first run prepares the ray marching engine. That can take minutes, once. If it is not ready after 30 seconds, the voxel engine draws in the meantime.$\r$\n$\r$\nClick Next to continue."
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${STAGE}\LICENSE.txt"
!insertmacro MULTIUSER_PAGE_INSTALLMODE
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

; $0 = "valueName" ; saves "was it set" and its data under Prev, once only.
!macro SavePrev NAME
  ClearErrors
  ReadRegStr $1 HKCU "${DESK}" "${NAME}"
  ${If} ${Errors}
    WriteRegStr HKCU "${PREV}" "${NAME}.set" "0"
  ${Else}
    WriteRegStr HKCU "${PREV}" "${NAME}.set" "1"
    WriteRegStr HKCU "${PREV}" "${NAME}" "$1"
  ${EndIf}
!macroend

!macro RestorePrev NAME
  ReadRegStr $1 HKCU "${PREV}" "${NAME}.set"
  ${If} $1 == "1"
    ReadRegStr $2 HKCU "${PREV}" "${NAME}"
    WriteRegStr HKCU "${DESK}" "${NAME}" "$2"
  ${ElseIf} $1 == "0"
    DeleteRegValue HKCU "${DESK}" "${NAME}"
  ${EndIf}
!macroend

; Where the .scr lives for the chosen mode. All users: System32 (listed by the Screen Saver Settings
; dialog). Just me: the install folder.
!macro SetScrPath
  ${If} $MultiUser.InstallMode == "AllUsers"
    StrCpy $SCR "$WINDIR\System32\NCZ-BlackHole.scr"
  ${Else}
    StrCpy $SCR "$INSTDIR\NCZ-BlackHole.scr"
  ${EndIf}
!macroend

; Windows locks the file of a running program. An install would then replace the
; other files and keep the old engine, so nothing is written before these are
; free. A file that opens for writing is not in use.
!macro CheckFree FILE
  ${If} ${FileExists} "${FILE}"
    ClearErrors
    FileOpen $1 "${FILE}" a
    ${If} ${Errors}
      StrCpy $0 "1"
    ${Else}
      FileClose $1
    ${EndIf}
  ${EndIf}
!macroend

; Closes a running saver, after asking in a normal install. The settings app is
; never closed for the user: it may hold changes that are not saved.
!macro CloseRunning UN
Function ${UN}CloseRunning
  StrCpy $2 0
  ${Do}
    StrCpy $0 "0"
    !insertmacro CheckFree "$INSTDIR\blackhole_gles3.exe"
    ${DisableX64FSRedirection}
    !insertmacro CheckFree "$SCR"
    ${EnableX64FSRedirection}
    StrCpy $3 $0
    !insertmacro CheckFree "$INSTDIR\blackhole_settings.exe"
    ${If} $0 == "0"
      ${ExitDo}
    ${EndIf}
    IntOp $2 $2 + 1
    ${If} $2 > 3
    ${AndIf} ${Silent}
      ${ExitDo}
    ${EndIf}
    ${If} $3 == "0"
      MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "The Black Hole settings app is open. Save your changes and close it, then choose Retry." /SD IDRETRY IDRETRY +2
      ${ExitDo}
    ${Else}
      MessageBox MB_OKCANCEL|MB_ICONEXCLAMATION "Black Hole is running. Choose OK to close it and continue." /SD IDOK IDOK +2
      ${ExitDo}
      nsExec::Exec 'taskkill /F /IM blackhole_gles3.exe'
      Pop $1
      nsExec::Exec 'taskkill /F /IM NCZ-BlackHole.scr'
      Pop $1
    ${EndIf}
    Sleep 1000
  ${Loop}
  ${If} $0 != "0"
    DetailPrint "Black Hole is still running. Nothing was changed."
    SetErrorLevel 3
    ${If} ${Silent}
      Quit
    ${EndIf}
    Abort "Black Hole is still running. Nothing was changed."
  ${EndIf}
FunctionEnd
!macroend
!insertmacro CloseRunning ""
!insertmacro CloseRunning "un."

Section "Black Hole screensaver" SEC_MAIN
  SectionIn RO
  SetRegView 64
  ; The installer is 32-bit: a registry-less all-users default can land in "Program Files (x86)".
  ${If} $MultiUser.InstallMode == "AllUsers"
  ${AndIf} $INSTDIR == "$PROGRAMFILES32\NCZ-OS\BlackHole"
    StrCpy $INSTDIR "$PROGRAMFILES64\NCZ-OS\BlackHole"
  ${EndIf}
  !insertmacro SetScrPath
  Call CloseRunning
  SetOutPath "$INSTDIR"
  File /r "${STAGE}\app\*"
  ${If} $MultiUser.InstallMode == "AllUsers"
    ${DisableX64FSRedirection}
    SetOutPath "$WINDIR\System32"
    File "/oname=NCZ-BlackHole.scr" "${STAGE}\NCZ-BlackHole.scr"
    ${EnableX64FSRedirection}
  ${Else}
    File "${STAGE}\NCZ-BlackHole.scr"
  ${EndIf}
  WriteRegStr ${ROOT} "Software\NCZ-OS\BlackHole" "InstallDir" "$INSTDIR"
  ; Second screen (docs/BLACKHOLE-DATA-SCREEN.md): data panel on the monitors that do not
  ; render the scene. Never overwrites a choice the user already made.
  ReadRegStr $0 ${ROOT} "Software\NCZ-OS\BlackHole" "SecondScreen"
  StrCmp $0 "" 0 +2
  WriteRegStr ${ROOT} "Software\NCZ-OS\BlackHole" "SecondScreen" "data"
  WriteRegStr ${ROOT} "${UNK}" "DisplayName" "NCZ-OS Black Hole Screensaver"
  WriteRegStr ${ROOT} "${UNK}" "DisplayVersion" "${VERSION}"
  WriteRegStr ${ROOT} "${UNK}" "Publisher" "NCZ-OS"
  WriteRegStr ${ROOT} "${UNK}" "URLInfoAbout" "https://www.ncz-os.com"
  WriteRegStr ${ROOT} "${UNK}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  CreateDirectory "$SMPROGRAMS\NCZ-OS"
  ; The settings program is optional in a build; no shortcut to a missing file.
  ${If} ${FileExists} "$INSTDIR\blackhole_settings.exe"
    CreateShortcut "$SMPROGRAMS\NCZ-OS\Black Hole Screensaver Settings.lnk" "$INSTDIR\blackhole_settings.exe"
  ${EndIf}
  CreateShortcut "$SMPROGRAMS\NCZ-OS\Black Hole Screensaver (preview).lnk" "$INSTDIR\blackhole_gles3.exe" "/s"
SectionEnd

Section "Make Black Hole my screensaver" SEC_DEF
  !insertmacro SetScrPath
  ; Keep the first-ever values so uninstall can restore them exactly; an upgrade must not overwrite them.
  ReadRegStr $0 HKCU "${PREV}" "saved"
  ${If} $0 != "1"
    !insertmacro SavePrev "SCRNSAVE.EXE"
    !insertmacro SavePrev "ScreenSaveActive"
    !insertmacro SavePrev "ScreenSaveTimeOut"
    WriteRegStr HKCU "${PREV}" "saved" "1"
  ${EndIf}
  WriteRegStr HKCU "${DESK}" "SCRNSAVE.EXE" "$SCR"
  WriteRegStr HKCU "${DESK}" "ScreenSaveActive" "1"
  ClearErrors
  ReadRegStr $0 HKCU "${DESK}" "ScreenSaveTimeOut"
  ${If} ${Errors}
  ${OrIf} $0 == ""
  ${OrIf} $0 == "0"
    StrCpy $0 "600"
    WriteRegStr HKCU "${DESK}" "ScreenSaveTimeOut" "600"
  ${EndIf}
  IntOp $0 $0 + 0
  ; supported refresh, no logoff needed
  System::Call 'user32::UpdatePerUserSystemParameters(i 1, i 0)'
  System::Call 'user32::SystemParametersInfoW(i 0x11, i 1, p 0, i 3)'
  System::Call 'user32::SystemParametersInfoW(i 0xF, i r0, p 0, i 3)'
  DetailPrint "Black Hole is now the screensaver (timeout $0 s)"
SectionEnd

Section "Prepare graphics (seconds, or up to 5 minutes, once)" SEC_WARM
  ${If} $WarmWait == 1
    DetailPrint "Preparing graphics. The first run compiles shaders and can take up to five minutes. Please wait."
    nsExec::ExecToLog /TIMEOUT=420000 '"$INSTDIR\blackhole_gles3.exe" --warm-cache --windowed'
    Pop $0
    DetailPrint "Graphics preparation finished (exit code $0)"
  ${Else}
    DetailPrint "Preparing graphics in the background (up to five minutes)"
    Exec '"$INSTDIR\blackhole_gles3.exe" --warm-cache --windowed'
  ${EndIf}
SectionEnd

; Silent switches (all optional):
;   /SETDEFAULT=0   do not make Black Hole the screensaver (default: make it)
;   /WARMCACHE=0    skip the shader warm-up
;   /WARMCACHE=1    silent install waits for the warm-up (default silent: starts it in the background)
Function .onInit
  !insertmacro MULTIUSER_INIT
  StrCpy $WarmWait 0
  ${GetParameters} $R0
  ${GetOptions} $R0 "/SETDEFAULT=" $R1
  ${If} $R1 == "0"
    SectionGetFlags ${SEC_DEF} $R2
    IntOp $R2 $R2 & ${SECTION_OFF}
    SectionSetFlags ${SEC_DEF} $R2
  ${EndIf}
  ${GetOptions} $R0 "/WARMCACHE=" $R1
  ${If} $R1 == "0"
    SectionGetFlags ${SEC_WARM} $R2
    IntOp $R2 $R2 & ${SECTION_OFF}
    SectionSetFlags ${SEC_WARM} $R2
  ${ElseIf} $R1 == "1"
    StrCpy $WarmWait 1
  ${EndIf}
  ${IfNot} ${Silent}
    StrCpy $WarmWait 1
  ${EndIf}
FunctionEnd

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${SEC_MAIN} "The screensaver, settings program and shaders."
  !insertmacro MUI_DESCRIPTION_TEXT ${SEC_DEF} "Select Black Hole as the Windows screensaver (keeps your timeout if you have one, otherwise 10 minutes)."
  !insertmacro MUI_DESCRIPTION_TEXT ${SEC_WARM} "Prepare the graphics now, so that the first start shows the best engine at once."
!insertmacro MUI_FUNCTION_DESCRIPTION_END

Function un.onInit
  !insertmacro MULTIUSER_UNINIT
  ; The folder this uninstaller runs from says which mode installed it, even when both a
  ; just-me and an all-users copy exist on the PC.
  StrLen $1 "$PROGRAMFILES64"
  StrCpy $2 "$INSTDIR" $1
  ${If} $2 == "$PROGRAMFILES64"
    Call un.MultiUser.InstallMode.AllUsers
  ${Else}
    StrLen $1 "$PROGRAMFILES32"
    StrCpy $2 "$INSTDIR" $1
    ${If} $2 == "$PROGRAMFILES32"
      Call un.MultiUser.InstallMode.AllUsers
    ${Else}
      Call un.MultiUser.InstallMode.CurrentUser
    ${EndIf}
  ${EndIf}
FunctionEnd

Section "Uninstall"
  SetRegView 64
  !insertmacro SetScrPath
  Call un.CloseRunning
  ; Restore the user's screensaver settings, but only if the saver is still ours.
  ReadRegStr $0 HKCU "${DESK}" "SCRNSAVE.EXE"
  ReadRegStr $3 HKCU "${PREV}" "saved"
  ${If} $3 == "1"
    ${If} $0 == "$SCR"
      !insertmacro RestorePrev "SCRNSAVE.EXE"
      !insertmacro RestorePrev "ScreenSaveActive"
      !insertmacro RestorePrev "ScreenSaveTimeOut"
      System::Call 'user32::UpdatePerUserSystemParameters(i 1, i 0)'
    ${EndIf}
    DeleteRegKey HKCU "${PREV}"
  ${EndIf}
  ${If} $MultiUser.InstallMode == "AllUsers"
    ${DisableX64FSRedirection}
    Delete "$WINDIR\System32\NCZ-BlackHole.scr"
    ${EnableX64FSRedirection}
  ${Else}
    Delete "$INSTDIR\NCZ-BlackHole.scr"
  ${EndIf}
  Delete "$SMPROGRAMS\NCZ-OS\Black Hole Screensaver Settings.lnk"
  Delete "$SMPROGRAMS\NCZ-OS\Black Hole Screensaver (preview).lnk"
  RMDir "$SMPROGRAMS\NCZ-OS"
  ; Remove what the installer put there and nothing else: the directory may be
  ; one the user picked and may hold other files.
  Delete "$INSTDIR\blackhole_gles3.exe"
  Delete "$INSTDIR\blackhole_settings.exe"
  Delete "$INSTDIR\SDL3.dll"
  Delete "$INSTDIR\libEGL.dll"
  Delete "$INSTDIR\libGLESv2.dll"
  Delete "$INSTDIR\d3dcompiler_47.dll"
  Delete "$INSTDIR\blackhole-options.tsv"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir /r "$INSTDIR\shaders"
  RMDir /r "$INSTDIR\presets"
  RMDir "$INSTDIR"
  ; The NCZ-OS folder above the default location goes when it is empty.
  StrCpy $1 $INSTDIR "" -17
  ${If} $1 == "\NCZ-OS\BlackHole"
    RMDir "$INSTDIR\.."
  ${EndIf}
  DeleteRegKey ${ROOT} "Software\NCZ-OS\BlackHole"
  ${If} $MultiUser.InstallMode == "AllUsers"
    ; A per-user install of the same account keeps its own values under this key.
    DeleteRegKey /ifempty HKCU "Software\NCZ-OS\BlackHole"
  ${EndIf}
  DeleteRegKey ${ROOT} "${UNK}"
SectionEnd
