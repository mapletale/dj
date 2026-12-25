# Starts the packaged program without MSYS2 in the path and looks whether it stays alive and paints.
param([string]$Program)
$ErrorActionPreference = 'Stop'
$env:Path = "$env:SystemRoot\System32;$env:SystemRoot"
$env:JUKEBOX_HOME = Join-Path $env:RUNNER_TEMP 'jukebox-home'
$env:QT_QPA_PLATFORM = 'windows'
$p = Start-Process -FilePath (Resolve-Path $Program) -PassThru
Start-Sleep 12
Get-Process | Where-Object ProcessName -like 'dornix*' | Format-Table Id, ProcessName, WorkingSet64
$log = Join-Path $env:JUKEBOX_HOME 'jukebox.log'
if (Test-Path $log) { Get-Content $log }
if (Select-String -Path $log -Pattern 'fonts are missing' -Quiet) { throw 'Windows did not find the fonts' }
if ($p.HasExited) { throw "The program ended by itself with code $($p.ExitCode)" }
if (Test-Path (Join-Path $env:JUKEBOX_HOME 'starting')) { throw 'The first picture never appeared' }
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
$b = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
$shot = New-Object System.Drawing.Bitmap $b.Width, $b.Height
[System.Drawing.Graphics]::FromImage($shot).CopyFromScreen($b.Location, [System.Drawing.Point]::Empty, $b.Size)
New-Item -ItemType Directory -Force $env:JUKEBOX_PICTURES | Out-Null
$shot.Save((Join-Path $env:JUKEBOX_PICTURES 'real-screen.png'))
$p.CloseMainWindow() | Out-Null
if (-not $p.WaitForExit(8000)) { throw 'The program did not close' }
Start-Sleep 2
$left = Get-Process | Where-Object ProcessName -like 'dornix*'
if ($left) { throw 'Helpers stayed behind' }
'Works.'
