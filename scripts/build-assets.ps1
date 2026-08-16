[CmdletBinding()]
param(
    [switch]$SkipBlender,
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Debug',
    [string]$BlenderExe = ''
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$solutionRoot = Join-Path $repoRoot 'DirectX Project'
$tripletRoot = Join-Path $repoRoot 'vcpkg_installed\x64-windows-static-md'
$texTools = Join-Path $tripletRoot 'tools\directxtex'
$texassemble = Join-Path $texTools 'texassemble.exe'
$texconv = Join-Path $texTools 'texconv.exe'
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path -LiteralPath $vswhere -PathType Leaf)) {
    throw 'Visual Studio Installer (vswhere.exe) was not found.'
}
$visualStudio = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$msbuild = Join-Path $visualStudio 'MSBuild\Current\Bin\MSBuild.exe'

if (-not $SkipBlender -and -not $BlenderExe) {
    $BlenderExe = Get-ChildItem 'C:\Program Files\Blender Foundation\Blender *\blender.exe' -ErrorAction SilentlyContinue |
        Sort-Object FullName -Descending | Select-Object -ExpandProperty FullName -First 1
}

function Invoke-Checked([string]$File, [string[]]$Arguments) {
    & $File @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "Command failed with exit code ${LASTEXITCODE}: $File $($Arguments -join ' ')"
    }
}

foreach ($required in @($texassemble, $texconv, $msbuild)) {
    if (-not (Test-Path -LiteralPath $required -PathType Leaf)) {
        throw "Required tool was not restored: $required. Run scripts/bootstrap.ps1 first."
    }
}

Push-Location $repoRoot
try {
    if (-not $SkipBlender) {
        if (-not (Test-Path -LiteralPath $BlenderExe -PathType Leaf)) {
            throw "Blender executable was not found: $BlenderExe"
        }
        Invoke-Checked $BlenderExe @('--background', '--python', (Join-Path $repoRoot 'Assets\Blender\Environment\generate_environment.py'))
        Invoke-Checked $BlenderExe @('--background', '--python', (Join-Path $repoRoot 'Assets\Blender\Cinematic\generate_cinematic_assets.py'))
        Invoke-Checked $BlenderExe @('--background', '--python', (Join-Path $repoRoot 'Assets\Blender\TestData\generate_test_assets.py'))
    }

    Invoke-Checked $msbuild @(
        (Join-Path $solutionRoot 'AssetPipelineCli\AssetPipelineCli.vcxproj'),
        '/m', '/t:Build', "/p:Configuration=$Configuration", '/p:Platform=x64', '/v:minimal'
    )
    $assetCli = Join-Path $repoRoot "output\AssetPipelineCli\$Configuration\AssetPipelineCli.exe"

    $cinematicExport = Join-Path $repoRoot 'Assets\Export\Cinematic'
    $staticAssets = @('SM_WatchTower_01', 'SM_Pine_01', 'SM_Rock_01')
    foreach ($assetId in $staticAssets) {
        Invoke-Checked $assetCli @(
            'import', '--asset-id', $assetId,
            '--mesh', (Join-Path $cinematicExport "$assetId.fbx"),
            '--output', (Join-Path $repoRoot 'Res')
        )
    }
    Invoke-Checked $assetCli @(
        'import', '--asset-id', 'SK_StoneGolem_01',
        '--mesh', (Join-Path $cinematicExport 'SK_StoneGolem_01_Mesh.fbx'),
        '--clip', ('Idle=' + (Join-Path $cinematicExport 'SK_StoneGolem_01_Idle.fbx')),
        '--clip', ('Walk=' + (Join-Path $cinematicExport 'SK_StoneGolem_01_Walk.fbx')),
        '--clip', ('Attack=' + (Join-Path $cinematicExport 'SK_StoneGolem_01_Attack.fbx')),
        '--output', (Join-Path $repoRoot 'Res')
    )

    $testDataRoot = Join-Path $repoRoot 'Assets\Blender\TestData'
    Invoke-Checked $assetCli @(
        'import', '--asset-id', 'TEST_StaticMaterials_01',
        '--mesh', (Join-Path $testDataRoot 'TEST_StaticMaterials_01.fbx'),
        '--output', (Join-Path $repoRoot 'Res')
    )
    Invoke-Checked $assetCli @(
        'import', '--asset-id', 'TEST_AnimRig4_01',
        '--mesh', (Join-Path $testDataRoot 'TEST_AnimRig4_01_Mesh.fbx'),
        '--clip', ('Idle=' + (Join-Path $testDataRoot 'TEST_AnimRig4_01_Idle.fbx')),
        '--clip', ('Bend=' + (Join-Path $testDataRoot 'TEST_AnimRig4_01_Bend.fbx')),
        '--clip', ('RootMotion=' + (Join-Path $testDataRoot 'TEST_AnimRig4_01_RootMotion.fbx')),
        '--output', (Join-Path $repoRoot 'Res')
    )

    $environmentExport = Join-Path $repoRoot 'Assets\Export\Environment'
    $environmentRuntime = Join-Path $repoRoot 'Res\Textures\Environment'
    $fallbackRuntime = Join-Path $repoRoot 'Res\Textures\Fallback'
    New-Item -ItemType Directory -Force -Path $environmentRuntime, $fallbackRuntime | Out-Null
    $cubeIntermediate = Join-Path $environmentExport 'ENV_FantasySky_01.dds'
    $faceNames = @('px', 'nx', 'py', 'ny', 'pz', 'nz') | ForEach-Object {
        Join-Path $environmentExport "ENV_FantasySky_01_$_.png"
    }
    Invoke-Checked $texassemble (@('cube', '-y', '-srgb', '-o', $cubeIntermediate) + $faceNames)
    Invoke-Checked $texconv @('-y', '-m', '0', '-f', 'BC7_UNORM_SRGB', '-o', $environmentRuntime, $cubeIntermediate)
    Invoke-Checked $texconv @('-y', '-m', '0', '-f', 'BC7_UNORM_SRGB', '-o', $fallbackRuntime,
        (Join-Path $environmentExport 'TEX_Checkerboard.png'))

    $testTextureRuntime = Join-Path $repoRoot 'Res\Textures\Test'
    New-Item -ItemType Directory -Force -Path $testTextureRuntime | Out-Null
    $testTextureConversions = @(
        @('TEX_TEST_UVGrid_512.png', 'BC7_UNORM_SRGB'),
        @('TEX_TEST_NonSquare_256x128.png', 'BC7_UNORM_SRGB'),
        @('TEX_TEST_NormalRG_256x128.png', 'BC5_UNORM'),
        @('TEX_TEST_SpecularRamp_256x128.png', 'BC4_UNORM')
    )
    foreach ($conversion in $testTextureConversions) {
        Invoke-Checked $texconv @('-y', '-m', '0', '-f', $conversion[1], '-o', $testTextureRuntime,
            (Join-Path $testDataRoot "Textures\$($conversion[0])"))
    }

    $hqTerrainSource = Join-Path $repoRoot 'Assets\Blender\Cinematic\Textures\Terrain'
    $hqTerrainRuntime = Join-Path $repoRoot 'Res\Textures\TerrainHQ'
    New-Item -ItemType Directory -Force -Path $hqTerrainRuntime | Out-Null
    foreach ($textureId in @('TEX_HQ_GrassRock', 'TEX_HQ_ForestSoil', 'TEX_HQ_CliffRock', 'TEX_HQ_Snow')) {
        Invoke-Checked $texconv @('-y', '-m', '0', '-f', 'BC7_UNORM_SRGB', '-o', $hqTerrainRuntime,
            (Join-Path $hqTerrainSource "${textureId}_Albedo.png"))
    }

    $runtimeModelAssets = @($staticAssets + 'SK_StoneGolem_01' + 'TEST_StaticMaterials_01' + 'TEST_AnimRig4_01')
    $materialTextureConversions = @(
        @{ Element = 'DiffuseFile'; Format = 'BC7_UNORM_SRGB' },
        @{ Element = 'NormalFile'; Format = 'BC5_UNORM' },
        @{ Element = 'SpecularFile'; Format = 'BC4_UNORM' }
    )
    foreach ($assetId in $runtimeModelAssets) {
        $assetDirectory = Join-Path $repoRoot "Res\Models\$assetId"
        $materialPath = Join-Path $assetDirectory "$assetId.materials.xml"
        [xml]$materials = Get-Content -LiteralPath $materialPath
        foreach ($material in $materials.Materials.Material) {
            foreach ($conversion in $materialTextureConversions) {
                $textureNode = $material.SelectSingleNode($conversion.Element)
                if ($null -eq $textureNode -or [string]::IsNullOrWhiteSpace($textureNode.InnerText)) {
                    continue
                }
                $sourceTexture = Join-Path $assetDirectory $textureNode.InnerText
                Invoke-Checked $texconv @('-y', '-m', '0', '-f', $conversion.Format, '-o', $assetDirectory,
                    $sourceTexture)
                $textureNode.InnerText = [IO.Path]::ChangeExtension($textureNode.InnerText, '.dds')
            }
        }
        $settings = [System.Xml.XmlWriterSettings]::new()
        $settings.Indent = $true
        $settings.Encoding = [System.Text.UTF8Encoding]::new($false)
        $writer = [System.Xml.XmlWriter]::Create($materialPath, $settings)
        try { $materials.Save($writer) } finally { $writer.Dispose() }
    }

    Invoke-Checked $msbuild @(
        (Join-Path $solutionRoot 'MapDocumentCli\MapDocumentCli.vcxproj'),
        '/m', '/t:Build', "/p:Configuration=$Configuration", '/p:Platform=x64', '/v:minimal'
    )
    Invoke-Checked (Join-Path $repoRoot "output\MapDocumentCli\$Configuration\MapDocumentCli.exe") @(
        'create-cinematic-showcase', '--output',
        (Join-Path $repoRoot 'Res\MapData\CinematicPortfolio.dxmap')
    )

    Write-Host 'Asset build complete: Blender sources -> FBX -> AssetPipeline -> BC-compressed DDS -> cinematic map.'
}
finally {
    Pop-Location
}
