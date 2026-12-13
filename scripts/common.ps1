# 公共工具路径解析：供构建、打包脚本复用
# 优先使用环境变量，其次常见安装目录，最后自动探测
#   PSST_QT_DIR    Qt mingw_64 目录，例如 C:\Qt\6.8.3\mingw_64
#   PSST_MINGW_DIR MinGW 工具链目录，例如 C:\Qt\Tools\mingw1310_64
#   PSST_NODE_DIR  Node.js 安装目录，例如 C:\Program Files\nodejs

function Find-ExistingDir {
    param([string[]]$Candidates)
    foreach ($c in $Candidates) {
        if ($c -and (Test-Path $c)) {
            return (Resolve-Path $c).Path
        }
    }
    return $null
}

$QtDir = Find-ExistingDir @(
    $env:PSST_QT_DIR,
    'C:\Qt\6.8.3\mingw_64',
    'C:\Qt\6.8.2\mingw_64'
)

if (-not $QtDir -and (Test-Path 'C:\Qt')) {
    $QtDir = Get-ChildItem 'C:\Qt' -Directory -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -match '^6\.' } |
        Sort-Object Name -Descending |
        ForEach-Object { Join-Path $_.FullName 'mingw_64' } |
        Where-Object { Test-Path $_ } |
        Select-Object -First 1
}

if (-not $QtDir) {
    throw "未找到 Qt mingw_64。请安装 Qt 6.8+（含 HttpServer、WebSockets），或设置环境变量 PSST_QT_DIR。"
}

$QtRoot = Split-Path -Parent (Split-Path -Parent $QtDir)
$MingwDir = Find-ExistingDir @(
    $env:PSST_MINGW_DIR,
    (Join-Path $QtRoot 'Tools\mingw1310_64'),
    (Join-Path $QtRoot 'Tools\mingw1120_64')
)

if (-not $MingwDir -and (Test-Path (Join-Path $QtRoot 'Tools'))) {
    $MingwDir = Get-ChildItem (Join-Path $QtRoot 'Tools') -Directory -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -like 'mingw*_64' } |
        Sort-Object Name -Descending |
        Select-Object -First 1 -ExpandProperty FullName
}

$NodeDir = Find-ExistingDir @(
    $env:PSST_NODE_DIR,
    (Join-Path $env:USERPROFILE 'tools\node'),
    (Join-Path $env:USERPROFILE '.cache\node20\node-v20.19.0-win-x64'),
    'C:\Program Files\nodejs',
    (Join-Path $env:ProgramFiles 'nodejs'),
    (Join-Path $env:LOCALAPPDATA 'Programs\nodejs')
)

if (-not $NodeDir) {
    $npmCmd = Get-Command npm.cmd -ErrorAction SilentlyContinue
    if ($npmCmd) {
        $NodeDir = Split-Path -Parent $npmCmd.Source
    }
}

# 拼接 PATH：Qt / MinGW / Node 优先
$pathParts = @()
foreach ($p in @($MingwDir, $QtDir, $NodeDir)) {
    if ($p) {
        $bin = Join-Path $p 'bin'
        if (Test-Path $bin) { $pathParts += $bin } elseif (Test-Path $p) { $pathParts += $p }
    }
}
$env:Path = ($pathParts -join ';') + ';' + $env:Path
