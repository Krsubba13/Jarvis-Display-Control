#ifndef ReleaseVersion
  #error Run BuildRelease.ps1
#endif
#define Title "Jarvis Display Control"
#define Identity "Jarvis.DisplayControl.1D9750E6"
#define MainFile "JarvisDisplayControl.exe"
#define Gateway "LGWebOSGateway.exe"

[Setup]
AppId={#Identity}
AppName={#Title}
AppVersion={#ReleaseVersion}
AppVerName={#Title} {#ReleaseVersion}
VersionInfoVersion={#ReleaseVersion}.0
VersionInfoProductVersion={#ReleaseVersion}.0
VersionInfoProductName={#Title}
VersionInfoDescription=Установка {#Title} {#ReleaseVersion}
DefaultDirName={localappdata}\Programs\Jarvis Display Control
DefaultGroupName={#Title}
DisableProgramGroupPage=yes
DisableDirPage=auto
DisableWelcomePage=no
UsePreviousAppDir=yes
UsePreviousTasks=no
AllowNoIcons=no
PrivilegesRequired=lowest
ArchitecturesAllowed=x64os
ArchitecturesInstallIn64BitMode=x64os
MinVersion=10.0.22000
WizardStyle=modern
SetupIconFile=Jarvis.ico
UninstallDisplayIcon={app}\{#MainFile}
UninstallDisplayName={#Title}
Uninstallable=yes
CreateUninstallRegKey=yes
SetupMutex=Local\Jarvis.Display.Setup
CloseApplications=no
RestartApplications=no
Compression=lzma2/max
SolidCompression=yes
OutputDir=..\dist
OutputBaseFilename=JarvisDisplayControl_Setup
#ifdef EnableSigning
SignTool=JarvisSign
SignedUninstaller=yes
#endif

[Languages]
Name: "ru"; MessagesFile: "compiler:Languages\Russian.isl"

[Tasks]
Name: "desktopicon"; Description: "Создать ярлык на рабочем столе"; Flags: unchecked; Check: not DesktopExists
Name: "startup"; Description: "Запускать {#Title} вместе с Windows"; Flags: unchecked; Check: not StartupExists

[Files]
Source: "..\LICENSE"; DestDir: "{app}"; DestName: "JarvisDisplayControl.LICENSE.txt"; Flags: ignoreversion
; Только два результата релизной сборки. Никаких масок и каталогов профиля.
Source: "work\{#MainFile}"; DestDir: "{app}"; Flags: ignoreversion
Source: "work\{#Gateway}"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{userprograms}\{#Title}"; Filename: "{app}\{#MainFile}"; WorkingDir: "{app}"
Name: "{userdesktop}\{#Title}"; Filename: "{app}\{#MainFile}"; WorkingDir: "{app}"; Tasks: desktopicon

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "{#Title}"; ValueData: """{app}\{#MainFile}"" --background"; Check: WantStartup

[Run]
Filename: "{app}\{#MainFile}"; Description: "Запустить {#Title}"; WorkingDir: "{app}"; Flags: postinstall nowait skipifsilent
Filename: "{app}\{#MainFile}"; Parameters: "--background"; WorkingDir: "{app}"; Flags: nowait; Check: RestartSilent

[Code]
const
  Registration = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{#Identity}_is1';
  RunKey = 'Software\Microsoft\Windows\CurrentVersion\Run';
  AppLock = 'Local\Jarvis.Display.Control';
  ShutdownMessage = $8049;
var
  Previous, ExistingDir, OldStart: String;
  WasRunning, BackedUp, Committed, OldStartPresent, Purge: Boolean;

function Attributes(Path: String): LongWord;
  external 'GetFileAttributesW@kernel32.dll stdcall';

function StartupExists: Boolean;
var Command: String;
begin
  Result := RegQueryStringValue(HKCU, RunKey, '{#Title}', Command) and
    (Pos('\{#MainFile}" --background', Command) > 0);
end;

function DesktopExists: Boolean;
begin
  Result := (Previous <> '') and FileExists(ExpandConstant('{userdesktop}\{#Title}.lnk'));
end;

function WantStartup: Boolean;
begin
  Result := StartupExists or WizardIsTaskSelected('startup');
end;

function RestartSilent: Boolean;
begin
  Result := WizardSilent and WasRunning;
end;

function InitializeSetup: Boolean;
var OldNumber, NewNumber: Int64;
begin
  Result := True;
  RegQueryStringValue(HKCU, Registration, 'DisplayVersion', Previous);
  RegQueryStringValue(HKCU, Registration, 'InstallLocation', ExistingDir);
  OldStartPresent := RegQueryStringValue(HKCU, RunKey, '{#Title}', OldStart);
  if Previous <> '' then begin
    Log('Обнаружена версия ' + Previous);
    if StrToVersion(Previous, OldNumber) and StrToVersion('{#ReleaseVersion}', NewNumber) and
       (ComparePackedVersion(OldNumber, NewNumber) > 0) then begin
      SuppressibleMsgBox('Уже установлена более новая версия ' + Previous + '.', mbError, MB_OK, IDOK);
      Result := False;
    end;
  end;
end;

procedure InitializeWizard;
begin
  if Previous <> '' then
    WizardForm.WelcomeLabel2.Caption := 'Установлена версия ' + Previous + '.' + #13#10 +
      'Обновление до {#ReleaseVersion} сохранит устройства, настройки и сопряжения.';
end;

// Окно приложения обрабатывает запрос завершения в собственном потоке.
// Не завершаем процессы по имени и не подменяем закрытие уничтожением процесса.
function StopApplication: Boolean;
var Window: HWND; I: Integer;
begin
  Result := not CheckForMutexes(AppLock);
  if Result then Exit;
  Window := FindWindowByClassName('JarvisDisplayPanel');
  if Window <> 0 then PostMessage(Window, ShutdownMessage, 0, 0);
  Log('Ожидание штатного завершения Jarvis Display Control');
  // Дожидаемся завершения поиска сети и обмена с монитором.
  for I := 1 to 900 do begin
    if not CheckForMutexes(AppLock) then begin Result := True; Exit; end;
    Sleep(100);
  end;
end;

function Installed(Name: String): String;
begin
  Result := AddBackslash(ExpandConstant('{app}')) + Name;
end;

function Snapshot(Name: String): Boolean;
begin
  Result := not FileExists(Installed(Name)) or
    CopyFile(Installed(Name), ExpandConstant('{tmp}\') + Name + '.prev', False);
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  if (Previous = '') and (FileExists(Installed('{#MainFile}')) or FileExists(Installed('{#Gateway}')) or FileExists(Installed('JarvisDisplayControl.LICENSE.txt'))) then begin
    Result := 'В папке уже есть файлы Jarvis вне установленной версии. Выберите другую папку.';
    Exit;
  end;
  if (Previous <> '') and (ExistingDir <> '') and
     (CompareText(RemoveBackslashUnlessRoot(ExistingDir), ExpandConstant('{app}')) <> 0) then begin
    Result := 'Обновление необходимо установить в папку предыдущей версии.';
    Exit;
  end;
  WasRunning := WasRunning or CheckForMutexes(AppLock);
  if not StopApplication then begin
    Result := 'Закройте Jarvis Display Control через пункт «Завершить приложение» и повторите установку.';
    Exit;
  end;
  if (Previous <> '') and not BackedUp then begin
    BackedUp := Snapshot('{#MainFile}') and Snapshot('{#Gateway}');
    if not BackedUp then Result := 'Не удалось сохранить предыдущую версию. Обновление отменено.';
  end;
end;

procedure CurStepChanged(Step: TSetupStep);
begin
  if Step = ssPostInstall then Committed := True;
end;

procedure Restore(Name: String);
var Source: String;
begin
  Source := ExpandConstant('{tmp}\') + Name + '.prev';
  if not FileExists(Source) then Exit;
  if FileExists(Installed(Name)) then
    if GetSHA256OfFile(Source) = GetSHA256OfFile(Installed(Name)) then Exit;
  if not CopyFile(Source, Installed(Name), False) then
    SuppressibleMsgBox('Не удалось восстановить ' + Name + '. Запустите предыдущий установщик.', mbError, MB_OK, IDOK);
end;

procedure DeinitializeSetup;
var Code: Integer;
begin
  if Committed or not BackedUp then Exit;
  Log('Восстановление файлов предыдущей версии');
  Restore('{#MainFile}');
  Restore('{#Gateway}');
  if OldStartPresent then RegWriteStringValue(HKCU, RunKey, '{#Title}', OldStart);
  if WasRunning and FileExists(Installed('{#MainFile}')) then
    Exec(Installed('{#MainFile}'), '--background', ExpandConstant('{app}'), SW_HIDE, ewNoWait, Code);
end;

function InitializeUninstall: Boolean;
begin
  Result := True;
  Purge := False;
  if not UninstallSilent then
    Purge := MsgBox('Удалить также настройки, назначения клавиш и все ключи сопряжения Jarvis?' + #13#10 +
      'После удаления ключей телевизоры потребуется сопрячь заново.' + #13#10 +
      'Чтобы сохранить данные, выберите «Нет».', mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES;
end;

function IsRealFolder(Path: String): Boolean;
begin
  Result := DirExists(Path) and ((Attributes(Path) and $400) = 0);
end;

function IsUuid(S: String): Boolean;
var I: Integer;
begin
  Result := False;
  if Length(S) <> 36 then Exit;
  for I := 1 to 36 do begin
    if (I=9) or (I=14) or (I=19) or (I=24) then begin
      if S[I] <> '-' then Exit;
    end else if Pos(S[I], '0123456789abcdefABCDEF') = 0 then Exit;
  end;
  Result := True;
end;

function IsIPv4(S: String): Boolean;
var I, N, V: Integer; Part: String;
begin
  Result := False;
  S := S + '.';
  N := 0;
  Part := '';
  for I := 1 to Length(S) do begin
    if S[I] = '.' then begin
      V := StrToIntDef(Part, -1);
      if (Length(Part)>3) or (V<0) or (V>255) then Exit;
      N := N+1;
      Part := '';
    end else if Pos(S[I], '0123456789') > 0 then Part := Part + S[I]
    else Exit;
  end;
  Result := N=4;
end;

// Не удаляем деревья каталогов. Ограничиваемся известными форматами имён,
// пропускаем ссылки и чужие файлы. RemoveDir удаляет только пустую папку.
// При явно выбранной очистке удаляем только профили Google TV со
// штатным именем SHA-256. Ссылки, каталоги и посторонние файлы сохраняем.
procedure ClearGoogle(Path: String);
var F: TFindRec; I: Integer; Valid: Boolean;
begin
  if not IsRealFolder(Path) then Exit;
  if FindFirst(Path + '\*.dpapi', F) then try
    repeat
      Valid := ((F.Attributes and $410) = 0) and (Length(F.Name) = 70) and
        (Copy(F.Name,65,6) = '.dpapi');
      if Valid then
        for I := 1 to 64 do
          if Pos(F.Name[I], '0123456789abcdef') = 0 then Valid := False;
      if Valid then DeleteFile(Path + '\' + F.Name);
    until not FindNext(F);
  finally
    FindClose(F);
  end;
  RemoveDir(Path);
end;

procedure ClearProfile;
var Base, UI, TV, Stem, Ext: String; F: TFindRec;
begin
  Base := ExpandConstant('{localappdata}\Jarvis');
  if not IsRealFolder(Base) then Exit;
  UI := Base + '\DisplayControl';
  TV := Base + '\LGWebOSGateway';
  if IsRealFolder(UI) then begin
    DeleteFile(UI + '\settings.json');
    DeleteFile(UI + '\settings.json.tmp');
    ClearGoogle(UI + '\GoogleTV');
    RemoveDir(UI);
  end;
  if IsRealFolder(TV) then begin
    DeleteFile(TV + '\selected.txt');
    DeleteFile(TV + '\migration.done');
    if FindFirst(TV + '\*', F) then try
      repeat
        if (F.Attributes and $410) = 0 then begin
          Ext := Lowercase(ExtractFileExt(F.Name));
          Stem := ChangeFileExt(F.Name, '');
          if (IsUuid(Stem) and ((Ext='.dpapi') or (Ext='.mac') or (Ext='.readonly') or (Ext='.wss'))) or
             ((Ext='.dpapi') and IsIPv4(Stem)) then DeleteFile(TV + '\' + F.Name);
        end;
      until not FindNext(F);
    finally
      FindClose(F);
    end;
    RemoveDir(TV);
  end;
end;

procedure CurUninstallStepChanged(Step: TUninstallStep);
var Command: String;
begin
  if Step = usUninstall then begin
    if not StopApplication then RaiseException('Завершите приложение через меню в трее и повторите удаление.');
    if RegQueryStringValue(HKCU, RunKey, '{#Title}', Command) and
       (CompareText(Command, '"' + Installed('{#MainFile}') + '" --background') = 0) then
      RegDeleteValue(HKCU, RunKey, '{#Title}');
  end;
  if (Step = usPostUninstall) and Purge then ClearProfile;
end;



