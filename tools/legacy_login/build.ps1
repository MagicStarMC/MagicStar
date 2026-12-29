param([string]$HostBuild)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/../..").Path
$build = if ($HostBuild) { (Resolve-Path -LiteralPath $HostBuild).Path } else { $root }
$package = Join-Path $build 'bin/MagicStar'
if (!(Test-Path "$package/MagicStar.dll")) { throw 'Build MagicStar first with xmake build -j 4 MagicStar' }
$savedCC, $savedCGO, $savedProcs = $env:CC, $env:CGO_ENABLED, $env:GOMAXPROCS
Push-Location $PSScriptRoot
try {
    $env:CGO_ENABLED = '1'
    $env:GOMAXPROCS = '4'
    if (!$env:CC) { $env:CC = 'zig cc -target x86_64-windows-gnu' }
    $tags = @()
    $project = Join-Path $build 'xmake.lua'
    if ($HostBuild -and (Test-Path -LiteralPath $project) -and
        (Select-String -LiteralPath $project -Pattern '^magicstar_managed_nethernet = true$' -Quiet)) {
        $tags = @('-tags', 'nethernet2620')
    }
    go test -p 4 @tags ./...
    if ($LASTEXITCODE) { throw 'Legacy login tests failed' }
    go build -p 4 @tags -trimpath -buildmode=c-shared -o "$build/build/LegacyLogin.dll" .
    if ($LASTEXITCODE) { throw 'Legacy login build failed' }
    Copy-Item -LiteralPath "$build/build/LegacyLogin.dll" -Destination $package
} finally {
    Pop-Location
    $env:CC, $env:CGO_ENABLED, $env:GOMAXPROCS = $savedCC, $savedCGO, $savedProcs
}
