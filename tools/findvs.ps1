# Print the Visual Studio install path that has the MSVC x64 toolset (empty if none).
$vw = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vw)) { exit 1 }
$p = & $vw -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $p) { exit 1 }
Write-Output ($p | Select-Object -First 1)
