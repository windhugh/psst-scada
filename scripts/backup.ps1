param(
    [string]$Root = (Split-Path -Parent $PSScriptRoot),
    [string]$OutDir = "",
    [switch]$IncludeConfig
)

$ErrorActionPreference = "Stop"

if (-not $OutDir) {
    $OutDir = Join-Path $Root 'backup'
}
New-Item -ItemType Directory -Path $OutDir -Force | Out-Null

$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$work = Join-Path $env:TEMP "psst-backup-$stamp"
New-Item -ItemType Directory -Path $work -Force | Out-Null

try {
    $dataDir = Join-Path $Root 'data'
    if (Test-Path $dataDir) {
        Copy-Item $dataDir (Join-Path $work 'data') -Recurse -Force
    } else {
        Write-Warning "未找到数据目录：$dataDir"
    }

    if ($IncludeConfig) {
        $configDir = Join-Path $Root 'config'
        if (Test-Path $configDir) {
            Copy-Item $configDir (Join-Path $work 'config') -Recurse -Force
        }
    }

    $zip = Join-Path $OutDir "psst-backup-$stamp.zip"
    Compress-Archive -Path (Join-Path $work '*') -DestinationPath $zip -Force
    Write-Host "备份完成: $zip"
    Write-Host "提示：备份前应先停止 psst-master / psst-fep / psst-sim，避免 SQLite 写入不一致。"
} finally {
    Remove-Item $work -Recurse -Force -ErrorAction SilentlyContinue
}
