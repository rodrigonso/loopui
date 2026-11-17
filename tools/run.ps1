param(
    [ValidateSet('AMD64', 'x64', 'ARM64')]
    [string]$Architecture = 'x64',

    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Debug',

    # Run whatever was built last instead of building first.
    [switch]$NoBuild,

    [Parameter(ValueFromRemainingArguments = $true)]
    [string[]]$AppArguments
)

# Build the Gallery and run it. The build is incremental: build.ps1 configures once and Ninja
# rebuilds only what changed, so this is the inner loop for working on the framework.

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if ($env:OS -ne 'Windows_NT') {
    throw 'Gallery can only be run on Windows.'
}

$architectureName = if ($Architecture -eq 'AMD64') { 'x64' } else { $Architecture.ToLower() }
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path

if (-not $NoBuild) {
    & (Join-Path $PSScriptRoot 'build.ps1') -Architecture $Architecture -Configuration $Configuration
    if ($LASTEXITCODE -ne 0) { throw "Build failed with exit code $LASTEXITCODE." }
}

$executable = Join-Path $repoRoot "build\cmake\windows-$architectureName\examples\Gallery\$Configuration\Gallery.exe"
if (-not (Test-Path -LiteralPath $executable -PathType Leaf)) {
    $hint = if ($NoBuild) { ' Drop -NoBuild to build it first.' } else { '' }
    throw "Gallery was not built: $executable.$hint"
}

Write-Host "Running:    $executable"

# Start-Process rather than the call operator: Gallery is a GUI-subsystem binary, which
# PowerShell does not wait on, and -Wait is what makes this script block until the window
# closes so Ctrl+C and the exit code both behave.
$startArguments = @{
    FilePath = $executable
    Wait     = $true
    PassThru = $true
}
if ($AppArguments) { $startArguments.ArgumentList = $AppArguments }

$process = Start-Process @startArguments
if ($process.ExitCode -ne 0) {
    Write-Host "Gallery exited with code $($process.ExitCode)."
}
exit $process.ExitCode
