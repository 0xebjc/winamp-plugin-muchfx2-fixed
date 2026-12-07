Name "muchfx"

OutFile "muchfx-09902.exe"

InstallDir $PROGRAMFILES\Winamp

InstallDirRegKey HKLM \
                 "Software\Microsoft\Windows\CurrentVersion\Uninstall\Winamp" \
                 "UninstallString"

DirText "muchfx will be installed to the specified location" "Winamp directory:"

; Base Files
Section "muchfx"
  StrCpy $0 $INSTDIR\plugins
  SetOutPath $0
  File /r "dsp_muchfx.txt"
  File /r "Release\dsp_muchfx.dll"
SectionEnd
