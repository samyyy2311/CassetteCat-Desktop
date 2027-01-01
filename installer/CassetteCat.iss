#ifndef AppVersion
#define AppVersion "1.3.1"
#endif

[Setup]
AppId={{A6DD1A4C-0C85-4BBA-B7B0-57D0A1AEAA2C}
AppName=CassetteCat
AppVersion={#AppVersion}
AppPublisher=CaffeineLabs
AppPublisherURL=https://cassettecat.caffeinelabs.in/
AppSupportURL=https://github.com/samyyy2311/CassetteCat-Desktop/issues
AppUpdatesURL=https://github.com/samyyy2311/CassetteCat-Desktop/releases/latest
AppCopyright=Copyright (c) CaffeineLabs
AppComments=A music player for the files you own, with synced lyrics, a Listening Record, scrobbling and a remote in the CassetteCat Android app.
DefaultDirName={localappdata}\Programs\CassetteCat
DefaultGroupName=CassetteCat
SetupIconFile=..\assets\cassettecat_icon.ico
UninstallDisplayIcon={app}\bin\CassetteCat.exe
UninstallDisplayName=CassetteCat
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=lowest
OutputDir=..\dist
OutputBaseFilename=CassetteCat-{#AppVersion}-windows-x64-setup
Compression=lzma2/ultra64
SolidCompression=yes

; Modern Wizard UI and High-DPI Scaling
WizardStyle=modern
WizardResizable=no
WizardSizePercent=110
WizardImageFile=wizard_large.bmp,wizard_large_200.bmp
WizardSmallImageFile=wizard_small.bmp,wizard_small_200.bmp
DisableProgramGroupPage=yes
DisableReadyPage=yes
DisableDirPage=auto
ChangesAssociations=yes

; Running App and Mutex Lifecycle
AppMutex=CassetteCat.AudioEngine.Desktop.InstanceMutex
CloseApplications=yes
CloseApplicationsFilter=CassetteCat.exe
RestartApplications=no

; Executable Metadata and Version Information
VersionInfoTextVersion={#AppVersion}
VersionInfoCompany=CaffeineLabs
VersionInfoDescription=CassetteCat Windows Setup
VersionInfoCopyright=Copyright (c) CaffeineLabs
VersionInfoProductName=CassetteCat
VersionInfoProductTextVersion={#AppVersion}

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; Flags: unchecked
Name: "associateAudio"; Description: "Add CassetteCat to Open with for supported audio files (.mp3, .flac, .m4a, etc.)"; Flags: unchecked
Name: "startAtSignIn"; Description: "Start CassetteCat when you sign in to Windows"; Flags: unchecked

[Files]
Source: "..\dist\CassetteCat\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
; Windows shows the app's notifications, and passes on clicks on them, only with these two on the shortcut. They match
; kAppUserModelId in src/main.cpp and toastActivatorId() in src/tray_controller.cpp.
Name: "{autoprograms}\CassetteCat"; Filename: "{app}\bin\CassetteCat.exe"; AppUserModelID: "CassetteCat.AudioEngine.Desktop.App"; AppUserModelToastActivatorCLSID: "b9fcef0f-e504-414f-9e33-9d9fed843c9e"
Name: "{autodesktop}\CassetteCat"; Filename: "{app}\bin\CassetteCat.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\bin\CassetteCat.exe"; Description: "{cm:LaunchProgram,CassetteCat}"; Flags: nowait postinstall skipifsilent
; CassetteCat passes /RELAUNCH=1 when it restarts to update itself.
Filename: "{app}\bin\CassetteCat.exe"; Flags: nowait skipifnotsilent; Check: OpensAfterUpdate

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "CassetteCat"; ValueData: """{app}\bin\CassetteCat.exe"""; Flags: uninsdeletevalue; Tasks: startAtSignIn
Root: HKCU; Subkey: "Software\Classes\CassetteCat.Audio"; ValueType: string; ValueName: ""; ValueData: "CassetteCat Audio File"; Flags: uninsdeletekey; Tasks: associateAudio
Root: HKCU; Subkey: "Software\Classes\CassetteCat.Audio\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\bin\CassetteCat.exe,0"; Tasks: associateAudio
Root: HKCU; Subkey: "Software\Classes\CassetteCat.Audio\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\bin\CassetteCat.exe"" ""%1"""; Tasks: associateAudio
Root: HKCU; Subkey: "Software\Classes\.aac\OpenWithProgids"; ValueType: none; ValueName: "CassetteCat.Audio"; Flags: uninsdeletevalue; Tasks: associateAudio
Root: HKCU; Subkey: "Software\Classes\.aiff\OpenWithProgids"; ValueType: none; ValueName: "CassetteCat.Audio"; Flags: uninsdeletevalue; Tasks: associateAudio
Root: HKCU; Subkey: "Software\Classes\.alac\OpenWithProgids"; ValueType: none; ValueName: "CassetteCat.Audio"; Flags: uninsdeletevalue; Tasks: associateAudio
Root: HKCU; Subkey: "Software\Classes\.flac\OpenWithProgids"; ValueType: none; ValueName: "CassetteCat.Audio"; Flags: uninsdeletevalue; Tasks: associateAudio
Root: HKCU; Subkey: "Software\Classes\.m4a\OpenWithProgids"; ValueType: none; ValueName: "CassetteCat.Audio"; Flags: uninsdeletevalue; Tasks: associateAudio
Root: HKCU; Subkey: "Software\Classes\.mp3\OpenWithProgids"; ValueType: none; ValueName: "CassetteCat.Audio"; Flags: uninsdeletevalue; Tasks: associateAudio
Root: HKCU; Subkey: "Software\Classes\.ogg\OpenWithProgids"; ValueType: none; ValueName: "CassetteCat.Audio"; Flags: uninsdeletevalue; Tasks: associateAudio
Root: HKCU; Subkey: "Software\Classes\.opus\OpenWithProgids"; ValueType: none; ValueName: "CassetteCat.Audio"; Flags: uninsdeletevalue; Tasks: associateAudio
Root: HKCU; Subkey: "Software\Classes\.wav\OpenWithProgids"; ValueType: none; ValueName: "CassetteCat.Audio"; Flags: uninsdeletevalue; Tasks: associateAudio
Root: HKCU; Subkey: "Software\Classes\.wma\OpenWithProgids"; ValueType: none; ValueName: "CassetteCat.Audio"; Flags: uninsdeletevalue; Tasks: associateAudio

[Code]
function OpensAfterUpdate(): Boolean;
begin
  Result := ExpandConstant('{param:RELAUNCH|0}') = '1';
end;

procedure DeleteSavedPasswords();
var
  ResultCode: Integer;
begin
  Exec(ExpandConstant('{cmd}'), '/c for /f "tokens=1* delims==" %i in (''cmdkey /list ^| findstr /c:"target=CassetteCat/"'') do cmdkey /delete:"%j"',
       '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  // Settings, the library cache and the Listening Record are kept unless the user asks, so a reinstall keeps them.
  if (CurUninstallStep = usPostUninstall) and not UninstallSilent then
    if MsgBox('Also delete your CassetteCat settings, saved sign-ins, library cache and Listening Record?' + #13#10#13#10 +
              'Your music files are not affected.', mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
    begin
      DelTree(ExpandConstant('{localappdata}\CassetteCat'), True, True, True);
      DeleteSavedPasswords();
    end;
end;
