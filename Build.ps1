# Builds ExplorerEscUp.exe from ExplorerEscUp.cs using the .NET Framework compiler
# that ships with Windows 10/11. No Visual Studio installation is required.
$ErrorActionPreference = 'Stop'

$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$source = Join-Path $here 'ExplorerEscUp.cs'
$output = Join-Path $here 'ExplorerEscUp.exe'

$frameworkDir = if ([Environment]::Is64BitOperatingSystem) { 'Framework64' } else { 'Framework' }
$csc = Join-Path $env:WINDIR "Microsoft.NET\$frameworkDir\v4.0.30319\csc.exe"
if (-not (Test-Path -LiteralPath $csc)) { throw "C# compiler not found: $csc" }

& $csc -nologo -target:winexe -optimize+ -platform:anycpu -r:Microsoft.CSharp.dll -out:$output $source
if ($LASTEXITCODE -ne 0) { throw "Compilation failed with exit code $LASTEXITCODE" }
"Built $output"
