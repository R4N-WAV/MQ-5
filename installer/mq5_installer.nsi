; R4N MQ-5 Windows x64 installer (NSIS 3). Built by tools/build_installer.sh.
; Installs the VST3 bundle into the standard system VST3 folder:
;   C:\Program Files\Common Files\VST3\MQ-5.vst3
; Any existing MQ-5.vst3 is kept as a rollback copy in <install dir>\rollback\MQ-5.vst3, OUTSIDE the VST3
; folder: hosts (FL Studio) scan the VST3 folder recursively and would otherwise load the old binary too.
Unicode true
!include "MUI2.nsh"
!include "x64.nsh"
!include "LogicLib.nsh"
!include "FileFunc.nsh"

!ifndef VERSION
  !error "define VERSION=<full version from the VERSION file, e.g. 0.2.0-beta.1>"
!endif
!ifndef VERSION_NUM
  !error "define VERSION_NUM=<numeric part, e.g. 0.2.0> (Windows file versions are numbers only)"
!endif
!ifndef STAGE
  !error "define STAGE=<staging dir containing MQ-5.vst3, LICENSES, RELEASE_NOTES.md>"
!endif
!ifndef OUTFILE
  !define OUTFILE "MQ-5-${VERSION}-win-x64-setup.exe"
!endif
!define PRODUCT "MQ-5"
!define VENDOR "R4N"
!define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\R4N MQ-5"

Name "${VENDOR} ${PRODUCT} ${VERSION}"
OutFile "${OUTFILE}"
InstallDir "$PROGRAMFILES64\${VENDOR}\${PRODUCT}"
RequestExecutionLevel admin
SetCompressor /SOLID lzma
ShowInstDetails show
ShowUninstDetails show
BrandingText "${VENDOR} ${PRODUCT} ${VERSION}"

VIProductVersion "${VERSION_NUM}.0"
VIAddVersionKey "ProductName" "${PRODUCT}"
VIAddVersionKey "CompanyName" "${VENDOR}"
VIAddVersionKey "FileDescription" "${PRODUCT} ${VERSION} VST3 installer"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "${VENDOR}"

!define MUI_ICON "${STAGE}\mq5.ico"
!define MUI_UNICON "${STAGE}\mq5.ico"
!define MUI_ABORTWARNING
!define MUI_WELCOMEPAGE_TITLE "${VENDOR} ${PRODUCT} ${VERSION}"
!define MUI_WELCOMEPAGE_TEXT "This installs the ${PRODUCT} VST3 effect (64-bit) to$\r$\n$\r$\nC:\Program Files\Common Files\VST3\MQ-5.vst3$\r$\n$\r$\nClose your DAW before continuing. After installing, rescan plug-ins in your host (FL Studio: Options > Manage plugins > Find more plugins)."
!define MUI_FINISHPAGE_TITLE "${PRODUCT} is installed"
!define MUI_FINISHPAGE_TEXT "Rescan plug-ins in your host to find ${VENDOR} ${PRODUCT} ${VERSION}.$\r$\n$\r$\nTo remove it, use Windows Settings > Apps > ${VENDOR} ${PRODUCT}."
!define MUI_FINISHPAGE_SHOWREADME "$INSTDIR\RELEASE_NOTES.md"
!define MUI_FINISHPAGE_SHOWREADME_TEXT "Show release notes"
!define MUI_FINISHPAGE_SHOWREADME_NOTCHECKED

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${STAGE}\NOTICES.txt"
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Var VST3DIR

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "${PRODUCT} requires 64-bit Windows."
    Abort
  ${EndIf}
  SetRegView 64
  StrCpy $VST3DIR "$COMMONFILES64\VST3"
FunctionEnd

Function un.onInit
  SetRegView 64
  StrCpy $VST3DIR "$COMMONFILES64\VST3"
FunctionEnd

Section "MQ-5 VST3" SecMain
  SectionIn RO
  CreateDirectory "$VST3DIR"
  ; keep any existing installation as a rollback copy, outside every folder a host scans
  CreateDirectory "$INSTDIR\rollback"
  ${If} ${FileExists} "$VST3DIR\MQ-5.vst3\*.*"
    RMDir /r "$INSTDIR\rollback\MQ-5.vst3"
    Rename "$VST3DIR\MQ-5.vst3" "$INSTDIR\rollback\MQ-5.vst3"
    ${If} ${FileExists} "$VST3DIR\MQ-5.vst3\*.*"
      ; rename across volumes can fail: copy instead, then remove the original
      CopyFiles /SILENT "$VST3DIR\MQ-5.vst3" "$INSTDIR\rollback"
      RMDir /r "$VST3DIR\MQ-5.vst3"
    ${EndIf}
    DetailPrint "Previous MQ-5.vst3 kept in $INSTDIR\rollback"
  ${EndIf}
  ; v0.1.0 left its rollback copy inside the VST3 folder, where hosts load it as a duplicate MQ-5
  ${If} ${FileExists} "$VST3DIR\MQ-5.vst3.previous\*.*"
    RMDir /r "$VST3DIR\MQ-5.vst3.previous"
    DetailPrint "Removed stale MQ-5.vst3.previous from the VST3 folder"
  ${EndIf}
  SetOutPath "$VST3DIR\MQ-5.vst3\Contents\x86_64-win"
  File "${STAGE}\MQ-5.vst3\Contents\x86_64-win\MQ-5.vst3"
  SetOutPath "$VST3DIR\MQ-5.vst3\Contents\Resources"
  File "${STAGE}\MQ-5.vst3\Contents\Resources\moduleinfo.json"

  SetOutPath "$INSTDIR"
  File "${STAGE}\RELEASE_NOTES.md"
  File "${STAGE}\NOTICES.txt"
  File "${STAGE}\SHA256SUMS.txt"
  File "${STAGE}\mq5.ico"
  SetOutPath "$INSTDIR\LICENSES"
  File "${STAGE}\LICENSES\*.*"

  WriteUninstaller "$INSTDIR\Uninstall.exe"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayName" "${VENDOR} ${PRODUCT}"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKLM "${UNINST_KEY}" "Publisher" "${VENDOR}"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayIcon" "$INSTDIR\mq5.ico"
  WriteRegStr HKLM "${UNINST_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${UNINST_KEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr HKLM "${UNINST_KEY}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
  WriteRegStr HKLM "${UNINST_KEY}" "VST3Path" "$VST3DIR\MQ-5.vst3"
  WriteRegDWORD HKLM "${UNINST_KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINST_KEY}" "NoRepair" 1
  ${GetSize} "$VST3DIR\MQ-5.vst3" "/S=0K" $0 $1 $2
  IntFmt $0 "0x%08X" $0
  WriteRegDWORD HKLM "${UNINST_KEY}" "EstimatedSize" "$0"
SectionEnd

Section "Uninstall"
  RMDir /r "$VST3DIR\MQ-5.vst3"
  ${If} ${FileExists} "$INSTDIR\rollback\MQ-5.vst3\*.*"
    MessageBox MB_YESNO|MB_ICONQUESTION "Restore the previous MQ-5 version that was kept when this one was installed?" /SD IDNO IDNO skipRestore
      Rename "$INSTDIR\rollback\MQ-5.vst3" "$VST3DIR\MQ-5.vst3"
    skipRestore:
  ${EndIf}
  RMDir /r "$INSTDIR\rollback"
  Delete "$INSTDIR\LICENSES\*.*"
  RMDir "$INSTDIR\LICENSES"
  Delete "$INSTDIR\RELEASE_NOTES.md"
  Delete "$INSTDIR\NOTICES.txt"
  Delete "$INSTDIR\SHA256SUMS.txt"
  Delete "$INSTDIR\mq5.ico"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
  RMDir "$PROGRAMFILES64\${VENDOR}"
  DeleteRegKey HKLM "${UNINST_KEY}"
SectionEnd
