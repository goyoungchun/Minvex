param(
    [Parameter(Mandatory)]
    [string]$Destination
)

$ErrorActionPreference = 'Stop'
$metadata = (Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot '../third_party/versions.json') | ConvertFrom-Json -AsHashtable).mujoco
if ($IsMacOS -and (uname -m) -eq 'arm64') { $platform = 'macos-universal2.dmg' }
elseif ($IsWindows -and [Environment]::Is64BitProcess -and $env:PROCESSOR_ARCHITECTURE -eq 'AMD64') { $platform = 'windows-x86_64.zip' }
else { throw 'MuJoCo SDK preparation requires Windows x64 or Apple Silicon macOS.' }

$destinationPath = (New-Item -ItemType Directory -Path $Destination -Force).FullName
$file = "mujoco-$($metadata.version)-$platform"
$archive = Join-Path $destinationPath $file
$root = Join-Path $destinationPath 'sdk'
$expected = $metadata.sha256[$file]
if (!$expected) { throw "Missing SHA-256 for $file." }
$url = $metadata.source.Replace('/releases/tag/', '/releases/download/') + "/$file"
if (!(Test-Path -LiteralPath $archive) -or (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $expected) {
    Invoke-WebRequest -Uri $url -OutFile $archive
}
if ((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $expected) {
    throw "MuJoCo archive checksum mismatch for $file."
}

New-Item -ItemType Directory -Path $root -Force | Out-Null
if ($IsMacOS) {
    if (!(Test-Path -LiteralPath (Join-Path $root 'mujoco.framework'))) {
        & hdiutil attach -readonly -nobrowse -mountpoint $root $archive | Out-Host
        if ($LASTEXITCODE -ne 0) { throw 'Mounting the MuJoCo disk image failed.' }
    }
    $header = Join-Path $root 'mujoco.framework/Headers/mujoco.h'
} else {
    Expand-Archive -LiteralPath $archive -DestinationPath $root -Force
    $header = Join-Path $root 'include/mujoco/mujoco.h'
}
if (!(Test-Path -LiteralPath $header -PathType Leaf)) { throw "Missing MuJoCo C header at $header." }
if ($env:GITHUB_ENV) { "MINVEX_MUJOCO_ROOT=$root" >> $env:GITHUB_ENV }
$root
