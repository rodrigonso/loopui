param(
    [ValidateSet('AMD64', 'x64', 'ARM64')]
    [string]$Architecture,

    [ValidateSet('Debug', 'Release')]
    [string]$Configuration
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$architectureName = if ($Architecture -eq 'AMD64') { 'x64' } else { $Architecture.ToLower() }
$targetArchitecture = if ($architectureName -eq 'x64') { 'AMD64' } else { 'ARM64' }
$buildRoot = Join-Path $repoRoot "build\cmake\windows-$architectureName"
$library = Join-Path $buildRoot "$Configuration\LoopUI.lib"
$executable = Join-Path $buildRoot "tests\controls\$Configuration\Controls.exe"
$symbols = Join-Path $buildRoot "tests\controls\$Configuration\Controls.pdb"
$shaderDirectory = Join-Path $buildRoot 'generated\shaders'
$cachePath = Join-Path $buildRoot 'CMakeCache.txt'

foreach ($output in $library, $executable, $symbols) {
    if (-not (Test-Path -LiteralPath $output -PathType Leaf)) {
        throw "Missing build output: $output"
    }
    if ((Get-Item -LiteralPath $output).Length -eq 0) {
        throw "Build output is empty: $output"
    }
}

if (-not (Test-Path -LiteralPath $cachePath -PathType Leaf)) {
    throw "Missing CMake cache: $cachePath"
}

function Get-CMakeCachePath {
    param([string]$Name)

    $match = Select-String -LiteralPath $cachePath `
        -Pattern "^$([regex]::Escape($Name)):[^=]+=(.+)$" |
        Select-Object -First 1
    if (-not $match) {
        throw "CMake cache does not define $Name."
    }

    $value = $match.Matches[0].Groups[1].Value
    if (-not (Test-Path -LiteralPath $value -PathType Leaf)) {
        throw "CMake cache path for $Name does not exist: $value"
    }
    return (Resolve-Path -LiteralPath $value).Path
}

$ninja = Get-CMakeCachePath 'CMAKE_MAKE_PROGRAM'
$cxxCompiler = Get-CMakeCachePath 'CMAKE_CXX_COMPILER'
$llvmReadObj = Join-Path (Split-Path -Parent $cxxCompiler) 'llvm-readobj.exe'
if (-not (Test-Path -LiteralPath $llvmReadObj -PathType Leaf)) {
    throw "Configured LLVM installation does not contain llvm-readobj: $llvmReadObj"
}

$peInfo = & $llvmReadObj --file-headers --coff-resources $executable
if ($LASTEXITCODE -ne 0) {
    throw "llvm-readobj failed with exit code $LASTEXITCODE."
}
$peText = $peInfo -join "`n"

$expectedMachine = if ($architectureName -eq 'x64') {
    'IMAGE_FILE_MACHINE_AMD64'
} else {
    'IMAGE_FILE_MACHINE_ARM64'
}
if ($peText -notmatch [regex]::Escape($expectedMachine)) {
    throw "Expected $expectedMachine in $executable."
}
if ($peText -notmatch 'Type: ICON' -or
    $peText -notmatch 'Type: MANIFEST' -or
    $peText -notmatch 'Type: RCDATA') {
    throw "The Controls app resources do not contain icon, manifest, and packaged data entries."
}

$cmakeText = Get-Content -LiteralPath (Join-Path $repoRoot 'CMakeLists.txt') -Raw
$expectedHeaders = @([regex]::Matches($cmakeText, '(?m)^\s*loopui_compile_shader\(([^\s\)]+)') |
    ForEach-Object { "$($_.Groups[1].Value).h" } |
    Sort-Object)
$shaderHeaders = @(Get-ChildItem -LiteralPath $shaderDirectory -File -Filter '*.h' -ErrorAction SilentlyContinue |
    ForEach-Object { $_.Name } |
    Sort-Object)
if ($expectedHeaders.Count -eq 0 -or ($shaderHeaders -join ',') -ne ($expectedHeaders -join ',')) {
    throw "Expected generated shader headers [$($expectedHeaders -join ', ')], found [$($shaderHeaders -join ', ')]."
}

$commands = & $ninja -C $buildRoot -f "build-$Configuration.ninja" -t commands
if ($LASTEXITCODE -ne 0) {
    throw "Ninja command inspection failed with exit code $LASTEXITCODE."
}
$commandText = $commands -join "`n"
$expectedTranslations = [regex]::Matches($cmakeText, '(?m)^loopui_translate_shader\(').Count
$translations = @($commands | Where-Object { $_ -match 'loopshader\.exe.*\.wgsl.*--target hlsl.*\.hlsl' })
if ($commandText -match 'cargo\.exe') {
    throw 'Windows shader builds must not depend on Cargo.'
}
$compilations = @($commands | Where-Object { $_ -match 'fxc\.exe.*generated[\\/]shaders[\\/].*\.hlsl' })
if ($translations.Count -ne $expectedTranslations -or $compilations.Count -ne $expectedHeaders.Count) {
    throw "Expected $expectedTranslations WGSL translations and $($expectedHeaders.Count) FXC compilations from generated HLSL."
}
$compilerCommands = @($commands | Where-Object {
    $_ -match '(?i)clang-cl\.exe(?:"|\s|$)' -and
    $_ -match '(?i)(^|\s)-TP(\s|$)'
})
$linkerCommands = @($commands | Where-Object {
    $_ -match '(?i)lld-link\.exe(?:"|\s|$)' -and
    $_ -match '(?i)Controls\.exe'
})
if ($compilerCommands.Count -eq 0) {
    throw 'No clang-cl compiler commands were found.'
}
if ($linkerCommands.Count -ne 1) {
    throw "Expected one Controls linker command, found $($linkerCommands.Count)."
}
$hostArch = [System.Runtime.InteropServices.RuntimeInformation]::OSArchitecture.ToString().ToUpperInvariant()
$sameArch = ($hostArch -eq 'X64' -and $targetArchitecture -eq 'AMD64') -or ($hostArch -eq $targetArchitecture)
if ($sameArch -and $commandText -notmatch '(?i)loopui_check(?:\.exe)?') {
    throw 'The build does not run the native loopui_check tool.'
}
if ($commandText -notmatch '(?i)Controls\.loopui_resources\.cpp' -or
    $commandText -notmatch '(?i)Controls\.loopui\.rc') {
    throw 'The sample app build does not compile LoopUI-generated resource mapping and metadata.'
}

function Get-CommandOptionCount {
    param([string]$Command, [string]$Option)

    $pattern = "(?i)(?<!\S)$([regex]::Escape($Option))(?!\S)"
    return [regex]::Matches($Command, $pattern).Count
}

$forbidden = @(
    '(?i)(^|[\s"\\/])msbuild(?:\.exe)?(?=$|[\s"])',
    '(?i)(?<!clang-)cl\.exe',
    '(?i)(?<!lld-)link\.exe',
    '(?i)(?<!llvm-)lib\.exe',
    '(?i)(^|[\s"\\/])rc\.exe(?=$|[\s"])',
    '(?i)\b(vcvarsall|VsDevCmd)\b',
    '(?i)\bvs_link_exe\b',
    '(?i)/ENTRY:wWinMainCRTStartup'
)
foreach ($pattern in $forbidden) {
    if ($commandText -match $pattern) {
        throw "Forbidden legacy build command or option matched: $($Matches[0])"
    }
}
if ($Configuration -eq 'Debug' -and $commandText -notmatch '(^|\s)-D_DEBUG(\s|$)') {
    throw 'Debug compiler commands do not define _DEBUG.'
}
if ($Configuration -eq 'Release' -and $commandText -notmatch '(^|\s)/DNDEBUG(\s|$)') {
    throw 'Release compiler commands do not define NDEBUG.'
}

foreach ($command in $compilerCommands) {
    if ($command -notmatch '(?i)(^|\s)[/-]Zi(\s|$)') {
        throw 'A compiler command does not generate Program Database debug information.'
    }
    if ((Get-CommandOptionCount $command '-std:c++20') -ne 1) {
        throw 'A compiler command does not contain exactly one C++20 language-mode option.'
    }
    if ((Get-CommandOptionCount $command '-DUNICODE') -ne 1 -or
        (Get-CommandOptionCount $command '-D_UNICODE') -ne 1) {
        throw 'A compiler command does not contain exactly one Unicode definition pair.'
    }
}

$linkerCommand = $linkerCommands[0]
if ($linkerCommand -notmatch '(?i)(^|\s)/DEBUG:FULL(\s|$)') {
    throw 'The sample-app linker command does not generate a full PDB.'
}
if ((Get-CommandOptionCount $linkerCommand '/subsystem:windows') -ne 1) {
    throw 'The sample-app linker command does not contain exactly one Windows subsystem option.'
}
if ((Get-CommandOptionCount $linkerCommand 'ole32.lib') -ne 1 -or
    (Get-CommandOptionCount $linkerCommand 'advapi32.lib') -ne 1) {
    throw 'The sample-app linker command contains redundant or missing default Windows libraries.'
}

if ($Configuration -eq 'Release') {
    foreach ($command in $compilerCommands) {
        if ($command -notmatch '(?i)(^|\s)-flto=full(\s|$)') {
            throw 'A Release compiler command does not use LLVM full LTO.'
        }
        if ($command -match '(?i)(^|\s)-flto=thin(\s|$)') {
            throw 'A Release compiler command still uses ThinLTO.'
        }
        if ($command -notmatch '(?i)(^|\s)/O2(\s|$)' -or
            $command -notmatch '(?i)(^|\s)/Ob3(\s|$)') {
            throw 'A Release compiler command is missing aggressive optimization flags.'
        }
        foreach ($option in '/O2', '/Ob3', '/EHs-c-') {
            if ((Get-CommandOptionCount $command $option) -ne 1) {
                throw "A Release compiler command does not contain exactly one $option option."
            }
        }
        if ((Get-CommandOptionCount $command '/Ob2') -ne 0 -or
            (Get-CommandOptionCount $command '/EHsc') -ne 0) {
            throw 'A Release compiler command contains an overridden default option.'
        }
    }
    foreach ($option in '/INCREMENTAL:NO', '/OPT:REF', '/OPT:ICF') {
        if ((Get-CommandOptionCount $linkerCommand $option) -ne 1) {
            throw "The Release linker command does not contain exactly one $option option."
        }
    }
    $releaseHarness = Select-String -LiteralPath $cachePath -Pattern '^LOOPUI_RELEASE_HARNESS:BOOL=ON$' -Quiet
    if (-not $releaseHarness -and $linkerCommand -match '(?i)LoopUIHarness|LoopUIAutomation') {
        throw 'The Release Controls app links the harness, which Release builds leave out unless LOOPUI_RELEASE_HARNESS is ON.'
    }
} else {
    foreach ($command in $compilerCommands) {
        if ((Get-CommandOptionCount $command '/EHsc') -ne 1 -or
            (Get-CommandOptionCount $command '/EHs-c-') -ne 0) {
            throw 'A Debug compiler command does not contain exactly one Debug exception-mode option.'
        }
    }
}

Write-Host "verify-build: OK - $targetArchitecture $Configuration"
