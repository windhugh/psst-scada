param(
    [Parameter(Mandatory = $true)][string]$BackupFile,
    [string]$Root = (Split-Path -Parent $PSScriptRoot),
    [switch]$IncludeConfig,
    [switch]$Force
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path $BackupFile)) {
    throw "备份文件不存在: $BackupFile"
}

if (-not $Force) {
    $answer = Read-Host "恢复会覆盖现有 data（以及可选 config）目录，是否继续？(y/N)"
    if ($answer -notin @('y', 'Y', 'yes', 'YES')) {
        Write-Host "已取消"
        return
    }
}

$work = Join-Path $env:TEMP ("psst-restore-" + (Get-Date -Format 'yyyyMMdd-HHmmss'))
New-Item -ItemType Directory -Path $work -Force | Out-Null

try {
    Expand-Archive -Path $BackupFile -DestinationPath $work -Force

    $srcData = Join-Path $work 'data'
    if (Test-Path $srcData) {
        $dstData = Join-Path $Root 'data'
        if (Test-Path $dstData) { Remove-Item $dstData -Recurse -Force }
        Copy-Item $srcData $dstData -Recurse -Force
        Write-Host "已恢复数据目录: $dstData"
    }

    if ($IncludeConfig) {
        $srcCfg = Join-Path $work 'config'
        if (Test-Path $srcCfg) {
            $dstCfg = Join-Path $Root 'config'
            if (Test-Path $dstCfg) { Remove-Item $dstCfg -Recurse -Force }
            Copy-Item $srcCfg $dstCfg -Recurse -Force
            Write-Host "已恢复配置目录: $dstCfg"
        }
    }

    Write-Host "恢复完成。请启动进程验证。"
} finally {
    Remove-Item $work -Recurse -Force -ErrorAction SilentlyContinue
}
