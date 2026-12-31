# Removes ExplorerEscUp: stops it, removes logon auto-start and installed files.
$ErrorActionPreference = 'Stop'

$runKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
if (Test-Path -LiteralPath $runKey) {
    Remove-ItemProperty -Path $runKey -Name 'ExplorerEscUp' -ErrorAction SilentlyContinue
}

$taskName = 'ExplorerEscUp'
try { Stop-ScheduledTask -TaskName $taskName -ErrorAction SilentlyContinue } catch { }
try { Unregister-ScheduledTask -TaskName $taskName -Confirm:$false -ErrorAction SilentlyContinue } catch { }
try { & schtasks.exe /Delete /TN $taskName /F 2>&1 | Out-Null } catch { }
Get-Process -Name 'ExplorerEscUp' -ErrorAction SilentlyContinue | Stop-Process -Force

$startup = [Environment]::GetFolderPath('Startup')
$lnkPath = Join-Path $startup 'ExplorerEscUp.lnk'
if (Test-Path -LiteralPath $lnkPath) { Remove-Item -LiteralPath $lnkPath -Force }

$installDir = Join-Path $env:LOCALAPPDATA 'Programs\ExplorerEscUp'
if (Test-Path -LiteralPath $installDir) { Remove-Item -LiteralPath $installDir -Recurse -Force }

'ExplorerEscUp removed. Esc behaves normally again.'
