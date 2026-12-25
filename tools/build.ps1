param(
    [ValidateSet('AMD64', 'x64', 'ARM64')]
    [string]$Architecture = 'x64',

    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Debug',

    [string]$SourceDirectory,

    [switch]$ConfigureOnly,

    [string[]]$Target,

    [switch]$Test,

    [switch]$KeepGoing,

    [switch]$HotReload,

    [string]$TestFilter,

    [string]$Cli
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if ($ConfigureOnly -and $Test) {
    throw '-Test needs a build; it cannot be combined with -ConfigureOnly.'
}
if ($Target -and ($ConfigureOnly -or $Test)) {
    throw '-Target builds part of the tree; it cannot be combined with -ConfigureOnly or -Test.'
}
if ($TestFilter -and -not $Test) {
    throw '-TestFilter requires -Test.'
}
if ($HotReload -and $Configuration -eq 'Release') {
    throw '-HotReload is supported for Debug builds only.'
}

$architectureName = if ($Architecture -eq 'AMD64') { 'x64' } else { $Architecture.ToLower() }
$targetArchitecture = if ($architectureName -eq 'x64') { 'AMD64' } else { 'ARM64' }

if ($env:OS -ne 'Windows_NT') {
    throw 'LoopUI can only be built on Windows.'
}

$frameworkRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$sourceRoot = if ($SourceDirectory) {
    if (-not (Test-Path -LiteralPath $SourceDirectory -PathType Container)) {
        throw "Source directory does not exist: $SourceDirectory"
    }
    (Resolve-Path -LiteralPath $SourceDirectory).Path
} else {
    $frameworkRoot
}

if (-not (Test-Path -LiteralPath (Join-Path $sourceRoot 'CMakeLists.txt') -PathType Leaf)) {
    throw "Source directory does not contain CMakeLists.txt: $sourceRoot"
}

function Get-FirstFile {
    param([string[]]$Candidates, [string]$Description)

    foreach ($candidate in $Candidates) {
        if ($candidate -and (Test-Path -LiteralPath $candidate -PathType Leaf)) {
            return (Resolve-Path -LiteralPath $candidate).Path
        }
    }
    throw "Could not find $Description."
}

function Get-VersionDirectories {
    param([string[]]$Roots)

    $results = foreach ($root in $Roots) {
        if (-not $root -or -not (Test-Path -LiteralPath $root -PathType Container)) {
            continue
        }
        Get-ChildItem -LiteralPath $root -Directory | Where-Object {
            $_.Name -match '^\d+\.\d+(\.\d+){0,2}$'
        }
    }
    return $results | Sort-Object { [version]$_.Name } -Descending
}

$programFilesX86 = ${env:ProgramFiles(x86)}
$cmakeCandidates = @()
if ($env:LOOPUI_CMAKE) { $cmakeCandidates += $env:LOOPUI_CMAKE }
$cmakeCandidates += Join-Path $env:ProgramFiles 'CMake\bin\cmake.exe'
$cmakeCandidates += Get-ChildItem `
    (Join-Path $env:ProgramFiles 'Microsoft Visual Studio\*\*\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe') `
    -File -ErrorAction SilentlyContinue | Sort-Object FullName -Descending | ForEach-Object FullName
$cmakeCommand = Get-Command cmake.exe -ErrorAction SilentlyContinue
if ($cmakeCommand) { $cmakeCandidates += $cmakeCommand.Source }
$cmake = Get-FirstFile $cmakeCandidates 'CMake'

$ninjaCandidates = @()
if ($env:LOOPUI_NINJA) { $ninjaCandidates += $env:LOOPUI_NINJA }
$ninjaCandidates += Join-Path $env:ProgramFiles 'Ninja\ninja.exe'
$ninjaCandidates += Get-ChildItem `
    (Join-Path $env:ProgramFiles 'Microsoft Visual Studio\*\*\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe') `
    -File -ErrorAction SilentlyContinue | Sort-Object FullName -Descending | ForEach-Object FullName
$ninjaCommand = Get-Command ninja.exe -ErrorAction SilentlyContinue
if ($ninjaCommand) { $ninjaCandidates += $ninjaCommand.Source }
$ninja = Get-FirstFile $ninjaCandidates 'Ninja'

$sdkRoot = $null
if ($env:LOOPUI_WINDOWS_SDK_ROOT) {
    $sdkRoot = $env:LOOPUI_WINDOWS_SDK_ROOT
} else {
    $installedRoots = Get-ItemProperty `
        'HKLM:\SOFTWARE\Microsoft\Windows Kits\Installed Roots' -ErrorAction SilentlyContinue
    if ($installedRoots -and $installedRoots.KitsRoot10) {
        $sdkRoot = $installedRoots.KitsRoot10
    } elseif ($programFilesX86) {
        $sdkRoot = Join-Path $programFilesX86 'Windows Kits\10'
    }
}
if (-not $sdkRoot -or -not (Test-Path -LiteralPath $sdkRoot -PathType Container)) {
    throw 'Could not find the Windows 10/11 SDK.'
}
$sdkRoot = (Resolve-Path -LiteralPath $sdkRoot).Path

$sdkVersion = Get-VersionDirectories @(Join-Path $sdkRoot 'Include') | Where-Object {
    $version = $_.Name
    (Test-Path -LiteralPath (Join-Path $sdkRoot "Lib\$version\ucrt\$architectureName")) -and
    (Test-Path -LiteralPath (Join-Path $sdkRoot "Lib\$version\um\$architectureName")) -and
    (Test-Path -LiteralPath (Join-Path $sdkRoot "bin\$version\x64\fxc.exe") -PathType Leaf)
} | Select-Object -First 1
if (-not $sdkVersion) {
    throw "Could not find a Windows SDK with $targetArchitecture libraries and host-x64 fxc."
}
$sdkVersion = $sdkVersion.Name

$msvcRoots = @()
if ($env:LOOPUI_MSVC_ROOT) {
    $msvcRoots += $env:LOOPUI_MSVC_ROOT
} else {
    $msvcParents = Get-ChildItem `
        (Join-Path $env:ProgramFiles 'Microsoft Visual Studio\*\*\VC\Tools\MSVC') `
        -Directory -ErrorAction SilentlyContinue | ForEach-Object FullName
    $msvcRoots += Get-VersionDirectories $msvcParents |
        Sort-Object { [version]$_.Name } -Descending |
        ForEach-Object FullName
}

$targetLibDirectory = $architectureName
$msvcRoot = $msvcRoots | Where-Object {
    (Test-Path -LiteralPath (Join-Path $_ 'include\vector') -PathType Leaf) -and
    (Test-Path -LiteralPath (Join-Path $_ "lib\$targetLibDirectory") -PathType Container)
} | Select-Object -First 1
if (-not $msvcRoot) {
    throw "Could not find an MSVC STL/vcruntime provider with $targetArchitecture libraries."
}
$msvcRoot = (Resolve-Path -LiteralPath $msvcRoot).Path

$sdkIncludeRoot = Join-Path $sdkRoot "Include\$sdkVersion"
$includeDirectories = @(
    (Join-Path $msvcRoot 'include'),
    (Join-Path $sdkIncludeRoot 'ucrt'),
    (Join-Path $sdkIncludeRoot 'shared'),
    (Join-Path $sdkIncludeRoot 'um'),
    (Join-Path $sdkIncludeRoot 'winrt'),
    (Join-Path $sdkIncludeRoot 'cppwinrt')
) | Where-Object { Test-Path -LiteralPath $_ -PathType Container }

$libDirectories = @(
    (Join-Path $msvcRoot "lib\$targetLibDirectory"),
    (Join-Path $sdkRoot "Lib\$sdkVersion\ucrt\$targetLibDirectory"),
    (Join-Path $sdkRoot "Lib\$sdkVersion\um\$targetLibDirectory")
)

$pathDirectories = @(
    (Join-Path $sdkRoot "bin\$sdkVersion\x64"),
    (Join-Path $msvcRoot "bin\Hostx64\$targetLibDirectory")
)
$env:PATH = (($pathDirectories + $env:PATH) -join [IO.Path]::PathSeparator)
$env:INCLUDE = $includeDirectories -join [IO.Path]::PathSeparator
$env:LIB = $libDirectories -join [IO.Path]::PathSeparator

$configurePreset = "windows-$architectureName"
$buildRoot = Join-Path $sourceRoot "build\cmake\$configurePreset"

if (-not $Target) {
    Write-Host "CMake:      $cmake"
    Write-Host "Ninja:      $ninja"
    Write-Host "Windows SDK: $sdkVersion ($sdkRoot)"
    Write-Host "MSVC STL:   $msvcRoot"
    Write-Host "Target:     $targetArchitecture $Configuration"
    Write-Host "Source:     $sourceRoot"
}

function Stop-OnFailure {
    param([string]$Step)

    if ($LASTEXITCODE -ne 0) {
        Write-Host "$Step failed with exit code $LASTEXITCODE."
        exit $LASTEXITCODE
    }
}

$buildFile = Join-Path $buildRoot "build-$Configuration.ninja"
$configured = Test-Path -LiteralPath $buildFile -PathType Leaf
$hotReloadValue = if ($HotReload) { 'ON' } else { 'OFF' }
$cachePath = Join-Path $buildRoot 'CMakeCache.txt'
$cachedHotReload = if (Test-Path -LiteralPath $cachePath -PathType Leaf) {
    $match = Select-String -LiteralPath $cachePath -Pattern '^LOOPUI_HOT_RELOAD:BOOL=(.*)$' | Select-Object -First 1
    if ($match) { $match.Matches[0].Groups[1].Value }
}
$cachedCompileCommands = if (Test-Path -LiteralPath $cachePath -PathType Leaf) {
    $match = Select-String -LiteralPath $cachePath -Pattern '^CMAKE_EXPORT_COMPILE_COMMANDS:[^=]+=(.*)$' | Select-Object -First 1
    if ($match) { $match.Matches[0].Groups[1].Value }
}
$cachedSdkDir = if (Test-Path -LiteralPath $cachePath -PathType Leaf) {
    $match = Select-String -LiteralPath $cachePath -Pattern '^LoopUI_DIR:[^=]+=(.*)$' | Select-Object -First 1
    if ($match) { $match.Matches[0].Groups[1].Value }
}
$sdkCmakeDir = (Join-Path $frameworkRoot 'cmake') -replace '\\', '/'
$sdkChanged = ($sourceRoot -ne $frameworkRoot) -and ($cachedSdkDir -ne $sdkCmakeDir)

function Sync-CompileCommands {
    $source = Join-Path $buildRoot 'compile_commands.json'
    if (-not (Test-Path -LiteralPath $source -PathType Leaf)) { return }
    $destination = Join-Path $sourceRoot 'build\compile_commands.json'
    $sourceInfo = Get-Item -LiteralPath $source
    if (Test-Path -LiteralPath $destination -PathType Leaf) {
        $destInfo = Get-Item -LiteralPath $destination
        if ($destInfo.LastWriteTimeUtc -eq $sourceInfo.LastWriteTimeUtc -and $destInfo.Length -eq $sourceInfo.Length) {
            return
        }
    }
    $temp = "$destination.tmp.$PID"
    Copy-Item -LiteralPath $source -Destination $temp -Force
    Move-Item -LiteralPath $temp -Destination $destination -Force
}

Push-Location $sourceRoot
try {
    if ($ConfigureOnly -or -not $configured -or $cachedHotReload -ne $hotReloadValue -or $cachedCompileCommands -ne 'ON' -or $sdkChanged) {
        $toolchain = Join-Path $frameworkRoot 'cmake\toolchains\windows-llvm.cmake'
        $cmakeArch = if ($architectureName -eq 'x64') { 'x64' } else { 'ARM64' }
        $cfgArgs = @(
            '-S', $sourceRoot,
            '-B', $buildRoot,
            '-G', 'Ninja Multi-Config',
            '-DCMAKE_CONFIGURATION_TYPES=Debug;Release',
            '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON',
            "-DCMAKE_TOOLCHAIN_FILE=$toolchain",
            "-DLOOPUI_ARCH=$cmakeArch",
            "-DCMAKE_MAKE_PROGRAM=$ninja",
            "-DLOOPUI_HOT_RELOAD=$hotReloadValue"
        )
        if ($sourceRoot -ne $frameworkRoot) {
            $cfgArgs += "-DLoopUI_DIR=$sdkCmakeDir"
            $cfgArgs += "-DCMAKE_PREFIX_PATH=$sdkCmakeDir"
        }
        if ($Cli) { $cfgArgs += "-DLOOPUI_CLI=$Cli" }
        & $cmake @cfgArgs
        Stop-OnFailure 'CMake configure'
        Sync-CompileCommands
    }

    if (-not $ConfigureOnly) {
        $buildArguments = @('--build', $buildRoot, '--config', $Configuration)
        if ($Target) { $buildArguments += @('--target') + $Target }
        if ($KeepGoing) { $buildArguments += @('--', '-k', '0') }
        & $cmake @buildArguments
        Sync-CompileCommands
        Stop-OnFailure 'The build'
    }

    if ($Test) {
        $ctest = Join-Path (Split-Path -Parent $cmake) 'ctest.exe'
        $jobs = [Math]::Max(1, [Environment]::ProcessorCount)
        $ctestArgs = @('--test-dir', $buildRoot, '-C', $Configuration, '--output-on-failure', '--parallel', $jobs)
        if ($TestFilter) { $ctestArgs += @('-R', $TestFilter) }
        & $ctest @ctestArgs
        Stop-OnFailure 'The tests'
    }
} finally {
    Pop-Location
}
