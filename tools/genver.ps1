# Generate version.h. Default version is a timestamp: YYYYMMDD_HHMMSS.
$d = Get-Date
$s = $d.ToString('yyyyMMdd_HHmmss')
$text = @(
    "#define APP_VERSION_STR `"$s`"",
    "#define VER_A $($d.Year)",
    "#define VER_B $([int]$d.ToString('MMdd'))",
    "#define VER_C $([int]$d.ToString('HHmm'))",
    "#define VER_D $($d.Second)"
) -join "`r`n"
$path = Join-Path $PSScriptRoot '..\version.h'
# The file can be locked for a moment by scanners/indexers, so retry.
for ($i = 1; $i -le 10; $i++) {
    try { [System.IO.File]::WriteAllText($path, $text + "`r`n", [System.Text.Encoding]::ASCII); Write-Host "version = $s"; exit 0 }
    catch { Start-Sleep -Milliseconds 300 }
}
Write-Error "cannot write $path"
exit 1
