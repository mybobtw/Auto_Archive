# 產生 version.h：預設版本號為時間戳記 YYYYMMDD_HHMMSS
$d = Get-Date
$s = $d.ToString('yyyyMMdd_HHmmss')
$lines = @(
    "#define APP_VERSION_STR `"$s`"",
    "#define VER_A $($d.Year)",
    "#define VER_B $([int]$d.ToString('MMdd'))",
    "#define VER_C $([int]$d.ToString('HHmm'))",
    "#define VER_D $($d.Second)"
)
Set-Content -Path (Join-Path $PSScriptRoot '..\version.h') -Value $lines -Encoding ascii
Write-Host "version = $s"
