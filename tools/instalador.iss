; Instalador para Windows (Inno Setup 6). Instala para el usuario actual, sin administrador.
; Antes: compilar y ejecutar tools/empaquetar_windows.sh (deja build/dist).
; Después:  ISCC.exe tools\instalador.iss   ->  build\instalador\chasqui-<versión>-windows-x64.exe

#ifndef Version
  #define Version "0.1.0"
#endif

[Setup]
AppId={{4C9F1A7E-2B6D-4F83-A5E1-8D3C07B9E216}
AppName=Chasqui
AppVersion={#Version}
AppPublisher=aaabriceno
AppPublisherURL=https://github.com/aaabriceno/Chasqui-Informes
; Menor privilegio: nunca pide elevación; {autopf} es la carpeta de programas del usuario.
PrivilegesRequired=lowest
DefaultDirName={autopf}\Chasqui
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
LicenseFile=..\LICENSE
UninstallDisplayIcon={app}\chasqui-gui.exe
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
OutputDir=..\build\instalador
OutputBaseFilename=chasqui-{#Version}-windows-x64

[Languages]
Name: "es"; MessagesFile: "compiler:Languages\Spanish.isl"

[Tasks]
Name: "escritorio"; Description: "{cm:CreateDesktopIcon}"; Flags: unchecked

[Files]
Source: "..\build\dist\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs
Source: "..\examples\*.cpp"; DestDir: "{app}\ejemplos"; Flags: ignoreversion
Source: "..\examples\*.json"; DestDir: "{app}\ejemplos"; Excludes: "*.informe_gui.json"; Flags: ignoreversion
Source: "..\examples\plantillas\*.json"; DestDir: "{app}\ejemplos\plantillas"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\Chasqui"; Filename: "{app}\chasqui-gui.exe"
Name: "{autodesktop}\Chasqui"; Filename: "{app}\chasqui-gui.exe"; Tasks: escritorio

[Run]
Filename: "{app}\chasqui-gui.exe"; Description: "{cm:LaunchProgram,Chasqui}"; Flags: nowait postinstall skipifsilent
