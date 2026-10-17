[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$projectRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$toolchain = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'toolchain.json') -Raw | ConvertFrom-Json
$lockPath = Join-Path $PSScriptRoot 'idf-image.lock.json'

if (-not (Get-Command wslc -ErrorAction SilentlyContinue)) {
    throw 'wslc is unavailable. Install/update WSL, then reopen your Windows terminal.'
}

if (-not (Test-Path -LiteralPath $lockPath)) {
    Write-Host "Pulling $($toolchain.image_tag) and recording its immutable registry digest..."
    & wslc pull $toolchain.image_tag
    if ($LASTEXITCODE -ne 0) { throw 'Container pull failed. Test wslc run --rm hello-world in this terminal.' }
    $inspectionText = & wslc image inspect $toolchain.image_tag
    if ($LASTEXITCODE -ne 0) { throw 'Cannot inspect the ESP-IDF image.' }
    $inspection = ($inspectionText -join "`n") | ConvertFrom-Json
    $digests = @($inspection | ForEach-Object { $_.RepoDigests })
    $image = $digests | Where-Object { $_ -match '(^|/)espressif/idf@sha256:[0-9a-f]{64}$' } | Select-Object -First 1
    if (-not $image) {
        throw 'Image inspection did not return an espressif/idf registry digest. No floating-tag build was started.'
    }
    [ordered]@{ idf_version = $toolchain.idf_version; image = $image } |
        ConvertTo-Json | Set-Content -LiteralPath $lockPath -Encoding Ascii
    Write-Host 'Saved tools/idf-image.lock.json. Commit this file to reproduce the same container image.'
}

$imageLock = Get-Content -LiteralPath $lockPath -Raw | ConvertFrom-Json
if ($imageLock.idf_version -ne $toolchain.idf_version -or
    $imageLock.image -notmatch '(^|/)espressif/idf@sha256:[0-9a-f]{64}$') {
    throw 'The image lock does not match toolchain.json. Review both files before changing the toolchain.'
}
Write-Host "Building $($toolchain.board) with $($imageLock.image)"
$containerArguments = @(
    'run', '--rm',
    '--mount', "type=bind,source=$projectRoot,target=/project",
    '--workdir', '/project',
    '--env', "IDF_TARGET=$($toolchain.target)",
    $imageLock.image,
    'python', '/project/tools/container_build.py'
)
& wslc @containerArguments
if ($LASTEXITCODE -ne 0) { throw 'ESP-IDF build failed; see container output above.' }
if (-not (Test-Path -LiteralPath (Join-Path $projectRoot 'build\ttgo-t8\flasher_args.json'))) {
    throw 'Container exited successfully but Windows cannot see the expected build artifacts.'
}
Write-Host 'Build complete: build/ttgo-t8. Flashing has not been started.'
