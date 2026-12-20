#ifndef MyAppVersion
  #define MyAppVersion "0.1.0"
#endif
#ifndef Vst3SourceDir
  #define Vst3SourceDir "..\build\SD-Voice_artefacts\Release\VST3\SD-Voice.vst3"
#endif
#ifndef OutputDirPath
  #define OutputDirPath "..\dist"
#endif
#ifndef OutputFileBase
  #define OutputFileBase "SD-Voice-" + MyAppVersion + "-win64-setup"
#endif

#define MyAppName "SD-Voice"
#define MyAppPublisher "SD-Audio"
#define MyAppURL "https://github.com/SagyouDarui900/SD-Voice"

[Setup]
AppId=SD-Audio-{#MyAppName}
AppName={#MyAppName} (VST3)
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppURL}/issues
DefaultDirName={commoncf64}\VST3\SD-Audio
DisableProgramGroupPage=yes
LicenseFile=..\LICENSE
OutputDir={#OutputDirPath}
OutputBaseFilename={#OutputFileBase}
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
UninstallFilesDir={commonappdata}\SD-Audio\Uninstall\{#MyAppName}
UninstallDisplayName={#MyAppName} VST3 ({#MyAppPublisher})

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "japanese"; MessagesFile: "compiler:Languages\Japanese.isl"

[InstallDelete]
; Remove legacy manual installation directly under Common Files\VST3
Type: filesandordirs; Name: "{commoncf64}\VST3\{#MyAppName}.vst3"
; Clean previous bundle inside SD-Audio before copying the new version
Type: filesandordirs; Name: "{app}\{#MyAppName}.vst3"

[Files]
Source: "{#Vst3SourceDir}\*"; DestDir: "{app}\{#MyAppName}.vst3"; Excludes: "*.pdb,*.ilk,*.exp,*.lib"; Flags: ignoreversion recursesubdirs createallsubdirs
