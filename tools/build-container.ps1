[CmdletBinding()]
param(
    [ValidateSet('Start', 'Stop', 'Status', 'Remove', 'Probe', 'Build', 'PrepareAgent', 'AuthorizeAgent')]
    [string]$Action = 'Start',
    [ValidateRange(1024, 65535)]
    [int]$Port = 2222
)

$ErrorActionPreference = 'Stop'
$pythonPath = Join-Path $PSScriptRoot '../.tools/venv/Scripts/python.exe'
if (-not (Test-Path -LiteralPath $pythonPath)) {
    throw 'Run tools/setup-host.ps1 first to create the isolated host Python environment.'
}
& $pythonPath (Join-Path $PSScriptRoot 'ssh_builder.py') $Action.ToLowerInvariant() --port $Port
exit $LASTEXITCODE
