# Read-only intake for an unfamiliar checkout. No build, login or network probe.
[CmdletBinding()]
param([switch]$Json)

$ErrorActionPreference = 'Stop'
$root = (Get-Item -LiteralPath $PSScriptRoot).Parent.FullName
foreach ($file in 'xmake.lua', 'src/MagicStar/MagicStar.cpp', 'docs/agent-workflow.md') {
    if (-not (Test-Path -LiteralPath (Join-Path $root $file) -PathType Leaf)) {
        throw "Incomplete checkout: missing $file"
    }
}

function Read-MagicStarGit {
    param([string[]]$Arguments)
    $outputLines = & git --no-optional-locks -C $root @Arguments
    if ($LASTEXITCODE -ne 0) { throw "Unable to read Git state for $root" }
    $outputLines
}

$state = [ordered]@{
    Root = $root
    CallerAtRoot = ($PWD.Path -eq $root)
    Branch = $null
    Head = $null
    Changes = $null
    Commits = @()
    MissingTools = @()
    MinecraftPids = $null
    BdsPids = $null
    BuiltManifest = $null
    Warnings = @()
}
foreach ($name in 'git', 'python', 'xmake', 'clang-cl', 'go', 'llvm-readobj') {
    if (-not (Get-Command $name -CommandType Application -ErrorAction SilentlyContinue)) {
        $state.MissingTools += $name
    }
}
if ((Test-Path -LiteralPath (Join-Path $root '.git')) -and 'git' -notin $state.MissingTools) {
    $state.Head = Read-MagicStarGit @('rev-parse', '--verify', 'HEAD')
    $state.Branch = Read-MagicStarGit @('rev-parse', '--abbrev-ref', 'HEAD')
    $state.Changes = @(Read-MagicStarGit @('status', '--porcelain=v1', '--untracked-files=normal')).Count
    $state.Commits = @(Read-MagicStarGit @('log', '-4', '--format=%h %s'))
    if ($state.Changes) { $state.Warnings += 'Review git status and both diffs before editing.' }
    if ($state.Branch -ne 'work/mixed-world-egress') {
        $state.Warnings += 'Verify branch ancestry before continuing the mixed transport work.'
    }
} else {
    $state.Warnings += 'No local Git metadata or Git tool. Revision and changes unknown.'
}
if (-not $state.CallerAtRoot) { $state.Warnings += 'Change to Root before running project commands.' }
if ($env:OS -eq 'Windows_NT') {
    $processes = Get-Process
    $state.MinecraftPids = @($processes | Where-Object ProcessName -Like 'Minecraft.Windows*' |
        Select-Object -ExpandProperty Id)
    $state.BdsPids = @($processes | Where-Object ProcessName -Like 'bedrock_server*' |
        Select-Object -ExpandProperty Id)
    if ($state.MinecraftPids.Count) { $state.Warnings += 'Minecraft is running. Do not launch another client.' }
    if ($state.BdsPids.Count) { $state.Warnings += 'Verify the lab executable path. Leave other servers untouched.' }
} else {
    $state.Warnings += 'Windows game and server process state unknown.'
}
$manifest = Join-Path $root 'bin/MagicStar/manifest.json'
if (Test-Path -LiteralPath $manifest -PathType Leaf) {
    $state.BuiltManifest = (Get-Content -LiteralPath $manifest -Encoding UTF8 -Raw | ConvertFrom-Json).version
}
if ($Json) { $state | ConvertTo-Json -Depth 3 }
else { [pscustomobject]$state | Format-List }
