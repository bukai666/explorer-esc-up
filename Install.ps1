# Installs ExplorerEscUp: copies the native helper to %LOCALAPPDATA%\Programs\ExplorerEscUp,
# registers it for logon auto-start in the current user's Run key, and launches it
# as an independent process through WMI (so it survives this terminal session).
$ErrorActionPreference = 'Stop'

$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$srcExe = Join-Path $here 'ExplorerEscUp.exe'
if (-not (Test-Path -LiteralPath $srcExe)) { throw "Missing $srcExe" }

$installDir = Join-Path $env:LOCALAPPDATA 'Programs\ExplorerEscUp'
New-Item -ItemType Directory -Force -Path $installDir | Out-Null
$dstExe = Join-Path $installDir 'ExplorerEscUp.exe'

# Stop a previous instance (if any) before replacing the binary.
$oldProc = Get-Process -Name 'ExplorerEscUp' -ErrorAction SilentlyContinue
if ($oldProc) {
    $oldProc | Stop-Process -Force
    for ($i = 0; $i -lt 25 -and (Get-Process -Name 'ExplorerEscUp' -ErrorAction SilentlyContinue); $i++) { Start-Sleep -Milliseconds 200 }
}
Copy-Item -LiteralPath $srcExe -Destination $dstExe -Force

# Remove diagnostic logs left by older installs.
$oldLog = Join-Path $installDir 'helper.log'
if (Test-Path -LiteralPath $oldLog) { Remove-Item -LiteralPath $oldLog -Force }

# Clean up the old startup mechanisms from earlier versions.
try { & schtasks.exe /Delete /TN 'ExplorerEscUp' /F 2>&1 | Out-Null } catch { }
$startup = [Environment]::GetFolderPath('Startup')
$lnkPath = Join-Path $startup 'ExplorerEscUp.lnk'
if (Test-Path -LiteralPath $lnkPath) { Remove-Item -LiteralPath $lnkPath -Force }

# Current-user Run key: starts automatically when this user signs in.
$runKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
if (-not (Test-Path -LiteralPath $runKey)) { New-Item -Path $runKey -Force | Out-Null }
$commandLine = '"' + $dstExe + '"'
Set-ItemProperty -Path $runKey -Name 'ExplorerEscUp' -Value $commandLine -Type String

# Start now as a detached process. Win32_Process.Create is handled by the WMI service,
# so the helper is not a child of this PowerShell/terminal process.
$created = Invoke-CimMethod -ClassName Win32_Process -MethodName Create -Arguments @{
    CommandLine = $commandLine
    CurrentDirectory = $installDir
}
if ($created.ReturnValue -ne 0) { throw "Could not start ExplorerEscUp (Win32_Process.Create returned $($created.ReturnValue))." }

$proc = $null
for ($i = 0; $i -lt 30 -and -not $proc; $i++) {
    Start-Sleep -Milliseconds 200
    $proc = Get-Process -Name 'ExplorerEscUp' -ErrorAction SilentlyContinue | Select-Object -First 1
}
if (-not $proc) { throw 'ExplorerEscUp did not start.' }
"Installed and running (PID $($proc.Id)). Logon auto-start: $runKey\$('ExplorerEscUp') = $commandLine"
