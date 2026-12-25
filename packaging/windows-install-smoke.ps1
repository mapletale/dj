# Installs the program as a person would, starts it, installs over it, removes it.
param([string]$Setup)
$ErrorActionPreference = 'Stop'
$app = Join-Path $env:LOCALAPPDATA 'Programs\Dornix Jukebox'
$shortcut = Join-Path ([Environment]::GetFolderPath('Programs')) 'Dornix Jukebox.lnk'

function Run([string]$file) {
  $p = Start-Process -FilePath $file -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART' -PassThru -Wait
  if ($p.ExitCode) { throw "$file ended with code $($p.ExitCode)" }
}

Run (Resolve-Path $Setup)
if (-not (Test-Path $shortcut)) { throw 'No shortcut in the Start menu' }
& "$PSScriptRoot/windows-smoke.ps1" "$app\dornix-jukebox.exe"

# A library of an older version has to go when the new one comes.
Set-Content "$app\old-library.dll" 'old'
Run (Resolve-Path $Setup)
if (Test-Path "$app\old-library.dll") { throw 'The old library stayed' }

Run "$app\unins000.exe"
Start-Sleep 3   # the remover finishes from a copy of itself
if (Test-Path "$app\dornix-jukebox.exe") { throw 'The program stayed after its removal' }
if (Test-Path $shortcut) { throw 'The shortcut stayed' }
'Installed, replaced and removed.'
