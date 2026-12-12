[CmdletBinding()]
param([string]$Version)

$ErrorActionPreference = 'Stop'

function Invoke-Checked([string]$Program, [string[]]$Arguments) {
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program failed (exit code $LASTEXITCODE)." }
}

$iscc = $env:LC_WINDOWS_ISCC
if (-not $iscc) { $iscc = Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6/ISCC.exe' }
if (-not (Test-Path -LiteralPath $iscc -PathType Leaf)) { throw 'Install Inno Setup 6 or set LC_WINDOWS_ISCC to ISCC.exe.' }
$iscc = (Get-Item -LiteralPath $iscc).FullName

$previousScope = $env:LOUDNESS_CMAKE_SCOPE
$buildLock = $null
Push-Location -LiteralPath $PSScriptRoot
try {
    $output = Join-Path $PSScriptRoot 'build/installer'
    $pending = Join-Path $output 'pending'
    New-Item -ItemType Directory -Path $pending -Force | Out-Null
    $buildLock = [IO.File]::Open((Join-Path $PSScriptRoot 'build/windows-build.lock'), 'OpenOrCreate', 'Write', 'None')
    $env:LOUDNESS_CMAKE_SCOPE = 'installer/'
    $buildArguments = @{ ForInstaller = $true }
    if ($PSBoundParameters.ContainsKey('Version')) { $buildArguments.Version = $Version }
    $build = & (Join-Path $PSScriptRoot 'BuildWithoutInstaller.ps1') @buildArguments
    $version = $build.Version
    $notices = Join-Path $output 'Notices'
    $name = "LoudnessControl-$version"
    $sourceArchive = "$name-source.zip"
    $sourceUrl = "https://github.com/JaimeShirazi/LoudnessControl/releases/download/v$version/$sourceArchive"

    Invoke-Checked cmake @("-DOUTPUT_DIR=$notices", '-DFORMATS=VST3;Standalone;AAX',
        "-DLOUDNESS_SOURCE_URL=$sourceUrl", '-P', 'cmake/Notices.cmake')

    # Include build inputs and the vendored SDKs. Leave test recordings and local build files out.
    $sourceFiles = @('Build.ps1', 'BuildWithoutInstaller.ps1', 'CMakeLists.txt', 'CMakePresets.json',
        'LICENSE.txt', 'README.md', 'Source', 'Resources', 'cmake', 'Windows/LoudnessControl.iss',
        'DSPTests/LoudnessControlCLI.cpp', 'JUCE/CMakeLists.txt', 'JUCE/LICENSE.md', 'JUCE/JUCE.spdx.json',
        'JUCE/modules', 'JUCE/extras/Build')
    $sourceFiles += @(Get-ChildItem -LiteralPath 'DSPTests' -File -Filter '*.h' | ForEach-Object { "DSPTests/$($_.Name)" })
    Invoke-Checked cmake (@('-E', 'tar', 'cf', (Join-Path $pending $sourceArchive), '--format=zip', '--') + $sourceFiles)

    $installer = "$name-Windows-x64"
    Invoke-Checked $iscc @("/DReleaseVersion=$version", "/DPayloadRoot=$($build.Output)",
        "/DNoticesFile=$(Join-Path $notices 'LoudnessControl-Notices.txt')", "/O$pending", "/F$installer",
        (Join-Path $PSScriptRoot 'Windows/LoudnessControl.iss'))
    Move-Item -LiteralPath (Join-Path $pending $sourceArchive) -Destination $output -Force
    Move-Item -LiteralPath (Join-Path $pending "$installer.exe") -Destination $output -Force

    Write-Host "`nInstaller: $(Join-Path $output "$installer.exe")"
    Write-Host "Source:    $(Join-Path $output $sourceArchive)"
    Write-Host "For GitHub Releases, attach both files to v$version."
    Write-Host 'Release notes: Formats-Windows: VST3, Standalone, AAX'
}
finally {
    if ($buildLock) { $buildLock.Dispose() }
    $env:LOUDNESS_CMAKE_SCOPE = $previousScope
    Pop-Location
}
