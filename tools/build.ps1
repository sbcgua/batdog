[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$projectRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$toolchain = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'toolchain.json') -Raw | ConvertFrom-Json
$lockPath = Join-Path $PSScriptRoot 'idf-image.lock.json'
$buildDirectory = Join-Path $projectRoot "build\$($toolchain.board)"
New-Item -ItemType Directory -Path $buildDirectory -Force | Out-Null
$logPath = Join-Path $buildDirectory 'build.log'
"Build started: $([DateTimeOffset]::Now.ToString('o'))" | Tee-Object -FilePath $logPath | Out-Host
Write-Host "Saving build output to $logPath"

function Invoke-BuildCommand {
    param([string[]]$Arguments)
    # Windows PowerShell 5.1 represents redirected native stderr as ErrorRecord.
    # Keep streaming it and check the native exit code explicitly instead.
    $ErrorActionPreference = 'Continue'
    $PSNativeCommandUseErrorActionPreference = $false
    & wslc @Arguments 2>&1 | ForEach-Object { $_.ToString() }
    if ($LASTEXITCODE -ne 0) {
        throw "wslc $($Arguments[0]) failed with exit code $LASTEXITCODE."
    }
}

function Invoke-Build {
    if (-not (Get-Command wslc -ErrorAction SilentlyContinue)) {
        throw 'wslc is unavailable. Install/update WSL, then reopen your Windows terminal.'
    }

    if (-not (Test-Path -LiteralPath $lockPath)) {
        Write-Output "Pulling $($toolchain.image_tag) and recording its immutable registry digest..."
        Invoke-BuildCommand -Arguments @('pull', $toolchain.image_tag)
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
        Write-Output 'Saved tools/idf-image.lock.json. Commit this file to reproduce the same container image.'
    }

    $imageLock = Get-Content -LiteralPath $lockPath -Raw | ConvertFrom-Json
    if ($imageLock.idf_version -ne $toolchain.idf_version -or
        $imageLock.image -notmatch '(^|/)espressif/idf@sha256:[0-9a-f]{64}$') {
        throw 'The image lock does not match toolchain.json. Review both files before changing the toolchain.'
    }
    Write-Output "Building $($toolchain.board) with $($imageLock.image)"
    $containerArguments = @(
        'run', '--rm',
        '--mount', "type=bind,source=$projectRoot,target=/project",
        '--workdir', '/project',
        '--env', "IDF_TARGET=$($toolchain.target)",
        $imageLock.image,
        'python', '/project/tools/container_build.py'
    )
    Invoke-BuildCommand -Arguments $containerArguments
    if (-not (Test-Path -LiteralPath (Join-Path $buildDirectory 'flasher_args.json'))) {
        throw 'Container exited successfully but Windows cannot see the expected build artifacts.'
    }
    Write-Output "Build complete: build/$($toolchain.board). Flashing has not been started."
}

try {
    Invoke-Build 2>&1 | ForEach-Object { $_.ToString() } |
        Tee-Object -FilePath $logPath -Append | Out-Host
} catch {
    $failure = "Build failed: $($_.Exception.Message)`nFull output: $logPath"
    $failure | Tee-Object -FilePath $logPath -Append | Out-Host
    throw
}
