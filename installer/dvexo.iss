; DVEXO Player installer (Inno Setup 6).
;
; Build with tools\package.ps1, which builds the release, fills dist\stage\, regenerates
; installer\generated_types.iss from installer\file_types.txt and runs ISCC.
; Manual: ISCC.exe /DAppVersion=0.1.0 installer\dvexo.iss
; Signed:  ISCC.exe /DSign "/Sdvexosign=signtool.exe sign /fd sha256 /td sha256 /tr <timestamp-url> /a $f" ...
;
; Registry layout must match src/platform/associations.h (ProgIDs, OpenWithProgids, Capabilities,
; RegisteredApplications) and shellext/registration.cpp (thumbnail provider).

#ifndef AppVersion
  #define AppVersion "0.1.0"
#endif
#ifndef StageDir
  #define StageDir AddBackslash(SourcePath) + "..\dist\stage"
#endif
#ifndef OutputDir
  #define OutputDir AddBackslash(SourcePath) + "..\dist"
#endif

#define AppName "DVEXO Player"
; Must equal kRegisteredAppName / kCapabilitiesPath in src/platform/associations.h.
#define RegAppName "DVEXO Player"
#define CapsKey "Software\DvexoPlayer\Capabilities"
; Must equal kAppUserModelId in src/platform/jump_list.h.
#define AppUserModelId "Dvexo.Player"
; Must equal kClsidThumbnailProviderStr in shellext/thumbhost_ids.h (braces doubled for Inno).
#define ThumbClsid "{{EB42BB51-2962-4670-9829-24D43C1D4F49}"
#define ThumbSlot "{{e357fccd-a995-4576-b01f-234630154e96}"

#define HaveWorker FileExists(StageDir + "\worker.exe")
#define HaveThumbs FileExists(StageDir + "\thumbhost.dll")
#if !HaveThumbs
  #pragma message "thumbhost.dll not staged: building without the Explorer thumbnails option"
#endif

[Setup]
; Never change AppId: upgrades and uninstall find the existing install through it.
AppId={{0EA3BDA3-65C8-4164-B981-D117A8337C0A}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=DVEXO
AppPublisherURL=https://github.com/Mahdi-hasan-shuvo/dvexo-player
AppSupportURL=https://github.com/Mahdi-hasan-shuvo/dvexo-player/issues
VersionInfoVersion={#AppVersion}
VersionInfoProductName={#AppName}
DefaultDirName={autopf}\DVEXO Player
DisableProgramGroupPage=yes
; Per-user by default (no UAC prompt); the dialog lets the user pick "all users" (needs admin).
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog commandline
UsePreviousPrivileges=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; Windows 10 2004 (19041) or later, including all of Windows 11.
MinVersion=10.0.19041
Compression=lzma2/ultra64
SolidCompression=yes
LZMAUseSeparateProcess=yes
WizardStyle=modern
SourceDir={#StageDir}
OutputDir={#OutputDir}
OutputBaseFilename=DvexoPlayer-{#AppVersion}-setup-x64
UninstallDisplayName={#AppName}
SetupIconFile={#SourcePath}\..\src\app\assets\app.ico
UninstallDisplayIcon={app}\player.exe
; Calls SHChangeNotify(SHCNE_ASSOCCHANGED) after install and uninstall.
ChangesAssociations=yes
; player.exe holds this mutex (platform::hold_setup_mutex) so setup asks the user to close it.
AppMutex=DvexoPlayer.AppMutex
SetupMutex=DvexoPlayerSetup
; Restart Manager closes Explorer's thumbnail surrogate (dllhost.exe) if it has thumbhost.dll loaded.
CloseApplications=yes
RestartApplications=no
#ifdef Sign
SignTool=dvexosign
SignedUninstaller=yes
#endif

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[CustomMessages]
english.GroupFileTypes=File types
english.AssocAll=Offer DVEXO Player for these file types (Open with and Default apps):
english.AssocVideo=Video files
english.AssocAudio=Audio files
english.AssocImage=Images
english.GroupExplorer=Explorer
english.ThumbsTask=Show Explorer thumbnails for videos
english.GroupShortcuts=Shortcuts
english.DesktopIcon=Create a desktop shortcut
english.LaunchApp=Start DVEXO Player
english.ChooseDefault=Choose DVEXO as your default player (opens Windows Settings. Windows asks you to confirm the default app yourself.)
english.RemoveCache=Also delete DVEXO Player's cache (thumbnails, media database and logs)?%n%nYour settings are kept either way.%n%nFolder: %1

[Tasks]
Name: "assoc"; Description: "{cm:AssocAll}"; GroupDescription: "{cm:GroupFileTypes}"
Name: "assoc\video"; Description: "{cm:AssocVideo}"; GroupDescription: "{cm:GroupFileTypes}"
Name: "assoc\audio"; Description: "{cm:AssocAudio}"; GroupDescription: "{cm:GroupFileTypes}"
Name: "assoc\image"; Description: "{cm:AssocImage}"; GroupDescription: "{cm:GroupFileTypes}"
#if HaveThumbs
Name: "thumbs"; Description: "{cm:ThumbsTask}"; GroupDescription: "{cm:GroupExplorer}"
#endif
Name: "desktopicon"; Description: "{cm:DesktopIcon}"; GroupDescription: "{cm:GroupShortcuts}"; Flags: unchecked

[Files]
Source: "player.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "libmpv-2.dll"; DestDir: "{app}"; Flags: ignoreversion
#if HaveWorker
Source: "worker.exe"; DestDir: "{app}"; Flags: ignoreversion
#endif
#if HaveThumbs
; restartreplace/uninsrestartdelete only take effect in all-users (admin) installs; per-user installs
; rely on CloseApplications to free the file.
Source: "thumbhost.dll"; DestDir: "{app}"; Flags: ignoreversion restartreplace uninsrestartdelete
#endif
Source: "vulkan\*"; DestDir: "{app}\vulkan"; Flags: ignoreversion
Source: "fonts\*"; DestDir: "{app}\fonts"; Flags: ignoreversion recursesubdirs
Source: "licenses\*"; DestDir: "{app}\licenses"; Flags: ignoreversion recursesubdirs

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\player.exe"; AppUserModelID: "{#AppUserModelId}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\player.exe"; AppUserModelID: "{#AppUserModelId}"; Tasks: desktopicon

[Registry]
; HKA = HKCU in per-user installs, HKLM in all-users installs.
; ProgIDs (one per family). The command line must match associations.cpp.
Root: HKA; Subkey: "Software\Classes\DvexoPlayer.Video"; ValueType: string; ValueData: "DVEXO Video"; Flags: uninsdeletekey; Tasks: assoc\video
Root: HKA; Subkey: "Software\Classes\DvexoPlayer.Video"; ValueType: string; ValueName: "FriendlyTypeName"; ValueData: "DVEXO Video"; Tasks: assoc\video
Root: HKA; Subkey: "Software\Classes\DvexoPlayer.Video\DefaultIcon"; ValueType: string; ValueData: """{app}\player.exe"",0"; Tasks: assoc\video
Root: HKA; Subkey: "Software\Classes\DvexoPlayer.Video\shell\open"; ValueType: string; ValueName: "FriendlyAppName"; ValueData: "{#RegAppName}"; Tasks: assoc\video
Root: HKA; Subkey: "Software\Classes\DvexoPlayer.Video\shell\open\command"; ValueType: string; ValueData: """{app}\player.exe"" ""%1"""; Tasks: assoc\video

Root: HKA; Subkey: "Software\Classes\DvexoPlayer.Audio"; ValueType: string; ValueData: "DVEXO Audio"; Flags: uninsdeletekey; Tasks: assoc\audio
Root: HKA; Subkey: "Software\Classes\DvexoPlayer.Audio"; ValueType: string; ValueName: "FriendlyTypeName"; ValueData: "DVEXO Audio"; Tasks: assoc\audio
Root: HKA; Subkey: "Software\Classes\DvexoPlayer.Audio\DefaultIcon"; ValueType: string; ValueData: """{app}\player.exe"",0"; Tasks: assoc\audio
Root: HKA; Subkey: "Software\Classes\DvexoPlayer.Audio\shell\open"; ValueType: string; ValueName: "FriendlyAppName"; ValueData: "{#RegAppName}"; Tasks: assoc\audio
Root: HKA; Subkey: "Software\Classes\DvexoPlayer.Audio\shell\open\command"; ValueType: string; ValueData: """{app}\player.exe"" ""%1"""; Tasks: assoc\audio

Root: HKA; Subkey: "Software\Classes\DvexoPlayer.Image"; ValueType: string; ValueData: "DVEXO Image"; Flags: uninsdeletekey; Tasks: assoc\image
Root: HKA; Subkey: "Software\Classes\DvexoPlayer.Image"; ValueType: string; ValueName: "FriendlyTypeName"; ValueData: "DVEXO Image"; Tasks: assoc\image
Root: HKA; Subkey: "Software\Classes\DvexoPlayer.Image\DefaultIcon"; ValueType: string; ValueData: """{app}\player.exe"",0"; Tasks: assoc\image
Root: HKA; Subkey: "Software\Classes\DvexoPlayer.Image\shell\open"; ValueType: string; ValueName: "FriendlyAppName"; ValueData: "{#RegAppName}"; Tasks: assoc\image
Root: HKA; Subkey: "Software\Classes\DvexoPlayer.Image\shell\open\command"; ValueType: string; ValueData: """{app}\player.exe"" ""%1"""; Tasks: assoc\image

; Default Apps registration. Written whenever any family is chosen.
Root: HKA; Subkey: "Software\DvexoPlayer"; Flags: uninsdeletekeyifempty; Tasks: assoc\video assoc\audio assoc\image
Root: HKA; Subkey: "{#CapsKey}"; ValueType: string; ValueName: "ApplicationName"; ValueData: "{#RegAppName}"; Flags: uninsdeletekey; Tasks: assoc\video assoc\audio assoc\image
Root: HKA; Subkey: "{#CapsKey}"; ValueType: string; ValueName: "ApplicationDescription"; ValueData: "Fast, quiet player for video, audio and images."; Tasks: assoc\video assoc\audio assoc\image
Root: HKA; Subkey: "{#CapsKey}"; ValueType: string; ValueName: "ApplicationIcon"; ValueData: """{app}\player.exe"",0"; Tasks: assoc\video assoc\audio assoc\image
Root: HKA; Subkey: "Software\RegisteredApplications"; ValueType: string; ValueName: "{#RegAppName}"; ValueData: "{#CapsKey}"; Flags: uninsdeletevalue; Tasks: assoc\video assoc\audio assoc\image

#if HaveThumbs
; All-users installs: register the thumbnail provider in HKLM here. Per-user installs call the DLL's
; own DllRegisterServer (regsvr32, [Run] below), which writes HKCU and backs up/restores any handler
; it replaces. The per-extension HKLM handler slots are written by [Code] (RegisterMachineThumbs) so
; that a handler already there (Windows' own, or another app's) is backed up and restored.
Root: HKA; Subkey: "Software\Classes\CLSID\{#ThumbClsid}"; ValueType: string; ValueData: "DVEXO Player Thumbnail Provider"; Flags: uninsdeletekey; Tasks: thumbs; Check: IsAdminInstallMode
Root: HKA; Subkey: "Software\Classes\CLSID\{#ThumbClsid}\InprocServer32"; ValueType: string; ValueData: "{app}\thumbhost.dll"; Tasks: thumbs; Check: IsAdminInstallMode
Root: HKA; Subkey: "Software\Classes\CLSID\{#ThumbClsid}\InprocServer32"; ValueType: string; ValueName: "ThreadingModel"; ValueData: "Apartment"; Tasks: thumbs; Check: IsAdminInstallMode
#endif

; Per-extension entries (OpenWithProgids, FileAssociations) and the ThumbExts define.
#include "generated_types.iss"

[Run]
#if HaveThumbs
Filename: "{sys}\regsvr32.exe"; Parameters: "/s ""{app}\thumbhost.dll"""; Flags: runhidden waituntilterminated; Tasks: thumbs; Check: not IsAdminInstallMode; StatusMsg: "Registering Explorer thumbnails..."
#endif
Filename: "{app}\player.exe"; Description: "{cm:LaunchApp}"; Flags: postinstall nowait skipifsilent runasoriginaluser
Filename: "{code:DefaultAppsUri}"; Description: "{cm:ChooseDefault}"; Flags: postinstall shellexec nowait skipifsilent unchecked runasoriginaluser; Check: AnyAssociationSelected

[UninstallRun]
; Entries that Settings > Default player wrote for the current user. Only removed if they open this copy.
Filename: "{app}\player.exe"; Parameters: "--unregister"; Flags: runhidden waituntilterminated; RunOnceId: "UnregisterUser"
#if HaveThumbs
; Only removes handler entries that point to our CLSID; restores whatever was there before.
Filename: "{sys}\regsvr32.exe"; Parameters: "/u /s ""{app}\thumbhost.dll"""; Flags: runhidden waituntilterminated; RunOnceId: "UnregisterThumbhost"; Check: not IsAdminInstallMode
#endif

[Code]
function AnyAssociationSelected: Boolean;
begin
  Result := WizardIsTaskSelected('assoc\video') or WizardIsTaskSelected('assoc\audio') or
            WizardIsTaskSelected('assoc\image');
end;

// Settings > Default apps > DVEXO Player. Windows 11 (2023-04 update or later) opens our page
// directly; older builds ignore the parameter and show the general Default apps page.
function DefaultAppsUri(Param: String): String;
begin
  if IsAdminInstallMode then
    Result := 'ms-settings:defaultapps?registeredAppMachine=DVEXO%20Player'
  else
    Result := 'ms-settings:defaultapps?registeredAppUser=DVEXO%20Player';
end;

#if HaveThumbs
// ---- Explorer thumbnails, all-users installs -------------------------------------------------
// Mirrors shellext/registration.cpp (which does the same in HKCU): back up a handler that is not
// ours before replacing it, and restore it on uninstall. Never delete someone else's handler.
const
  ThumbSlotKey = '\ShellEx\{e357fccd-a995-4576-b01f-234630154e96}';
  ThumbClsidStr = '{EB42BB51-2962-4670-9829-24D43C1D4F49}';
  ThumbBackupKey = 'Software\DvexoPlayer\Thumbnails\PreviousHandlers';
  ClassesKey = 'Software\Classes\';

procedure ThumbExtList(var List: TArrayOfString);
var
  S: String;
  P, N: Integer;
begin
  S := '{#ThumbExts}' + ',';
  N := 0;
  SetArrayLength(List, 0);
  P := Pos(',', S);
  while P > 0 do
  begin
    if P > 1 then
    begin
      SetArrayLength(List, N + 1);
      List[N] := Copy(S, 1, P - 1);
      N := N + 1;
    end;
    Delete(S, 1, P);
    P := Pos(',', S);
  end;
end;

// Which = 0: ".ext"; Which = 1: "SystemFileAssociations\.ext" (relative to Software\Classes).
function ThumbBase(Ext: String; Which: Integer): String;
begin
  if Which = 0 then
    Result := '.' + Ext
  else
    Result := 'SystemFileAssociations\.' + Ext;
end;

procedure RegisterMachineThumbs;
var
  Exts: TArrayOfString;
  I, W: Integer;
  Base, Key, Prev: String;
begin
  ThumbExtList(Exts);
  for I := 0 to GetArrayLength(Exts) - 1 do
    for W := 0 to 1 do
    begin
      Base := ThumbBase(Exts[I], W);
      Key := ClassesKey + Base + ThumbSlotKey;
      if RegQueryStringValue(HKLM, Key, '', Prev) and (CompareText(Prev, ThumbClsidStr) <> 0) then
        RegWriteStringValue(HKLM, ThumbBackupKey, Base, Prev);
      RegWriteStringValue(HKLM, Key, '', ThumbClsidStr);
    end;
end;

procedure UnregisterMachineThumbs;
var
  Exts: TArrayOfString;
  I, W: Integer;
  Base, Key, Cur, Prev: String;
begin
  ThumbExtList(Exts);
  for I := 0 to GetArrayLength(Exts) - 1 do
    for W := 0 to 1 do
    begin
      Base := ThumbBase(Exts[I], W);
      Key := ClassesKey + Base + ThumbSlotKey;
      if not RegQueryStringValue(HKLM, Key, '', Cur) or (CompareText(Cur, ThumbClsidStr) <> 0) then
        Continue;  // not ours: leave it alone
      if RegQueryStringValue(HKLM, ThumbBackupKey, Base, Prev) then
      begin
        RegWriteStringValue(HKLM, Key, '', Prev);
        RegDeleteValue(HKLM, ThumbBackupKey, Base);
      end
      else
      begin
        RegDeleteKeyIncludingSubkeys(HKLM, Key);
        RegDeleteKeyIfEmpty(HKLM, ClassesKey + Base + '\ShellEx');
        RegDeleteKeyIfEmpty(HKLM, ClassesKey + Base);
      end;
    end;
  RegDeleteKeyIfEmpty(HKLM, ThumbBackupKey);
  RegDeleteKeyIfEmpty(HKLM, 'Software\DvexoPlayer\Thumbnails');
  RegDeleteKeyIfEmpty(HKLM, 'Software\DvexoPlayer');
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if (CurStep = ssPostInstall) and IsAdminInstallMode then
  begin
    if WizardIsTaskSelected('thumbs') then
      RegisterMachineThumbs
    else
      UnregisterMachineThumbs;  // upgrade with the option turned off
  end;
end;
#endif

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  CacheDir: String;
begin
#if HaveThumbs
  if (CurUninstallStep = usUninstall) and IsAdminInstallMode then
    UnregisterMachineThumbs;
#endif
  if CurUninstallStep = usPostUninstall then
  begin
    // Cache of the user running the uninstaller (same as the installing user for per-user installs).
    CacheDir := ExpandConstant('{localappdata}\DvexoPlayer');
    if DirExists(CacheDir) and not UninstallSilent then
    begin
      // Default button is "No": keep the cache unless the user explicitly asks to delete it.
      if MsgBox(FmtMessage(CustomMessage('RemoveCache'), [CacheDir]), mbConfirmation,
                MB_YESNO or MB_DEFBUTTON2) = IDYES then
        DelTree(CacheDir, True, True, True);
    end;
  end;
end;
