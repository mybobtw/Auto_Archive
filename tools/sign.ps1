# Sign an exe with the code-signing certificate (SHA256). Exit code != 0 if no certificate / signtool.
param([Parameter(Mandatory = $true)][string]$File)
$Subject = 'CN=AutoArchive Self-Signed'
$c = Get-ChildItem Cert:\CurrentUser\My | Where-Object { $_.Subject -eq $Subject } | Select-Object -First 1
if (-not $c) { Write-Warning "Certificate $Subject not found. Run tools\make-cert.ps1 first."; exit 2 }
$kit = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10\bin'
$st = Get-ChildItem $kit -Recurse -Filter signtool.exe -ErrorAction SilentlyContinue |
    Where-Object { $_.FullName -match '\\x64\\' } | Sort-Object FullName -Descending | Select-Object -First 1
if (-not $st) { Write-Warning 'signtool.exe not found (install the Windows SDK).'; exit 3 }
& $st.FullName sign /fd SHA256 /sha1 $c.Thumbprint /d 'AutoArchive' $File
exit $LASTEXITCODE
