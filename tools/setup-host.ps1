[CmdletBinding()]
param([string]$Python = 'python')

$ErrorActionPreference = 'Stop'
$projectRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$environmentPath = Join-Path $projectRoot '.tools\venv'
$pythonPath = Join-Path $environmentPath 'Scripts\python.exe'
$lockPath = Join-Path $PSScriptRoot 'host-requirements.lock.txt'

if (-not (Test-Path -LiteralPath $pythonPath)) {
    & $Python -m venv $environmentPath
    if ($LASTEXITCODE -ne 0) { throw 'Cannot create the isolated host Python environment.' }
}
$requirementsPath = Join-Path $PSScriptRoot 'requirements.txt'
if (Test-Path -LiteralPath $lockPath) { $requirementsPath = $lockPath }
& $pythonPath -m pip install --disable-pip-version-check -r $requirementsPath
if ($LASTEXITCODE -ne 0) { throw 'Host dependency installation failed. Use a supported Python 3.10+ interpreter with network access.' }
if (-not (Test-Path -LiteralPath $lockPath)) {
    $resolvedPackages = & $pythonPath -m pip freeze
    if ($LASTEXITCODE -ne 0) { throw 'Could not record the installed host dependencies.' }
    $resolvedPackages | Set-Content -LiteralPath $lockPath -Encoding Ascii
    Write-Host 'Saved tools/host-requirements.lock.txt. Commit it after validating this environment.'
}
& $pythonPath -m esptool version
if ($LASTEXITCODE -ne 0) { throw 'esptool installation could not be verified.' }
Write-Host "Host tools ready: $pythonPath (no environment activation required)"
