# Generates the portable icon enum and platform lookup tables from icon_catalog.txt.
# Fluent names are validated against Microsoft's table; -FontPath also checks the font cmap.
# -EmitMacOS requires every entry to define sf= or explicitly use sf=none.

param(
    [string]$CatalogPath = (Join-Path $PSScriptRoot 'icon_catalog.txt'),
    [string]$MarkdownPath = '',
    [string]$FontPath = '',
    [switch]$EmitMacOS,
    [string]$IconIdsOutPath = (Join-Path $PSScriptRoot '..\..\loopui\platform\icons\generated\icon_ids.inc'),
    [string]$FluentCodepointsOutPath = (Join-Path $PSScriptRoot '..\..\loopui\platform\icons\win32\generated\fluent_codepoints.inc'),
    [string]$SymbolOutPath = (Join-Path $PSScriptRoot '..\..\loopui\platform\icons\macos\macos_icon_symbols.h'),
    [int]$MinimumFluentIconCount = 1533,
    [string]$SourceUrl = 'https://raw.githubusercontent.com/MicrosoftDocs/windows-dev-docs/docs/hub/apps/design/iconography/segoe-fluent-icons-font.md'
)

$ErrorActionPreference = 'Stop'
$utf8 = [System.Text.UTF8Encoding]::new($false)
$cppKeywords = [System.Collections.Generic.HashSet[string]]::new([System.StringComparer]::Ordinal)
@(
    'alignas', 'alignof', 'and', 'and_eq', 'asm', 'atomic_cancel', 'atomic_commit',
    'atomic_noexcept', 'auto', 'bitand', 'bitor', 'bool', 'break', 'case', 'catch',
    'char', 'char8_t', 'char16_t', 'char32_t', 'class', 'compl', 'concept', 'const',
    'consteval', 'constexpr', 'constinit', 'const_cast', 'continue', 'co_await',
    'co_return', 'co_yield', 'decltype', 'default', 'delete', 'do', 'double',
    'dynamic_cast', 'else', 'enum', 'explicit', 'export', 'extern', 'false', 'float',
    'for', 'friend', 'goto', 'if', 'inline', 'int', 'long', 'mutable', 'namespace',
    'new', 'noexcept', 'not', 'not_eq', 'nullptr', 'operator', 'or', 'or_eq', 'private',
    'protected', 'public', 'reflexpr', 'register', 'reinterpret_cast', 'requires',
    'return', 'short', 'signed', 'sizeof', 'static', 'static_assert', 'static_cast',
    'struct', 'switch', 'synchronized', 'template', 'this', 'thread_local', 'throw',
    'true', 'try', 'typedef', 'typeid', 'typename', 'union', 'unsigned', 'using',
    'virtual', 'void', 'volatile', 'wchar_t', 'while', 'xor', 'xor_eq'
) | ForEach-Object { $null = $cppKeywords.Add($_) }

function Test-CppIdentifier([string]$Name) {
    return $Name -match '^[A-Za-z_][A-Za-z0-9_]*$' -and
        -not $cppKeywords.Contains($Name) -and $Name -ne 'None'
}

function Assert-NoProblems(
    [System.Collections.Generic.List[string]]$Problems,
    [string]$Subject
) {
    if ($Problems.Count -eq 0) { return }
    Write-Host ''
    Write-Host "gen_icon_catalog: $($Problems.Count) $Subject problem(s):" -ForegroundColor Red
    $Problems | ForEach-Object { Write-Host "  $_" -ForegroundColor Red }
    throw 'gen_icon_catalog: aborting without writing output.'
}

function New-GeneratedText(
    [string]$Source,
    [string]$Command = 'pwsh -File tools/icons/gen_icon_catalog.ps1'
) {
    $text = [System.Text.StringBuilder]::new()
    $null = $text.AppendLine('// GENERATED FILE - do not edit by hand.')
    $null = $text.AppendLine("// Source: $Source")
    $null = $text.AppendLine("// Regenerate: $Command")
    return $text
}

function Write-GeneratedText([string]$Path, [System.Text.StringBuilder]$Text) {
    $resolved = [System.IO.Path]::GetFullPath($Path)
    [System.IO.Directory]::CreateDirectory([System.IO.Path]::GetDirectoryName($resolved)) | Out-Null
    [System.IO.File]::WriteAllText($resolved, $Text.ToString(), $utf8)
    Write-Host "gen_icon_catalog: wrote $resolved"
}

function Read-FluentRows([string]$Markdown, [int]$MinimumCount) {
    $candidateRx = [regex]'(?m)^\|.*?:::no-loc text="[^"]*":::\s*\|\s*$'
    $rowRx = [regex]'(?m)^\|.*?\|\s*([^|]+?)\s*\|\s*:::no-loc text="([^"]*)":::\s*\|\s*$'
    $rowMatches = $rowRx.Matches($Markdown)
    $rows = [System.Collections.Generic.List[object]]::new()
    $byName = @{}
    $nameByCode = @{}
    $problems = [System.Collections.Generic.List[string]]::new()

    foreach ($rowMatch in $rowMatches) {
        $name = $rowMatch.Groups[2].Value.Trim()
        $codeText = $rowMatch.Groups[1].Value.Trim()
        if (-not (Test-CppIdentifier $name)) {
            $problems.Add("'$name' is not a valid C++ identifier")
            continue
        }
        if ($codeText -notmatch '^[0-9a-fA-F]{4}$') {
            $problems.Add("'$codeText' is not a four-digit hexadecimal codepoint for '$name'")
            continue
        }

        $code = [Convert]::ToInt32($codeText, 16)
        if ($byName.ContainsKey($name)) {
            $problems.Add("duplicate Fluent name '$name'")
            continue
        }
        if ($nameByCode.ContainsKey($code)) {
            $problems.Add(('duplicate Fluent codepoint 0x{0:X4} for ''{1}'' and ''{2}''' -f $code, $nameByCode[$code], $name))
            continue
        }

        $byName[$name] = $code
        $nameByCode[$code] = $name
        $rows.Add([pscustomobject]@{ Name = $name; Code = $code })
    }

    $candidateCount = $candidateRx.Matches($Markdown).Count
    if ($rowMatches.Count -ne $candidateCount) {
        $problems.Add("parsed $($rowMatches.Count) of $candidateCount candidate Fluent table rows")
    }
    if ($rows.Count -lt $MinimumCount) {
        $problems.Add("parsed $($rows.Count) Fluent icons; expected at least $MinimumCount")
    }
    Assert-NoProblems $problems 'Fluent source'
    return [pscustomobject]@{
        Rows = @($rows | Sort-Object Code, Name)
        ByName = $byName
    }
}

function Read-SemanticEntries([string]$Path, [hashtable]$FluentByName) {
    $entries = [System.Collections.Generic.List[object]]::new()
    $seen = @{}
    $problems = [System.Collections.Generic.List[string]]::new()
    $lineNo = 0

    foreach ($raw in Get-Content -Encoding UTF8 $Path) {
        $lineNo++
        $line = $raw.Trim()
        if (-not $line -or $line.StartsWith('#')) { continue }

        $fields = $line -split '\s+'
        $portable = $fields[0]
        if (-not (Test-CppIdentifier $portable)) {
            $problems.Add("line ${lineNo}: '$portable' is not a valid C++ identifier")
            continue
        }

        $keys = @{}
        foreach ($field in ($fields | Select-Object -Skip 1)) {
            if ($field -notmatch '^([a-z]+)=(.+)$') {
                $problems.Add("line ${lineNo}: cannot parse field '$field' (expected key=value)")
                continue
            }
            $key, $value = $Matches[1], $Matches[2]
            if ($key -notin @('fluent', 'sf')) {
                $problems.Add("line ${lineNo}: unknown key '$key' (expected fluent= or sf=)")
            } elseif ($keys.ContainsKey($key)) {
                $problems.Add("line ${lineNo}: duplicate key '$key'")
            } else {
                $keys[$key] = $value
            }
        }

        if ($seen.ContainsKey($portable)) {
            $problems.Add("line ${lineNo}: duplicate portable name '$portable'")
            continue
        }
        if (-not $keys.ContainsKey('fluent')) {
            $problems.Add("line ${lineNo}: '$portable' has no fluent= mapping")
            continue
        }

        $platform = $keys['fluent']
        if (-not $FluentByName.ContainsKey($platform)) {
            $problems.Add("line ${lineNo}: fluent='$platform' is not in Microsoft's table (portable name '$portable')")
            continue
        }

        $seen[$portable] = $true
        $entries.Add([pscustomobject]@{
            Portable = $portable
            Platform = $platform
            Code = $FluentByName[$platform]
            Sf = if ($keys.ContainsKey('sf')) { $keys['sf'] } else { $null }
        })
    }

    Assert-NoProblems $problems 'catalog'
    return $entries
}

# ── Read and validate sources ────────────────────────────────────────────
if ($MarkdownPath) {
    Write-Host "gen_icon_catalog: reading $MarkdownPath"
    $markdown = Get-Content -Raw -Encoding UTF8 $MarkdownPath
} else {
    Write-Host "gen_icon_catalog: downloading $SourceUrl"
    $markdown = (Invoke-WebRequest -Uri $SourceUrl -UseBasicParsing).Content
}

$fluent = Read-FluentRows $markdown $MinimumFluentIconCount
$fluentRows = $fluent.Rows
$entries = Read-SemanticEntries $CatalogPath $fluent.ByName
Write-Host "gen_icon_catalog: docs table has $($fluentRows.Count) icons"

# ── Optional: cross-check codepoints against the shipped font ────────────
if ($FontPath) {
    if (-not (Test-Path $FontPath)) { throw "gen_icon_catalog: font not found: $FontPath" }
    $py = (Get-Command python -ErrorAction SilentlyContinue)
    if (-not $py) {
        Write-Warning "gen_icon_catalog: -FontPath needs python + fontTools; skipping the cmap check."
    } else {
        $codes = ($fluentRows | ForEach-Object { $_.Code }) -join ','
        $script = @"
import sys
from fontTools.ttLib import TTFont
cm = TTFont(r'$FontPath', lazy=True).getBestCmap()
missing = [c for c in [$codes] if c not in cm]
print('MISSING:' + ','.join(hex(c) for c in missing))
"@
        $result = $script | & python -
        $missing = ($result -split 'MISSING:')[-1].Trim()
        if ($missing) { throw "gen_icon_catalog: codepoints absent from the font: $missing" }
        Write-Host "gen_icon_catalog: all $($fluentRows.Count) codepoints present in $(Split-Path -Leaf $FontPath)"
    }
}

# ── Generate platform tables ─────────────────────────────────────────────
$iconIds = New-GeneratedText 'tools/icons/icon_catalog.txt'
foreach ($entry in $entries) {
    $null = $iconIds.AppendLine("LOOPUI_ICON($($entry.Portable))")
}

$fluentIds = New-GeneratedText 'Microsoft Segoe Fluent Icons documentation'
$fluentCatalogCodepoints = New-GeneratedText 'Microsoft Segoe Fluent Icons documentation'
foreach ($row in $fluentRows) {
    $null = $fluentIds.AppendLine(('            {0} = 0x{1:X4},' -f $row.Name, $row.Code))
    $null = $fluentCatalogCodepoints.AppendLine(('        0x{0:X4},' -f $row.Code))
}

$fluentCodepoints = New-GeneratedText 'tools/icons/icon_catalog.txt'
$null = $fluentCodepoints.AppendLine('        0, // None')
foreach ($entry in $entries) {
    $note = if ($entry.Portable -eq $entry.Platform) {
        $entry.Portable
    } else {
        "$($entry.Portable) -> $($entry.Platform)"
    }
    $null = $fluentCodepoints.AppendLine(('        0x{0:X4}, // {1}' -f $entry.Code, $note))
}

$aliased = ($entries | Where-Object { $_.Portable -ne $_.Platform }).Count
Write-Host "gen_icon_catalog: $($entries.Count) icons ($aliased renamed for portability)"
@(
    @{ Path = $IconIdsOutPath; Text = $iconIds }
    @{ Path = $FluentCodepointsOutPath; Text = $fluentCodepoints }
) | ForEach-Object { Write-GeneratedText $_.Path $_.Text }

# ── Emit the macOS SF Symbols table ──────────────────────────────────────
$unmapped = @($entries | Where-Object { $null -eq $_.Sf })
if ($EmitMacOS) {
    if ($unmapped.Count -gt 0) {
        Write-Host ''
        Write-Host "gen_icon_catalog: $($unmapped.Count) icon(s) have no sf= mapping:" -ForegroundColor Red
        $unmapped | ForEach-Object { Write-Host "  $($_.Portable)" -ForegroundColor Red }
        Write-Host ''
        Write-Host "Give each an SF Symbols name, or sf=none if no macOS symbol should apply." -ForegroundColor Red
        throw "gen_icon_catalog: refusing to emit a macOS table with undecided icons."
    }

    $symbols = New-GeneratedText 'tools/icons/icon_catalog.txt' 'pwsh -File tools/icons/gen_icon_catalog.ps1 -EmitMacOS'
    $null = $symbols.Insert(0, @'
#pragma once
#include "loopui/platform/icons/icons.h"
#include "loopui/core/types/schar.h"

'@)
    $null = $symbols.AppendLine()
    $null = $symbols.AppendLine('namespace Icons')
    $null = $symbols.AppendLine('{')
    $null = $symbols.AppendLine('    inline constexpr const SChar* c_sfSymbolNames[] =')
    $null = $symbols.AppendLine('    {')
    $null = $symbols.AppendLine('        nullptr, // None')
    foreach ($entry in $entries) {
        if ($entry.Sf -eq 'none') {
            $null = $symbols.AppendLine(('        nullptr, // {0}' -f $entry.Portable))
        } else {
            $null = $symbols.AppendLine(('        S("{0}"), // {1}' -f $entry.Sf, $entry.Portable))
        }
    }
    $null = $symbols.AppendLine('    };')
    $null = $symbols.AppendLine('    static_assert(sizeof(c_sfSymbolNames) / sizeof(c_sfSymbolNames[0]) == (u32)Id::Count);')
    $null = $symbols.AppendLine('}')
    Write-GeneratedText $SymbolOutPath $symbols
} elseif ($unmapped.Count -gt 0) {
    Write-Host "gen_icon_catalog: $($unmapped.Count) icon(s) still lack an sf= mapping (-EmitMacOS would fail)"
}
