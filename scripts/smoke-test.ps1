[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Debug',
    [string]$Map = 'Res\MapData\FantasyDemo.dxmap',
    [string]$Screenshot = '',
    [string]$Showcase = ''
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$executable = Join-Path $repoRoot "output\MapTool\$Configuration\MapTool.exe"
$assetRoot = Join-Path $repoRoot 'Res'
$mapPath = if ([IO.Path]::IsPathRooted($Map)) { $Map } else { Join-Path $repoRoot $Map }
foreach ($required in @($executable, $assetRoot, $mapPath)) {
    if (-not (Test-Path -LiteralPath $required)) { throw "Smoke-test input does not exist: $required" }
}

function Quote-Argument([string]$Value) {
    return '"' + ($Value -replace '"', '\"') + '"'
}

$arguments = @('--asset-root', (Quote-Argument $assetRoot),
    '--smoke-test', (Quote-Argument $mapPath), '--warp')
if ($Screenshot) {
    $screenshotPath = if ([IO.Path]::IsPathRooted($Screenshot)) { $Screenshot } else { Join-Path $repoRoot $Screenshot }
    $arguments += @('--screenshot', (Quote-Argument $screenshotPath))
}
if ($Showcase) {
    $validShowcases = @(
        'quadtree-frustum',
        'picking-heightmap-splatting',
        'lod',
        'animation-instancing',
        'normal-environment',
        'depth-shadow',
        'save-load')
    if ($Showcase -notin $validShowcases) {
        throw "Unknown portfolio showcase mode: $Showcase"
    }
    $arguments += @('--showcase', (Quote-Argument $Showcase))
}
$process = Start-Process -FilePath $executable -ArgumentList $arguments -WindowStyle Hidden -Wait -PassThru
if ($process.ExitCode -ne 0) {
    throw "MapTool WARP smoke test failed with exit code $($process.ExitCode)."
}
if ($Screenshot -and -not (Test-Path -LiteralPath $screenshotPath -PathType Leaf)) {
    throw "MapTool reported success but did not write screenshot: $screenshotPath"
}
Write-Host "MapTool WARP smoke test passed: 120 frames, $Configuration|x64."
