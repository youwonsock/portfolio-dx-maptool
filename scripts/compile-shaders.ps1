[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Debug'
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$shaderRoot = Join-Path $repoRoot 'Res\Shader'
$fxc = Get-ChildItem 'C:\Program Files (x86)\Windows Kits\10\bin\*\x64\fxc.exe' |
    Sort-Object FullName -Descending | Select-Object -First 1
if (-not $fxc) {
    throw 'fxc.exe was not found. Install the Windows 10/11 SDK shader tools.'
}

$outputRoot = Join-Path $repoRoot "output\shaders\$Configuration"
New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null
$failures = @()
foreach ($shader in (Get-ChildItem -LiteralPath $shaderRoot -Filter '*.fx' -Recurse | Sort-Object FullName)) {
    $relative = [IO.Path]::GetRelativePath($shaderRoot, $shader.FullName)
    $outputName = ($relative -replace '[\\/:*?"<>| ]', '_') + '.fxo'
    $messages = & $fxc.FullName /nologo /T fx_5_0 /Zpr /Gec /I $shader.DirectoryName /I $shaderRoot `
        /Fo (Join-Path $outputRoot $outputName) $shader.FullName 2>&1
    if ($LASTEXITCODE -ne 0) {
        $failures += $relative
        Write-Host "FAIL $relative"
        $messages | Write-Host
    }
    else {
        Write-Host "PASS $relative"
    }
}
if ($failures.Count -gt 0) {
    throw "Shader compilation failed: $($failures -join ', ')"
}
Write-Host "Compiled all Effects11 shaders for $Configuration."
