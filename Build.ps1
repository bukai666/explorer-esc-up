# Builds the native Win32 ExplorerEscUp.exe with MSVC (static CRT).
$ErrorActionPreference = 'Stop'

$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$source = Join-Path $here 'ExplorerEscUp.cpp'
$output = Join-Path $here 'ExplorerEscUp.exe'
$obj = Join-Path $here 'ExplorerEscUp.obj'

if (-not (Test-Path -LiteralPath $source)) { throw "Missing source: $source" }

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vsInstall = $null
if (Test-Path -LiteralPath $vswhere) {
    $vsInstall = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
}
if (-not $vsInstall) {
    $fallback = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\2019\Community'
    if (Test-Path -LiteralPath (Join-Path $fallback 'Common7\Tools\VsDevCmd.bat')) { $vsInstall = $fallback }
}
if (-not $vsInstall) { throw 'Visual Studio with the MSVC C++ build tools was not found.' }

$vsDevCmd = Join-Path $vsInstall 'Common7\Tools\VsDevCmd.bat'
if (-not (Test-Path -LiteralPath $vsDevCmd)) { throw "VsDevCmd.bat not found: $vsDevCmd" }

$clArgs = '/nologo /O2 /MT /EHsc /W4 /utf-8 /DUNICODE /D_UNICODE /Fe:"' + $output + '" /Fo:"' + $obj + '" "' + $source + '" /link /SUBSYSTEM:WINDOWS /OPT:REF /OPT:ICF user32.lib ole32.lib oleaut32.lib shell32.lib uuid.lib'
$command = 'call "' + $vsDevCmd + '" -arch=x64 -host_arch=x64 >nul && cl ' + $clArgs

& cmd.exe /d /s /c $command
$exitCode = $LASTEXITCODE
if (Test-Path -LiteralPath $obj) { Remove-Item -LiteralPath $obj -Force }
if ($exitCode -ne 0) { throw "Compilation failed with exit code $exitCode." }
if (-not (Test-Path -LiteralPath $output)) { throw "Build finished without producing $output." }
"Built $output ($((Get-Item -LiteralPath $output).Length) bytes)"
