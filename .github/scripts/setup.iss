[Setup]
AppId=QuantPriceLive
AppName=Quant Price Live
AppVersion={#AppVersion}
AppPublisher=Quant Price Live
AppPublisherURL=https://github.com/Archibald02/Vega-C-Novikov
DefaultDirName={localappdata}\Programs\QuantPriceLive
DefaultGroupName=Quant Price Live
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\..\release-output
OutputBaseFilename=QuantPriceLive-{#AppVersion}-Setup-x64
UninstallDisplayIcon={app}\quant_price_live.exe
DisableProgramGroupPage=yes
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
SetupLogging=no

[Languages]
Name: "russian"; MessagesFile: "compiler:Languages\Russian.isl"

[Files]
Source: "..\..\dist\*"; DestDir: "{app}"; Flags: recursesubdirs createallsubdirs ignoreversion

[Icons]
Name: "{group}\Quant Price Live"; Filename: "{app}\quant_price_live.exe"; WorkingDir: "{app}"
Name: "{group}\{cm:UninstallProgram,Quant Price Live}"; Filename: "{uninstallexe}"

[Run]
Filename: "{app}\quant_price_live.exe"; Description: "{cm:LaunchProgram,Quant Price Live}"; Flags: nowait postinstall skipifsilent
