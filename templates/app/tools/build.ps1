# Builds the app with LoopUI's build script, which finds LLVM, CMake, Ninja and the Windows SDK.
param(
    [ValidateSet('AMD64', 'x64', 'ARM64')]
    [string]$Architecture = 'x64',

    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Debug',

    # Configures even when the build tree already is, then stops.
    [switch]$ConfigureOnly,

    # Builds only these targets instead of everything.
    [string[]]$Target,

    # Runs the tests with CTest after building.
    [switch]$Test,

    # Links the harness into Release builds, so the loopui CLI can drive them; see LoopUI's
    # tools/build.ps1.
    [switch]$ReleaseHarness
)

$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
$loopui = Join-Path $root 'extern\loopui\tools\build.ps1'
if (-not (Test-Path -LiteralPath $loopui -PathType Leaf)) {
    throw 'extern/loopui is missing. Run: git submodule update --init'
}
& $loopui -SourceDirectory $root @PSBoundParameters
# LoopUI's script exits with the code of the step that failed.
exit $LASTEXITCODE
