# Installs ExplorerEscUp: copies the helper to %LOCALAPPDATA%\Programs\ExplorerEscUp,
# creates a Startup shortcut, and starts it immediately.
$ErrorActionPreference = 'Stop'

$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$srcExe = Join-Path $here 'ExplorerEscUp.exe'
if (-not (Test-Path $srcExe)) { throw "Missing $srcExe" }

$installDir = Join-Path $env:LOCALAPPDATA 'Programs\ExplorerEscUp'
New-Item -ItemType Directory -Force -Path $installDir | Out-Null
$dstExe = Join-Path $installDir 'ExplorerEscUp.exe'

# Stop a previous instance (if any) before replacing the binary.
Get-Process -Name 'ExplorerEscUp' -ErrorAction SilentlyContinue | Stop-Process -Force
Copy-Item $srcExe $dstExe -Force

$startup = [Environment]::GetFolderPath('Startup')
$lnkPath = Join-Path $startup 'ExplorerEscUp.lnk'
$ws = New-Object -ComObject WScript.Shell
$lnk = $ws.CreateShortcut($lnkPath)
$lnk.TargetPath = $dstExe
$lnk.WorkingDirectory = $installDir
$lnk.Description = 'Explorer: Esc goes to the parent folder'
$lnk.Save()

$psi = New-Object System.Diagnostics.ProcessStartInfo
$psi.FileName = $dstExe
$psi.WorkingDirectory = $installDir
$psi.UseShellExecute = $false
[System.Diagnostics.Process]::Start($psi) | Out-Null
Start-Sleep -Milliseconds 900
$proc = Get-Process -Name 'ExplorerEscUp' -ErrorAction SilentlyContinue
if ($proc) { "Installed and running (PID $($proc[0].Id)). Startup shortcut: $lnkPath" }
else { throw 'ExplorerEscUp did not start.' }
