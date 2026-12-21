# Release guide

## Produce the installer

```powershell
powershell -ExecutionPolicy Bypass -File tools\package.ps1            # release build + stage + installer
powershell -ExecutionPolicy Bypass -File tools\package.ps1 -Portable  # also write a portable zip
```

The script:

1. Regenerates `installer\generated_types.iss` from `installer\file_types.txt`. This is the single source for the extension lists. `src/platform/file_types.h` mirrors it, and the `test_platform` unit test fails if the two differ or if the thumbnail list no longer matches `shellext/thumbhost_ids.h`.
2. Reads the version from `project(DvexoPlayer VERSION x.y.z)` in `CMakeLists.txt`.
3. Builds the release with `tools\build.ps1 -Config release`. `-SkipBuild` reuses `build\release\bin`.
4. Stages the exact payload in `dist\stage\`: `player.exe`, `worker.exe`, `thumbhost.dll`, `libmpv-2.dll`, `vulkan\vulkan-1.dll` (used only on PCs without their own copy), `fonts\` and `licenses\`. A missing `worker.exe` or `thumbhost.dll` is an error unless `-AllowIncomplete` is passed (development builds only). The installer then leaves those parts out: no thumbnails option without `thumbhost.dll`.
5. Signs the binaries when you pass `-SignCommand` (see below).
6. Finds `ISCC.exe` in this order: `.deps\innosetup\`, `Program Files (x86)\Inno Setup 6`, `Program Files\Inno Setup 6`, `%LOCALAPPDATA%\Programs\Inno Setup 6`, then the Inno Setup uninstall registry key. It refuses to run an `ISCC.exe` whose Authenticode signature is not valid. If Inno Setup 6 is missing, install it from <https://jrsoftware.org/isdl.php> (or with `winget install JRSoftware.InnoSetup`).
7. Writes `dist\DvexoPlayer-<ver>-setup-x64.exe`.

Run ISCC by hand: `tools\package.ps1 -GenerateOnly`, then `ISCC.exe /DAppVersion=0.1.0 installer\dvexo.iss`. The default stage folder is `dist\stage`.

## Code signing (prepared, no certificate yet)

```powershell
tools\package.ps1 -SignCommand 'signtool.exe sign /fd sha256 /td sha256 /tr http://timestamp.digicert.com /a $f'
```

`$f` is replaced with each file. The script signs `player.exe`, `worker.exe` and `thumbhost.dll` before staging, then passes `/DSign /Sdvexosign=<command>` to ISCC. That turns on `SignTool=dvexosign` and `SignedUninstaller=yes`, so the setup exe and the uninstaller are signed too. Without `-SignCommand` everything is built unsigned. SmartScreen warns until the binaries are signed and have built up reputation.

## Publish a release

1. Update the version in `CMakeLists.txt` and the notes in `CHANGELOG.md`.
2. Wait for the **Build** workflow on that commit. It also installs, starts and uninstalls the packaged app on a clean Windows machine (`tools/test_installer.ps1`).
3. Run `tools\package.ps1 -Portable`.
4. Attach four files to the GitHub release: the installer, the portable zip, `SHA256SUMS.txt`, and `DvexoPlayer-<version>-lgpl-sources.zip`. The last one is an LGPL duty. When the pinned libmpv changes, rebuild it and `installer/licenses/libmpv-components.txt` from the new build's recipe.

## Versioning

- Semantic versioning: `MAJOR.MINOR.PATCH`. The source is `CMakeLists.txt`. The installer reads it, and so must the app's version resource.
- `AppId` in `dvexo.iss` (`{0EA3BDA3-65C8-4164-B981-D117A8337C0A}`) must never change, because upgrades and uninstall find the existing install through it.
- The thumbnail provider CLSID (`shellext/thumbhost_ids.h`) and the ProgIDs (`DvexoPlayer.Video`, `.Audio`, `.Image`) must never change either.

## What the installer does

Install mode: per-user by default (`%LOCALAPPDATA%\Programs\DVEXO Player`, no UAC prompt). The privileges dialog offers all users instead (`Program Files\DVEXO Player`, requires admin). Command-line overrides are `/CURRENTUSER` and `/ALLUSERS`. The installer requires x64 and Windows 10 2004 (build 19041) or later.

`HKA` below means HKCU for a per-user install and HKLM for an all-users install.

| Item | Where | When |
|---|---|---|
| ProgIDs `DvexoPlayer.Video/.Audio/.Image` (name, FriendlyTypeName, DefaultIcon, `shell\open\command = "<app>\player.exe" "%1"`) | `HKA\Software\Classes\` | Per selected family |
| `OpenWithProgids` value per extension. The extension's default value is never touched. | `HKA\Software\Classes\.<ext>\OpenWithProgids` | Per selected family |
| Capabilities (ApplicationName, Description, Icon, FileAssociations) | `HKA\Software\DvexoPlayer\Capabilities` | Any family selected |
| `RegisteredApplications\DVEXO Player` | `HKA\Software\RegisteredApplications` | Any family selected |
| Thumbnail provider CLSID plus `.<ext>\ShellEx\{e357fccd-…}` and `SystemFileAssociations\.<ext>\ShellEx\{e357fccd-…}` | Per-user: `regsvr32 /s thumbhost.dll`, whose `DllRegisterServer` writes HKCU. All users: `[Registry]` plus `[Code]` in HKLM. | "Show Explorer thumbnails" task |
| Start menu shortcut with AppUserModelID `Dvexo.Player`, optional desktop shortcut | `{autoprograms}`, `{autodesktop}` | Always / optional |

When a thumbnail handler already exists for an extension (Windows' own, or another app's), it is backed up under `Software\DvexoPlayer\Thumbnails\PreviousHandlers` and restored on uninstall. This happens per-user in thumbhost's `DllRegisterServer` and for all users in the installer's `[Code]`.

The installer cannot make DVEXO the default app, and nothing in DVEXO tries to. The last page has an unchecked option, "Choose DVEXO as your default player". It opens `ms-settings:defaultapps?registeredAppUser=DVEXO%20Player` (`registeredAppMachine=` for all-users installs). Windows 11 builds from 2023-04 onward open DVEXO's own page there, and older builds show the general Default apps page. The copy says honestly that Windows asks the user to confirm.

Uninstall removes the files, every key and value listed above, and the thumbnail handlers it registered (restoring the previous ones), then notifies the shell. It asks whether to delete the cache (`%LOCALAPPDATA%\DvexoPlayer`: thumbnails, database, logs). The default answer is **No**, and a silent uninstall keeps the cache. Settings in `%APPDATA%\DvexoPlayer` are always kept.

Portable mode: the zip from `-Portable` contains `portable.flag`, so all data stays in `<folder>\data`. A portable copy registers nothing by itself. The "Default player" button in Settings adds it to the current user's Default apps list. `player.exe --unregister` removes that again. The uninstaller runs the same command, which only touches entries that open that copy.

## Manual test checklist (fresh Windows 10 22H2 and Windows 11 24H2 VMs, snapshot first)

Install, per-user:
- [ ] Setup starts with no UAC prompt, and the privileges dialog offers "Install for me only" and "for all users".
- [ ] All four tasks are shown. Video, audio, images and thumbnails are checked; desktop shortcut is unchecked.
- [ ] After install, the Start menu shortcut launches the player and pinning it to the taskbar gives a single button (AppUserModelID).
- [ ] Right-click a `.mkv` > Open with lists DVEXO Player. The current default (Films & TV / VLC) is unchanged.
- [ ] Settings > Default apps lists "DVEXO Player", and its page shows the registered types.
- [ ] The "Choose DVEXO as your default player" finish option opens that page (Windows 11) or the general page (Windows 10).
- [ ] Explorer shows DVEXO thumbnails for `.mkv` and `.mp4` in a folder (clear the thumbnail cache with Disk Cleanup first).
- [ ] Explorer stays responsive on a folder with corrupt, zero-byte and 50 GB files.
- [ ] Double-clicking a video while the player runs reuses the running window (single instance).
- [ ] A Bangla file name (`বাংলা ছবি.mkv`) opens from Explorer and shows correctly in the title and in the jump list.

Install, all users (admin):
- [ ] The files land in `C:\Program Files\DVEXO Player`, and the registry keys are under HKLM.
- [ ] A second, standard user sees Open with entries and thumbnails.
- [ ] The HKLM thumbnail slot for `.mp4` held Windows' handler before install. After install it holds our CLSID, and the old value sits in `HKLM\Software\DvexoPlayer\Thumbnails\PreviousHandlers`.

Upgrade:
- [ ] Installing the next version over a running player asks to close it (AppMutex). Settings and cache survive.
- [ ] Unchecking the thumbnails task on upgrade (all-users install) restores the previous handlers.

Uninstall:
- [ ] The cache prompt defaults to "No". Choosing "No" keeps `%LOCALAPPDATA%\DvexoPlayer`, and "Yes" removes it.
- [ ] Afterwards, none of these remain: `HKCU/HKLM\Software\Classes\DvexoPlayer.*`, `DvexoPlayer.*` values in `.<ext>\OpenWithProgids`, `Software\DvexoPlayer\Capabilities`, `RegisteredApplications\DVEXO Player`, or `CLSID\{EB42BB51-…}`.
- [ ] Previous thumbnail handlers are restored, and Windows' own video thumbnails come back.
- [ ] Other players' associations (VLC) are untouched. Compare registry exports taken before install and after uninstall.
- [ ] If Explorer's COM surrogate still held `thumbhost.dll`, the file is removed after a reboot (all users) or Restart Manager closed the surrogate (per-user).

Silent:
- [ ] `setup.exe /VERYSILENT /CURRENTUSER` installs with the default tasks, and `unins000.exe /VERYSILENT` removes everything except the cache.
