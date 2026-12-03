; The Windows installer, built with Inno Setup 6.3 or later by
; build-installer.ps1, which passes where the build put each part:
;
;   AppVersion     e.g. 0.2.1
;   Vst3Dir        the Ducker.vst3 bundle
;   AaxDir         the Ducker.aaxplugin bundle
;   StandaloneExe  the standalone app's Ducker.exe
;   OutputDir      where the installer goes
;   OutputName     its file name, without .exe
;
; The VST3 and AAX go where hosts look for them (the VST3 and Avid plug-in
; folders under Common Files), the app under Program Files. Any of them can be
; left out, and the uninstaller (Settings > Apps, or Uninstall Ducker in the
; Start menu) removes whichever were installed.

#ifndef AppVersion
  #error AppVersion is not defined: build with build-installer.ps1
#endif

#define AppName "Ducker"
#define Publisher "ZandersAudio"

[Setup]
; Never change: Windows knows an installed Ducker by it, so a newer installer
; upgrades it in place.
AppId={{7D8361D6-55E1-4BA7-836F-E32CF82592E4}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher={#Publisher}
VersionInfoVersion={#AppVersion}
DefaultDirName={autopf}\{#Publisher}\{#AppName}
DefaultGroupName={#AppName}
; The plug-in has a fixed place, so there's nowhere to choose.
DisableDirPage=yes
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; Common Files and Program Files need an administrator.
PrivilegesRequired=admin
OutputDir={#OutputDir}
OutputBaseFilename={#OutputName}
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
UninstallDisplayName={#AppName}

[Types]
Name: "full"; Description: "Everything"
Name: "custom"; Description: "Choose what to install"; Flags: iscustom

[Components]
Name: "vst3"; Description: "VST3 plug-in"; Types: full custom
Name: "aax"; Description: "AAX plug-in (Pro Tools)"; Types: full custom
Name: "standalone"; Description: "Standalone app"; Types: full custom

[Files]
Source: "{#Vst3Dir}\*"; DestDir: "{commoncf64}\VST3\{#AppName}.vst3"; Components: vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#AaxDir}\*"; DestDir: "{commoncf64}\Avid\Audio\Plug-Ins\{#AppName}.aaxplugin"; Components: aax; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#StandaloneExe}"; DestDir: "{app}"; Components: standalone; Flags: ignoreversion

[Icons]
; A Start menu folder with the app and the uninstaller, so Ducker can be
; removed from there as well as from Settings > Apps.
Name: "{group}\{#AppName}"; Filename: "{app}\{#AppName}.exe"; Components: standalone
Name: "{group}\Uninstall {#AppName}"; Filename: "{uninstallexe}"

[Messages]
FinishedLabel=Setup has installed [name] on your computer. Restart your DAW, or rescan its plug-ins, to find the new plug-ins.
