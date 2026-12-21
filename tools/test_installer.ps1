# Installs, starts and uninstalls DVEXO Player, and checks each step. For clean machines (CI, VMs):
# it refuses to run where DVEXO Player is already installed.
#
#   powershell -ExecutionPolicy Bypass -File tools\test_installer.ps1 -Setup <setup.exe> [-Media <video>]
param([Parameter(Mandatory)][string]$Setup, [string]$Media = '')
$ErrorActionPreference = 'Stop'
$app = "$env:LOCALAPPDATA\Programs\DVEXO Player"
$uninstallKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{0EA3BDA3-65C8-4164-B981-D117A8337C0A}_is1'
if ((Test-Path $app) -or (Test-Path $uninstallKey)) { throw 'DVEXO Player is already installed here. Use a clean machine.' }
function Assert([bool]$ok, [string]$what) { if (-not $ok) { throw "FAILED: $what" }; Write-Host "ok  $what" }

$p = Start-Process $Setup '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /CURRENTUSER' -PassThru -Wait
Assert ($p.ExitCode -eq 0) 'setup exits with 0'
foreach ($f in 'player.exe', 'worker.exe', 'thumbhost.dll', 'libmpv-2.dll', 'vulkan\vulkan-1.dll', 'licenses\THIRD_PARTY_NOTICES.txt', 'licenses\libmpv-components.txt', 'licenses\LICENSE.txt') {
    Assert (Test-Path "$app\$f") "installed $f"
}
Assert (Test-Path $uninstallKey) 'listed in Installed apps'
Assert ($null -ne (Get-ItemProperty 'HKCU:\Software\RegisteredApplications').'DVEXO Player') 'registered for Default apps'

$data = Join-Path ([IO.Path]::GetTempPath()) "dvexo-install-test-$PID"
$playerArgs = "--data-root `"$data`""
if ($Media) { $playerArgs += " `"$((Resolve-Path $Media).Path)`"" }
$player = Start-Process "$app\player.exe" $playerArgs -PassThru
Start-Sleep 10
$player.Refresh()
Assert (-not $player.HasExited) 'player is still running after 10 s'
Assert ($player.MainWindowHandle -ne 0) 'player shows a window'
$player.CloseMainWindow() | Out-Null
Assert ($player.WaitForExit(10000)) 'player closes when asked'
Assert ($player.ExitCode -eq 0) 'player exits with 0'
$log = Get-ChildItem $data -Recurse -Filter player.log -ErrorAction SilentlyContinue | Select-Object -First 1
if ($log) { Write-Host '--- player.log'; Get-Content $log.FullName -Tail 25 }

$p = Start-Process "$app\unins000.exe" '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART' -PassThru -Wait
Assert ($p.ExitCode -eq 0) 'uninstaller exits with 0'
for ($i = 0; $i -lt 20 -and (Test-Path "$app\player.exe"); $i++) { Start-Sleep -Milliseconds 500 }
Assert (-not (Test-Path "$app\player.exe")) 'program files removed'
Assert (-not (Test-Path $uninstallKey)) 'no longer listed in Installed apps'
Assert (-not (Test-Path 'HKCU:\Software\Classes\DvexoPlayer.Video')) 'file types removed'
Assert ($null -eq (Get-ItemProperty 'HKCU:\Software\RegisteredApplications' -ErrorAction SilentlyContinue).'DVEXO Player') 'removed from Default apps'
Write-Host 'Installer test passed'
