# Fetches AMD's signed FidelityFX runtime DLLs (FSR upscaling and frame generation)
# from the official FidelityFX SDK signedbin folder into a destination directory,
# checking each file against its pinned SHA-256. Also saves AMD's license beside them.
param(
    [string]$Destination = (Join-Path (Get-Location) 'fsr'),
    [string]$Tag = 'v2.4.0'
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$base = "https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/$Tag/Kits/FidelityFX"

# AMD FidelityFX SDK v2.4.0 signedbin hashes.
$files = [ordered]@{
    'amd_fidelityfx_loader_dx12.dll'          = 'E2191D3C0828BE45EB8AFFD4E3EC0378F2293ADC345B772A7170EDCF3B021ECB'
    'amd_fidelityfx_upscaler_dx12.dll'        = 'AAD4FCCCCB29084A655F9A4F9F613BD22C8C03FB4A0F8840148CC6543B4CCACE'
    'amd_fidelityfx_framegeneration_dx12.dll' = 'E6843252F58B0341A0D80F6A20BC0D840643EE95BC48C22CAC08745344577BB6'
}

function Get-Sha256Hex([string]$Path) {
    $sha = [System.Security.Cryptography.SHA256]::Create()
    try {
        $stream = [System.IO.File]::OpenRead($Path)
        try {
            return (($sha.ComputeHash($stream) | ForEach-Object { $_.ToString('X2') }) -join '')
        } finally {
            $stream.Dispose()
        }
    } finally {
        $sha.Dispose()
    }
}

New-Item -ItemType Directory -Force -Path $Destination | Out-Null

foreach ($name in $files.Keys) {
    $target = Join-Path $Destination $name
    $expected = $files[$name]
    if ((Test-Path -LiteralPath $target -PathType Leaf) -and
        ((Get-Sha256Hex $target) -eq $expected)) {
        Write-Host "  $name (already present)"
        continue
    }
    $part = "$target.part"
    Remove-Item -LiteralPath $part -Force -ErrorAction SilentlyContinue
    Invoke-WebRequest -Uri "$base/signedbin/$name" -OutFile $part -UseBasicParsing
    $actual = Get-Sha256Hex $part
    if ($actual -ne $expected) {
        Remove-Item -LiteralPath $part -Force -ErrorAction SilentlyContinue
        throw "$name SHA-256 is $actual, expected $expected; refusing to keep it"
    }
    Move-Item -LiteralPath $part -Destination $target -Force
    $size = (Get-Item -LiteralPath $target).Length
    Write-Host ("  {0}  {1:N1} MB" -f $name, ($size / 1MB))
}

$licenseTarget = Join-Path $Destination 'amd-fidelityfx-license.md'
$licensePart = "$licenseTarget.part"
Remove-Item -LiteralPath $licensePart -Force -ErrorAction SilentlyContinue
Invoke-WebRequest -Uri "$base/docs/license.md" -OutFile $licensePart -UseBasicParsing
$licenseText = Get-Content -LiteralPath $licensePart -Raw
if ($licenseText -notmatch 'REDISTRIBUTION') {
    Remove-Item -LiteralPath $licensePart -Force -ErrorAction SilentlyContinue
    throw 'AMD FidelityFX license text looks invalid; refusing to keep it'
}
Move-Item -LiteralPath $licensePart -Destination $licenseTarget -Force
Write-Host "  license: $licenseTarget"
