# PowerShell entry point retained for developers and existing automation.
# The authoritative layering rules live in the cross-platform CMake script.

param([string]$RepoRoot = (Join-Path $PSScriptRoot '..'))

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath $RepoRoot).Path
$cmake = Get-Command cmake -ErrorAction SilentlyContinue
if (-not $cmake) {
    $candidates = @(
        (Join-Path $env:ProgramFiles 'CMake\bin\cmake.exe')
    )
    $candidates += Get-ChildItem `
        (Join-Path $env:ProgramFiles 'Microsoft Visual Studio\*\*\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe') `
        -File -ErrorAction SilentlyContinue | Sort-Object FullName -Descending | ForEach-Object FullName
    $cmakePath = $candidates | Where-Object {
        $_ -and (Test-Path -LiteralPath $_ -PathType Leaf)
    } | Select-Object -First 1
    if (-not $cmakePath) {
        throw 'Could not find CMake.'
    }
} else {
    $cmakePath = $cmake.Source
}

& $cmakePath "-DLOOPUI_REPO_ROOT=$root" -P (Join-Path $PSScriptRoot 'check_layering.cmake')
exit $LASTEXITCODE
