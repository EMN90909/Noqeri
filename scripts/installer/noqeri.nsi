Unicode true
!include "MUI2.nsh"
!include "nsDialogs.nsh"
!include "LogicLib.nsh"
!include "FileFunc.nsh"
!include "StrFunc.nsh"
${StrStr}

!ifndef SDK_VERSION
 !error "SDK_VERSION required"
!endif
!ifndef SDK_STAGE
 !error "SDK_STAGE required"
!endif
!ifndef SDK_OUTPUT
 !error "SDK_OUTPUT required"
!endif
!ifndef SDK_ART
 !error "SDK_ART required"
!endif
!ifndef SDK_CLEANUP
 !error "SDK_CLEANUP required"
!endif
!ifndef SDK_TARGET
 !error "SDK_TARGET required"
!endif

Name "Noqeri SDK"
OutFile "${SDK_OUTPUT}"
InstallDir "$LOCALAPPDATA\Noethric\Noqeri SDK"
RequestExecutionLevel user
SetCompressor /SOLID lzma
SetCompressorDictSize 16
ShowInstDetails show
ShowUninstDetails show
BrandingText "NOQERI  /  NOETHRIC"
Icon "${SDK_ART}\noqeri.ico"
UninstallIcon "${SDK_ART}\noqeri.ico"
VIProductVersion "${SDK_VERSION}"
VIAddVersionKey /LANG=1033 "CompanyName" "Noethric"
VIAddVersionKey /LANG=1033 "ProductName" "Noqeri SDK"
VIAddVersionKey /LANG=1033 "FileDescription" "Noqeri SDK Installer"
VIAddVersionKey /LANG=1033 "FileVersion" "${SDK_VERSION}"
VIAddVersionKey /LANG=1033 "ProductVersion" "${SDK_VERSION}"
VIAddVersionKey /LANG=1033 "LegalCopyright" "Noethric contributors"

!define MUI_HEADERIMAGE
!define MUI_HEADERIMAGE_RIGHT
!define MUI_HEADERIMAGE_BITMAP "${SDK_ART}\installer-header.bmp"
!define MUI_ABORTWARNING
!define MUI_ICON "${SDK_ART}\noqeri.ico"
!define MUI_UNICON "${SDK_ART}\noqeri.ico"
!define MUI_TEXT_INSTALLING_TITLE "Installing your SDK"
!define MUI_TEXT_INSTALLING_SUBTITLE "Copying the verified toolchain to your chosen folder."

Var Dialog
Var Heading
Var FolderEdit
Var ShortcutCheck
Var MakeShortcut
Var State
Var ErrorText

Page custom WelcomePage
Page custom OptionsPage OptionsLeave
!insertmacro MUI_PAGE_INSTFILES
Page custom FinishPage
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Function .onInit
 SetShellVarContext current
 StrCpy $MakeShortcut ${BST_CHECKED}
 ReadRegStr $0 HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Noethric.NoqeriSDK" "InstallLocation"
 ${If} $0 != ""
   MessageBox MB_OK|MB_ICONEXCLAMATION "Noqeri SDK is already registered. Uninstall it from Windows Settings before installing this version." /SD IDOK
   SetErrorLevel 1
   Abort
 ${EndIf}
FunctionEnd

Function WelcomePage
 !insertmacro MUI_HEADER_TEXT "Welcome to Noqeri" "A native development toolchain by Noethric."
 nsDialogs::Create 1018
 Pop $Dialog
 ${If} $Dialog == error
   Abort
 ${EndIf}
 ${NSD_CreateLabel} 0 3u 100% 14u "NOQERI  /  SDK ${SDK_VERSION}"
 Pop $0
 SetCtlColors $0 141414 FFD600
 ${NSD_CreateLabel} 0 26u 100% 25u "Build something native."
 Pop $Heading
 CreateFont $1 "Segoe UI" 19 700
 SendMessage $Heading ${WM_SETFONT} $1 1
 SetCtlColors $Heading 141414 FFFFFF
 ${NSD_CreateLabel} 0 57u 100% 24u "Compiler, NQRI runtime, standard library, package manager and web build tools. One offline installer."
 Pop $0
 ${NSD_CreateLabel} 0 88u 100% 12u "01  /  Choose your installation folder"
 Pop $0
 ${NSD_CreateLabel} 0 104u 100% 12u "02  /  Install the complete native SDK"
 Pop $0
 ${NSD_CreateLabel} 0 120u 100% 12u "03  /  Open your Noqeri terminal"
 Pop $0
 ${NSD_CreateLabel} 0 145u 100% 18u "Publisher: Noethric     |     Target: ${SDK_TARGET}"
 Pop $0
 nsDialogs::Show
FunctionEnd

Function OptionsPage
 !insertmacro MUI_HEADER_TEXT "Make it yours" "Install for your Windows account. Administrator access is not required."
 nsDialogs::Create 1018
 Pop $Dialog
 ${If} $Dialog == error
   Abort
 ${EndIf}
 ${NSD_CreateLabel} 0 2u 100% 14u "INSTALLATION LOCATION"
 Pop $0
 SetCtlColors $0 141414 FFD600
 ${NSD_CreateLabel} 0 23u 100% 13u "Choose an empty folder for the SDK."
 Pop $0
 ${NSD_CreateDirRequest} 0 39u 77% 14u "$INSTDIR"
 Pop $FolderEdit
 ${NSD_CreateBrowseButton} 80% 39u 20% 14u "Browse..."
 Pop $0
 ${NSD_OnClick} $0 BrowseFolder
 ${NSD_CreateCheckbox} 0 65u 100% 14u "Add Noqeri SDK Terminal to my Start menu"
 Pop $ShortcutCheck
 ${NSD_SetState} $ShortcutCheck $MakeShortcut
 ${NSD_CreateLabel} 0 85u 100% 27u "The terminal sets PATH only for its own session. Your existing system and user PATH remain unchanged."
 Pop $0
 ${NSD_CreateLabel} 0 119u 100% 25u "Licensed under MIT OR Apache-2.0. License files are included in the installed SDK."
 Pop $0
 ${NSD_CreateLabel} 0 148u 100% 14u "No additional downloads. No background service."
 Pop $0
 nsDialogs::Show
FunctionEnd

Function BrowseFolder
 Pop $0
 ${NSD_GetText} $FolderEdit $0
 nsDialogs::SelectFolderDialog "Choose an empty Noqeri SDK folder" "$0"
 Pop $1
 ${If} $1 != error
   ${NSD_SetText} $FolderEdit $1
 ${EndIf}
FunctionEnd

Function ValidateFolder
 StrCpy $ErrorText ""
 ${If} $INSTDIR == ""
   StrCpy $ErrorText "Choose an installation folder."
   Return
 ${EndIf}
 GetFullPathName $INSTDIR "$INSTDIR"
 ${GetRoot} "$INSTDIR" $0
 ${If} $0 == ""
 ${OrIf} $INSTDIR == $0
 ${OrIf} $INSTDIR == "$0\"
   StrCpy $ErrorText "Choose a folder, not a drive root."
   Return
 ${EndIf}
 ; Reject network paths and device namespaces.
 StrCpy $1 $INSTDIR 2
 ${If} $1 == "\\"
   StrCpy $ErrorText "Choose a local installation folder."
   Return
 ${EndIf}
 ${StrStr} $1 "$INSTDIR" "%"
 ${If} $1 != ""
   StrCpy $ErrorText "Choose a folder without a percent sign."
   Return
 ${EndIf}
 ; Reject reparse points in the installation path (including existing parents).
 StrCpy $2 $INSTDIR
 ${DoWhile} $2 != ""
   System::Call 'kernel32::GetFileAttributesW(w r2)i.r3'
   ${If} $3 != -1
     IntOp $3 $3 & 0x400
     ${If} $3 != 0
       StrCpy $ErrorText "Choose a folder without a symbolic link or junction."
       Return
     ${EndIf}
   ${EndIf}
   ${GetParent} "$2" $3
   ${If} $3 == $2
     ${ExitDo}
   ${EndIf}
   StrCpy $2 $3
 ${Loop}
 ; Never merge into a directory that may contain unrelated user data.
 FindFirst $0 $1 "$INSTDIR\*"
 ${If} $0 != ""
   ${DoWhile} $1 != ""
     ${If} $1 != "."
     ${AndIf} $1 != ".."
       StrCpy $ErrorText "This folder is not empty. Choose another folder."
       ${ExitDo}
     ${EndIf}
     FindNext $0 $1
   ${Loop}
   FindClose $0
 ${EndIf}
FunctionEnd

Function OptionsLeave
 ${NSD_GetText} $FolderEdit $INSTDIR
 ${NSD_GetState} $ShortcutCheck $MakeShortcut
 Call ValidateFolder
 ${If} $ErrorText != ""
   MessageBox MB_OK|MB_ICONEXCLAMATION "$ErrorText"
   Abort
 ${EndIf}
FunctionEnd

Section "Complete Noqeri SDK" SDK
 Call ValidateFolder
 ${If} $ErrorText != ""
   MessageBox MB_OK|MB_ICONSTOP "$ErrorText" /SD IDOK
   SetErrorLevel 1
   Abort
 ${EndIf}
 SetOutPath "$INSTDIR"
 ClearErrors
 File /r "${SDK_STAGE}\*"
 IfErrors failed
 IfFileExists "$INSTDIR\bin\noqeri.exe" 0 failed
 IfFileExists "$INSTDIR\share\noqeri\publisher.json" 0 failed
 WriteUninstaller "$INSTDIR\Uninstall.exe"
 IfErrors failed
 WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Noethric.NoqeriSDK" "DisplayName" "Noqeri SDK"
 WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Noethric.NoqeriSDK" "Publisher" "Noethric"
 WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Noethric.NoqeriSDK" "DisplayVersion" "${SDK_VERSION}"
 WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Noethric.NoqeriSDK" "InstallLocation" "$INSTDIR"
 WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Noethric.NoqeriSDK" "DisplayIcon" "$INSTDIR\bin\noqeri.exe,0"
 WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Noethric.NoqeriSDK" "UninstallString" '$"$INSTDIR\Uninstall.exe$"'
 WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Noethric.NoqeriSDK" "QuietUninstallString" '$"$INSTDIR\Uninstall.exe$" /S'
 WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Noethric.NoqeriSDK" "NoModify" 1
 WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Noethric.NoqeriSDK" "NoRepair" 1
 IfErrors failed
 ${If} $MakeShortcut == ${BST_CHECKED}
   CreateDirectory "$SMPROGRAMS\Noethric"
   CreateShortCut "$SMPROGRAMS\Noethric\Noqeri SDK Terminal.lnk" "$SYSDIR\cmd.exe" '/K $""$INSTDIR\share\noqeri\noqeri-shell.cmd"$"' "$INSTDIR\bin\noqeri.exe"
 ${EndIf}
 Goto done
 failed:
   SetErrorLevel 1
   MessageBox MB_OK|MB_ICONSTOP "Installation failed. Review the installation details. Partial files may remain in $INSTDIR." /SD IDOK
   Abort
 done:
SectionEnd

Function FinishPage
 !insertmacro MUI_HEADER_TEXT "Ready to create" "Noqeri SDK is installed on your device."
 nsDialogs::Create 1018
 Pop $Dialog
 ${If} $Dialog == error
   Abort
 ${EndIf}
 ${NSD_CreateLabel} 0 3u 100% 14u "INSTALLATION COMPLETE"
 Pop $0
 SetCtlColors $0 141414 FFD600
 ${NSD_CreateLabel} 0 25u 100% 26u "Your toolchain is ready."
 Pop $Heading
 CreateFont $1 "Segoe UI" 18 700
 SendMessage $Heading ${WM_SETFONT} $1 1
 ${NSD_CreateLabel} 0 58u 100% 23u "Open the SDK terminal to run noqeri --version or start your first project."
 Pop $0
 ${NSD_CreateButton} 0 87u 60% 18u "Open Noqeri terminal"
 Pop $0
 ${NSD_OnClick} $0 OpenTerminal
 ${NSD_CreateLabel} 0 115u 100% 25u "Installed to:$\r$\n$INSTDIR"
 Pop $0
 nsDialogs::Show
FunctionEnd

Function OpenTerminal
 Pop $0
 ExecShell "open" "$SYSDIR\cmd.exe" '/K $""$INSTDIR\share\noqeri\noqeri-shell.cmd"$"'
FunctionEnd

Function un.onInit
 SetShellVarContext current
 ReadRegStr $0 HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Noethric.NoqeriSDK" "InstallLocation"
 ${If} $0 != $INSTDIR
 ${OrIf} $0 == ""
   MessageBox MB_OK|MB_ICONSTOP "The registered SDK installation does not match this uninstaller." /SD IDOK
   SetErrorLevel 1
   Abort
 ${EndIf}
FunctionEnd

Section "Uninstall"
 ; Remove only exact packaged paths, never recursively delete a user folder.
 !include "${SDK_CLEANUP}"
 Delete "$SMPROGRAMS\Noethric\Noqeri SDK Terminal.lnk"
 RMDir "$SMPROGRAMS\Noethric"
 Delete "$INSTDIR\Uninstall.exe"
 RMDir "$INSTDIR"
 DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Noethric.NoqeriSDK"
SectionEnd
