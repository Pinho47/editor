; SPDX-FileCopyrightText: 2026 Pinho
; SPDX-License-Identifier: GPL-3.0-or-later

#ifndef StageDir
  #error StageDir must point to the validated application staging directory
#endif
#ifndef AppVersion
  #define AppVersion "0.1.0"
#endif
#define AssetsDir AddBackslash(SourcePath) + "assets"
#define FontFile AddBackslash(SourcePath) + "..\ui\qml\fonts\Inter.ttf"

[Setup]
AppId={{2BB5BB88-BCDA-4368-B727-E8542D58ED72}
AppName=Editor
AppVersion={#AppVersion}
AppVerName=Editor {#AppVersion}
AppPublisher=Pinho
AppCopyright=Copyright (C) 2026 Pinho — GPL-3.0-or-later
VersionInfoCompany=Pinho
VersionInfoProductName=Editor
VersionInfoProductVersion={#AppVersion}
VersionInfoDescription=Instalador do Editor (por Pinho)
VersionInfoCopyright=Copyright (C) 2026 Pinho — GPL-3.0-or-later
AppMutex=Local\Editor.Installed.Running
DefaultDirName={localappdata}\Programs\Editor
DefaultGroupName=Editor
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
SourceDir={#StageDir}
OutputDir=..\..
OutputBaseFilename=Editor-{#AppVersion}-x64-local-setup
SetupIconFile={#AssetsDir}\editor.ico
UninstallDisplayName=Editor
UninstallDisplayIcon={app}\editor.exe
Compression=lzma2
SolidCompression=yes
WizardStyle=modern dynamic windows11 hidebevels includetitlebar
WizardSizePercent=110,110
WizardImageFile={#AssetsDir}\wizard-sidebar-light.png
WizardImageFileDynamicDark={#AssetsDir}\wizard-sidebar-dark.png
WizardSmallImageFile={#AssetsDir}\wizard-small-light.png
WizardSmallImageFileDynamicDark={#AssetsDir}\wizard-small-dark.png
WizardImageStretch=yes
DisableWelcomePage=no
DisableProgramGroupPage=yes
ShowLanguageDialog=no
CloseApplications=yes
CloseApplicationsFilter=editor.exe
RestartApplications=no
SetupLogging=yes

[Languages]
Name: "brazilianportuguese"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"

[LangOptions]
DialogFontName=Inter
WelcomeFontName=Inter

[Messages]
WelcomeLabel1=Bem-vindo ao Editor {#AppVersion}
WelcomeLabel2=Desenvolvido por Pinho · Software livre sob licença GPLv3 ou posterior.%n%nEste assistente instalará o Editor no seu computador com suporte a prévia acelerada Direct3D 11 e exportação FFmpeg.

[Tasks]
Name: "desktopicon"; Description: "Criar atalho na área de trabalho"; Flags: unchecked

[Files]
Source: "{#FontFile}"; Flags: dontcopy
Source: "*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\Editor"; Filename: "{app}\editor.exe"; WorkingDir: "{app}"
Name: "{autodesktop}\Editor"; Filename: "{app}\editor.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[INI]
Filename: "{app}\editor-installation.ini"; Section: "Installation"; Key: "AppId"; String: "2BB5BB88-BCDA-4368-B727-E8542D58ED72"

[Run]
Filename: "{app}\editor.exe"; WorkingDir: "{app}"; Description: "Abrir Editor"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
Type: files; Name: "{app}\editor-installation.ini"
Type: dirifempty; Name: "{app}\docs"
Type: dirifempty; Name: "{app}\licenses"
Type: dirifempty; Name: "{app}\source"
Type: dirifempty; Name: "{app}\qml"
Type: dirifempty; Name: "{app}\platforms"
Type: dirifempty; Name: "{app}\imageformats"
Type: dirifempty; Name: "{app}\styles"
Type: dirifempty; Name: "{app}\tls"
Type: dirifempty; Name: "{app}\networkinformation"
Type: dirifempty; Name: "{app}\iconengines"
Type: dirifempty; Name: "{app}\multimedia"
Type: dirifempty; Name: "{app}\generic"
Type: dirifempty; Name: "{app}\network"
Type: dirifempty; Name: "{app}\qmltooling"
Type: dirifempty; Name: "{app}"

[Code]
const
  FR_PRIVATE = $10;

function AddFontResourceEx(FileName: String; Flags: Cardinal; Reserved: Cardinal): Integer;
  external 'AddFontResourceExW@gdi32.dll stdcall';

function InitializeSetup(): Boolean;
begin
  Result := True;
  try
    ExtractTemporaryFile('Inter.ttf');
    AddFontResourceEx(ExpandConstant('{tmp}\Inter.ttf'), FR_PRIVATE, 0);
  except
  end;
end;

function InitializeUninstall(): Boolean;
var
  ResultCode: Integer;
  ElapsedMs: Integer;
begin
  Result := True;
  if not UninstallSilent and CheckForMutexes('Local\Editor.Installed.Running') then
  begin
    if MsgBox('O Editor está em execução no momento.' #13#10#13#10 +
              'Deseja fechá-lo automaticamente para concluir a desinstalação?',
              mbConfirmation, MB_YESNO) <> idYes then
    begin
      Result := False;
      Exit;
    end;

    Exec(ExpandConstant('{sys}\taskkill.exe'), '/IM editor.exe', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
    ElapsedMs := 0;
    while CheckForMutexes('Local\Editor.Installed.Running') and (ElapsedMs < 5000) do
    begin
      Sleep(200);
      ElapsedMs := ElapsedMs + 200;
    end;

    if CheckForMutexes('Local\Editor.Installed.Running') then
    begin
      MsgBox('Não foi possível encerrar o Editor automaticamente (verifique se há alterações não salvas ou caixas de diálogo abertas).' #13#10#13#10 +
             'Salve seu trabalho, feche o Editor e execute a desinstalação novamente.',
             mbError, MB_OK);
      Result := False;
    end;
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  CacheDir: string;
begin
  if CurUninstallStep = usPostUninstall then
  begin
    CacheDir := ExpandConstant('{localappdata}\Editor\Editor\cache\derived-v1');
    if not DirExists(CacheDir) then
      CacheDir := ExpandConstant('{localappdata}\Editor\derived-v1');
    if not UninstallSilent and DirExists(CacheDir) then
    begin
      if MsgBox('Deseja também remover o cache temporário de prévias e miniaturas?' #13#10#13#10 +
                'Pasta: ' + CacheDir + #13#10 +
                'Seus projetos (.editorproj) e configurações não serão apagados.',
                mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = idYes then
      begin
        DelTree(CacheDir, True, True, True);
      end;
    end;
  end;
end;
