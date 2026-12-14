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

; Two flavors from one script.
;   default : machine-wide, needs admin, .scr in System32 (listed by the Screen Saver Settings dialog)
;   -DPERUSER: no admin, everything under %LOCALAPPDATA%, only HKCU is written
!ifdef PERUSER
  !define ROOT HKCU
  !define SCRPATH "$INSTDIR\NCZ-BlackHole.scr"
  OutFile "${OUTDIR}\NCZ-BlackHole-UserSetup-${VERSION}.exe"
  InstallDir "$LOCALAPPDATA\NCZ-OS\BlackHole"
  RequestExecutionLevel user
!else
  !define ROOT HKLM
  !define SCRPATH "$WINDIR\System32\NCZ-BlackHole.scr"
  OutFile "${OUTDIR}\NCZ-BlackHole-Setup-${VERSION}.exe"
  InstallDir "$PROGRAMFILES64\NCZ-OS\BlackHole"
  InstallDirRegKey HKLM "Software\NCZ-OS\BlackHole" "InstallDir"
  RequestExecutionLevel admin
!endif

Name "NCZ-OS Black Hole Screensaver"
SetCompressor /SOLID lzma

!define DESK "Control Panel\Desktop"
!define PREV "Software\NCZ-OS\BlackHole\Prev"
!define UNK "Software\Microsoft\Windows\CurrentVersion\Uninstall\NCZ-BlackHole"

Var WarmWait

!define MUI_ABORTWARNING
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${STAGE}\LICENSE.txt"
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

Section "Black Hole screensaver" SEC_MAIN
  SectionIn RO
  SetRegView 64
  SetOutPath "$INSTDIR"
  File /r "${STAGE}\app\*"
!ifdef PERUSER
  File "${STAGE}\NCZ-BlackHole.scr"
!else
  ${DisableX64FSRedirection}
  SetOutPath "$WINDIR\System32"
  File "/oname=NCZ-BlackHole.scr" "${STAGE}\NCZ-BlackHole.scr"
  ${EnableX64FSRedirection}
!endif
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
  ; Keep the first-ever values so uninstall can restore them exactly; an upgrade must not overwrite them.
  ReadRegStr $0 HKCU "${PREV}" "saved"
  ${If} $0 != "1"
    !insertmacro SavePrev "SCRNSAVE.EXE"
    !insertmacro SavePrev "ScreenSaveActive"
    !insertmacro SavePrev "ScreenSaveTimeOut"
    WriteRegStr HKCU "${PREV}" "saved" "1"
  ${EndIf}
  WriteRegStr HKCU "${DESK}" "SCRNSAVE.EXE" "${SCRPATH}"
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

Section "Prepare graphics (about 2 to 5 minutes, once)" SEC_WARM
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
  !insertmacro MUI_DESCRIPTION_TEXT ${SEC_WARM} "Compile the graphics shaders now so the first screensaver start is not blank for minutes."
!insertmacro MUI_FUNCTION_DESCRIPTION_END

Section "Uninstall"
  SetRegView 64
  ; Restore the user's screensaver settings, but only if the saver is still ours.
  ReadRegStr $0 HKCU "${DESK}" "SCRNSAVE.EXE"
  ReadRegStr $3 HKCU "${PREV}" "saved"
  ${If} $3 == "1"
    ${If} $0 == "${SCRPATH}"
      !insertmacro RestorePrev "SCRNSAVE.EXE"
      !insertmacro RestorePrev "ScreenSaveActive"
      !insertmacro RestorePrev "ScreenSaveTimeOut"
      System::Call 'user32::UpdatePerUserSystemParameters(i 1, i 0)'
    ${EndIf}
    DeleteRegKey HKCU "${PREV}"
  ${EndIf}
!ifdef PERUSER
  Delete "$INSTDIR\NCZ-BlackHole.scr"
!else
  ${DisableX64FSRedirection}
  Delete "$WINDIR\System32\NCZ-BlackHole.scr"
  ${EnableX64FSRedirection}
!endif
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
!ifndef PERUSER
  ; A per-user install of the same account keeps its own values under this key.
  DeleteRegKey /ifempty HKCU "Software\NCZ-OS\BlackHole"
!endif
  DeleteRegKey ${ROOT} "${UNK}"
SectionEnd
