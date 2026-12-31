# Removes ExplorerEscUp: stops it, deletes the Startup shortcut and the installed copy.
$ErrorActionPreference = 'Stop'

Get-Process -Name 'ExplorerEscUp' -ErrorAction SilentlyContinue | Stop-Process -Force

$startup = [Environment]::GetFolderPath('Startup')
$lnkPath = Join-Path $startup 'ExplorerEscUp.lnk'
if (Test-Path $lnkPath) { Remove-Item $lnkPath -Force }

$installDir = Join-Path $env:LOCALAPPDATA 'Programs\ExplorerEscUp'
if (Test-Path $installDir) { Remove-Item $installDir -Recurse -Force }

'ExplorerEscUp removed. Esc behaves normally again.'
