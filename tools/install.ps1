# Installs the LoopUI CLI (and its matching source SDK) into $env:LOOPUI_HOME (default: %LOCALAPPDATA%\loopui),
# and the agent skill for using it into ~\.agents\skills and, if Claude is set up, ~\.claude\skills.
# Usage:
#   irm https://raw.githubusercontent.com/rodrigonso/loopui/master/tools/install.ps1 | iex
#   .\install.ps1 -Version 0.2.0
param(
    [string]$Version = '',
    [string]$Repo = 'rodrigonso/loopui',
    [switch]$NoSdk
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$arch = if ($env:PROCESSOR_ARCHITECTURE -eq 'ARM64') { 'arm64' } else { 'x64' }
$homeDir = if ($env:LOOPUI_HOME) { $env:LOOPUI_HOME } else { Join-Path $env:LOCALAPPDATA 'loopui' }
$binDir = Join-Path $homeDir 'bin'

if (-not $Version) {
    $release = Invoke-RestMethod -Uri "https://api.github.com/repos/$Repo/releases/latest" -Headers @{ 'User-Agent' = 'loopui-installer' }
    $tag = $release.tag_name
} else {
    $tag = if ($Version.StartsWith('v')) { $Version } else { "v$Version" }
}
$cleanVersion = $tag.TrimStart('v')
$asset = "loopui-cli-windows-$arch.zip"
$baseUrl = "https://github.com/$Repo/releases/download/$tag"

$tmp = Join-Path ([IO.Path]::GetTempPath()) ("loopui-install-" + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $tmp -Force | Out-Null
try {
    $sumsPath = Join-Path $tmp 'SHA256SUMS.txt'
    $zipPath = Join-Path $tmp $asset
    Write-Host "Downloading LoopUI $tag ($arch)..."
    Invoke-WebRequest -Uri "$baseUrl/SHA256SUMS.txt" -OutFile $sumsPath -UseBasicParsing
    Invoke-WebRequest -Uri "$baseUrl/$asset" -OutFile $zipPath -UseBasicParsing

    $expectedLine = Get-Content -LiteralPath $sumsPath | Where-Object { $_ -match "\s+\*?$([regex]::Escape($asset))$" } | Select-Object -First 1
    if (-not $expectedLine) { throw "SHA256SUMS.txt does not list $asset." }
    $expectedHash = ($expectedLine -split '\s+')[0].ToLowerInvariant()
    $actualHash = (Get-FileHash -LiteralPath $zipPath -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($actualHash -ne $expectedHash) {
        throw "SHA-256 mismatch for $asset (expected $expectedHash, got $actualHash)."
    }

    $extractDir = Join-Path $tmp 'extract'
    Expand-Archive -LiteralPath $zipPath -DestinationPath $extractDir -Force
    New-Item -ItemType Directory -Path $binDir -Force | Out-Null
    Copy-Item -LiteralPath (Join-Path $extractDir 'loopui.exe') -Destination (Join-Path $binDir 'loopui.exe') -Force

    $userPath = [Environment]::GetEnvironmentVariable('Path', 'User')
    $parts = if ($userPath) { $userPath -split ';' | Where-Object { $_ } } else { @() }
    if ($parts -notcontains $binDir) {
        [Environment]::SetEnvironmentVariable('Path', (($parts + $binDir) -join ';'), 'User')
        Write-Host "Added $binDir to your user PATH."
    }
    if (($env:PATH -split ';') -notcontains $binDir) {
        $env:PATH = "$binDir;$env:PATH"
    }

    $cli = Join-Path $binDir 'loopui.exe'
    Write-Host "Installed $cli ($tag)."

    # The skill must match the CLI, and releases up to 0.8.0 have none.
    $skill = Join-Path $extractDir 'skills\loopui'
    foreach ($agentDir in '.agents', '.claude') {
        $agentRoot = Join-Path $env:USERPROFILE $agentDir
        if ($agentDir -eq '.claude' -and -not (Test-Path -LiteralPath $agentRoot)) { continue }
        $skillDir = Join-Path $agentRoot 'skills\loopui'
        if (Test-Path -LiteralPath $skillDir) { Remove-Item -LiteralPath $skillDir -Recurse -Force }
        if (Test-Path -LiteralPath $skill) {
            New-Item -ItemType Directory -Path (Split-Path $skillDir) -Force | Out-Null
            Copy-Item -LiteralPath $skill -Destination $skillDir -Recurse
            Write-Host "Installed the LoopUI agent skill in $skillDir."
        }
    }

    if (-not $NoSdk) {
        Write-Host "Installing LoopUI SDK $tag..."
        & $cli sdk install $cleanVersion
        if ($LASTEXITCODE -ne 0) { throw "Failed to install LoopUI SDK $tag." }
    }
    Write-Host "Done. Run 'loopui doctor' to verify your toolchain, or 'loopui new MyApp' to start."
} finally {
    Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue
}
