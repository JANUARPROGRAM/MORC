# Pemasang MORC untuk Windows (PowerShell).
#   irm https://raw.githubusercontent.com/JANUARPROGRAM/Morc/main/install.ps1 | iex
# Variabel opsional: $env:MORC_VERSION (mis. v0.7.0; default latest), $env:MORC_INSTALL_DIR
$ErrorActionPreference = 'Stop'
$repo = 'JANUARPROGRAM/Morc'
$ver = $env:MORC_VERSION
if (-not $ver) { $ver = 'latest' }
$asset = 'morc-windows-x86_64.exe'
if ($env:MORC_BASE_URL) { $base = $env:MORC_BASE_URL }
elseif ($ver -eq 'latest') { $base = "https://github.com/$repo/releases/latest/download" }
else { $base = "https://github.com/$repo/releases/download/$ver" }

$dir = $env:MORC_INSTALL_DIR
if (-not $dir) { $dir = Join-Path $env:LOCALAPPDATA 'Programs\Morc' }
New-Item -ItemType Directory -Force -Path $dir | Out-Null
$tmp = Join-Path $env:TEMP ("morc-" + [guid]::NewGuid().ToString() + ".exe")

Write-Host "Mengunduh $asset ($ver) ..."
Invoke-WebRequest -Uri "$base/$asset" -OutFile $tmp -UseBasicParsing

try {
    $sums = (Invoke-WebRequest -Uri "$base/SHA256SUMS" -UseBasicParsing).Content
    $line = ($sums -split "`n") | Where-Object { $_ -match [regex]::Escape($asset) } | Select-Object -First 1
    if (-not $line) { throw "$asset tidak tercantum di SHA256SUMS" }
    $want = ($line -split '\s+')[0].ToLower()
    $got = (Get-FileHash -Algorithm SHA256 -Path $tmp).Hash.ToLower()
    if ($want -ne $got) { Remove-Item $tmp -Force; throw "checksum TIDAK cocok (diharapkan $want, didapat $got) - dibatalkan" }
    Write-Host "Checksum SHA-256 cocok."
} catch {
    if ($_.Exception.Message -like '*TIDAK cocok*' -or $_.Exception.Message -like '*tidak tercantum*') { throw }
    Write-Host "peringatan: verifikasi checksum dilewati ($($_.Exception.Message))"
}

$target = Join-Path $dir 'morc.exe'
Move-Item -Force -Path $tmp -Destination $target

$userPath = [Environment]::GetEnvironmentVariable('Path', 'User')
if (-not $userPath) { $userPath = '' }
if (($userPath -split ';') -notcontains $dir) {
    [Environment]::SetEnvironmentVariable('Path', ($userPath.TrimEnd(';') + ';' + $dir), 'User')
    Write-Host "Folder $dir ditambahkan ke PATH pengguna. Buka terminal baru agar berlaku."
}
Write-Host "Terpasang: $target"
& $target --version
