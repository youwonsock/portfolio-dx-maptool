[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Debug',
    [switch]$SkipBuild,
    [switch]$SkipValidation
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$solutionPath = Join-Path $repoRoot 'DirectX Project\DirectX Project.sln'
$vswherePath = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'

if (-not (Test-Path -LiteralPath $vswherePath)) {
    throw 'Visual Studio Installer (vswhere.exe) was not found.'
}

$visualStudioPath = & $vswherePath -latest -products * -requires Microsoft.Component.MSBuild Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $visualStudioPath) {
    throw 'Visual Studio 2022 with MSBuild and the Desktop development with C++ workload is required.'
}

$requiredToolsVersion = '14.44.35207'
$toolsPath = Join-Path $visualStudioPath "VC\Tools\MSVC\$requiredToolsVersion"
if (-not (Test-Path -LiteralPath $toolsPath)) {
    throw "MSVC v143 $requiredToolsVersion is required so vcpkg libraries and the application use the same STL ABI."
}

$msbuildPath = Join-Path $visualStudioPath 'MSBuild\Current\Bin\MSBuild.exe'
$vcpkgPath = Join-Path $visualStudioPath 'VC\vcpkg\vcpkg.exe'
if (-not (Test-Path -LiteralPath $msbuildPath)) {
    throw "MSBuild was not found at $msbuildPath"
}
if (-not (Test-Path -LiteralPath $vcpkgPath)) {
    throw "The Visual Studio bundled vcpkg was not found at $vcpkgPath"
}
$windowsSdkFxc = Get-ChildItem (Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10\bin\*\x64\fxc.exe') -ErrorAction SilentlyContinue |
    Sort-Object FullName -Descending | Select-Object -First 1
if (-not $windowsSdkFxc) {
    throw 'Windows 10/11 SDK with the x64 shader compiler is required.'
}

& git -C $repoRoot lfs install --local
& git -C $repoRoot lfs pull
if ($LASTEXITCODE -ne 0) {
    throw 'Git LFS setup failed.'
}

& $vcpkgPath install --triplet x64-windows-static-md --x-manifest-root=$repoRoot
if ($LASTEXITCODE -ne 0) {
    throw 'vcpkg dependency restore failed.'
}

if (-not $SkipBuild) {
    & $msbuildPath $solutionPath /m /t:Build "/p:Configuration=$Configuration" /p:Platform=x64 /v:minimal
    if ($LASTEXITCODE -ne 0) {
        throw 'DX_MapTool build failed.'
    }
    if (-not $SkipValidation) {
        & (Join-Path $repoRoot "output\Tests\$Configuration\Tests.exe")
        if ($LASTEXITCODE -ne 0) { throw 'DX_MapTool tests failed.' }
        & (Join-Path $PSScriptRoot 'compile-shaders.ps1') -Configuration $Configuration
        & (Join-Path $PSScriptRoot 'smoke-test.ps1') -Configuration $Configuration
        & (Join-Path $PSScriptRoot 'smoke-test.ps1') -Configuration $Configuration -Map 'Res\MapData\TestAssets.dxmap'
    }
}

Write-Host "DX_MapTool bootstrap completed for $Configuration|x64."
