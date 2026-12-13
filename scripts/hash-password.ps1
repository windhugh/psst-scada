param(
    [string]$Password,
    [int]$Iterations = 100000
)

$ErrorActionPreference = "Stop"

if (-not $Password) {
    $secure = Read-Host "请输入要生成哈希的口令" -AsSecureString
    $bstr = [Runtime.InteropServices.Marshal]::SecureStringToBSTR($secure)
    try {
        $Password = [Runtime.InteropServices.Marshal]::PtrToStringBSTR($bstr)
    } finally {
        [Runtime.InteropServices.Marshal]::ZeroFreeBSTR($bstr)
    }
}

if (-not $Password) {
    throw "口令不能为空"
}

$salt = New-Object byte[] 16
$rng = [Security.Cryptography.RandomNumberGenerator]::Create()
$rng.GetBytes($salt)

$kdf = New-Object Security.Cryptography.Rfc2898DeriveBytes(
    $Password, $salt, $Iterations, [Security.Cryptography.HashAlgorithmName]::SHA256)
$key = $kdf.GetBytes(32)

$hash = "pbkdf2-sha256`$$Iterations`$" +
    [Convert]::ToBase64String($salt) + "`$" +
    [Convert]::ToBase64String($key)

Write-Output $hash
Write-Host ""
Write-Host "将下面的 passwordHash 写入 config/master/users.json（以及 config/users.json）：" -ForegroundColor Cyan
Write-Host $hash
