param(
    [string]$Version,
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Release',
    [ValidateSet('All', 'VST3', 'AAX', 'Standalone')]
    [string]$Format = 'All'
)

$ErrorActionPreference = 'Stop'

function Invoke-Checked {
    param([string]$Program, [string[]]$Arguments)
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "$Program failed (exit code $LASTEXITCODE)."
    }
}

Push-Location -LiteralPath $PSScriptRoot
try {
    Get-Command git, cmake -CommandType Application | Out-Null

    $cmakeFile = Join-Path $PSScriptRoot 'CMakeLists.txt'
    $contents = [System.IO.File]::ReadAllText($cmakeFile)
    $pattern = '(?m)^[ \t]*project\([ \t]*LoudnessControl[ \t]+VERSION[ \t]+(?<version>\d+\.\d+\.\d+)(?=[ \t]+LANGUAGES\b)'
    $matchesFound = [regex]::Matches($contents, $pattern)
    if ($matchesFound.Count -ne 1) {
        throw 'Expected exactly one LoudnessControl project version in CMakeLists.txt.'
    }
    $versionGroup = $matchesFound[0].Groups['version']
    $currentVersion = $versionGroup.Value

    if (-not $PSBoundParameters.ContainsKey('Version')) {
        $Version = Read-Host "Build version [$currentVersion] (Enter to keep)"
        if ([string]::IsNullOrWhiteSpace($Version)) {
            $Version = $currentVersion
        }
    }

    $Version = $Version.Trim()
    if ($Version -notmatch '^(0|[1-9][0-9]{0,2})\.(0|[1-9][0-9]{0,2})\.(0|[1-9][0-9]{0,2})$' -or
        @($Version.Split('.') | Where-Object { [int]$_ -gt 255 }).Count -gt 0) {
        throw 'Use MAJOR.MINOR.PATCH with each component between 0 and 255 (no leading zeros).'
    }

    Write-Host 'Initialising pinned JUCE dependencies...'
    Invoke-Checked -Program git -Arguments @('submodule', 'update', '--init', '--recursive')

    if ($Version -cne $currentVersion) {
        $contents = $contents.Remove($versionGroup.Index, $versionGroup.Length).Insert($versionGroup.Index, $Version)
        [System.IO.File]::WriteAllText($cmakeFile, $contents, [System.Text.UTF8Encoding]::new($false))
        Write-Host "Project version updated: $currentVersion -> $Version"
    }

    Write-Host "Configuring Windows build (v$Version)..."
    Invoke-Checked -Program cmake -Arguments @('--preset', 'windows')

    $preset = 'windows-' + $Configuration.ToLowerInvariant()
    $target = @{
        All = 'LoudnessControl_All'
        VST3 = 'LoudnessControl_VST3'
        AAX = 'LoudnessControl_AAX'
        Standalone = 'LoudnessControl_Standalone'
    }[$Format]
    Write-Host "Building $target ($Configuration)..."
    Invoke-Checked -Program cmake -Arguments @('--build', '--preset', $preset, '--target', $target, '--parallel')

    $output = Join-Path $PSScriptRoot "build\cmake\windows\LoudnessControl_artefacts\$Configuration"
    Write-Host "`nBuild succeeded: v$Version ($Configuration, $Format)" -ForegroundColor Green
    Write-Host "Output: $output"
}
finally {
    Pop-Location
}
