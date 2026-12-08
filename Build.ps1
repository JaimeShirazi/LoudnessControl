param(
    [string]$Version,
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Release',
    [ValidateSet('All', 'VST3', 'AAX', 'Standalone', 'MicDriver')]
    [string]$Format = 'All',
    [switch]$TestSignMicDriver,
    [switch]$InstallMicDriver
)

$ErrorActionPreference = 'Stop'

$includesDriver = $Format -in @('All', 'Standalone', 'MicDriver')
if (($TestSignMicDriver -or $InstallMicDriver) -and -not $includesDriver) {
    throw 'Use -Format Standalone, MicDriver or All with the microphone driver switches.'
}

# Only the VST3 copy and driver staging require administrator rights.
$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (($Format -in @('All', 'VST3')) -and -not $isAdmin) {
    $arguments = @(
        '-NoProfile'
        '-ExecutionPolicy', 'Bypass'
        '-File', "`"$PSCommandPath`""
        '-Configuration', $Configuration
        '-Format', $Format
    )
    if ($TestSignMicDriver) { $arguments += '-TestSignMicDriver' }
    if ($InstallMicDriver) { $arguments += '-InstallMicDriver' }

    if ($PSBoundParameters.ContainsKey('Version')) {
        $Version = $Version.Trim()

        if ($Version -notmatch '^[0-9]+\.[0-9]+\.[0-9]+$') {
            throw 'Use MAJOR.MINOR.PATCH for the version.'
        }

        $arguments += @('-Version', $Version)
    }

    $process = Start-Process powershell.exe `
        -Verb RunAs `
        -ArgumentList $arguments `
        -Wait `
        -PassThru

    exit $process.ExitCode
}

function Invoke-Checked {
    param([string]$Program, [string[]]$Arguments)
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "$Program failed (exit code $LASTEXITCODE)."
    }
}

Push-Location -LiteralPath $PSScriptRoot
try {
    if ($includesDriver) {
        & "$PSScriptRoot\Windows\VirtualMic\BuildDriver.ps1" -Configuration $Configuration `
            -TestSign:($TestSignMicDriver -or $InstallMicDriver) -Install:$InstallMicDriver
        if ($Format -eq 'MicDriver') { return }
    }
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

    if ($Format -in @('All', 'VST3')) {
        $source = Join-Path $output 'VST3\LoudnessControl.vst3'
        $installRoot = Join-Path $env:CommonProgramFiles 'VST3'
        $destination = Join-Path $installRoot 'LoudnessControl.vst3'

        if (-not (Test-Path -LiteralPath $source -PathType Container)) {
            throw "Built VST3 bundle not found: $source"
        }

        Write-Host "`nInstalling VST3 plugin..."

        New-Item -ItemType Directory -Path $installRoot -Force | Out-Null

        $installId = [Guid]::NewGuid().ToString('N')
        $staging = Join-Path $installRoot "LoudnessControl.staging-$installId"
        $backup = Join-Path $installRoot "LoudnessControl.backup-$installId"

        try {
            Copy-Item -LiteralPath $source -Destination $staging -Recurse -Force

            if (Test-Path -LiteralPath $destination) {
                Move-Item -LiteralPath $destination -Destination $backup
            }

            try {
                Move-Item -LiteralPath $staging -Destination $destination
            }
            catch {
                if (Test-Path -LiteralPath $backup) {
                    Move-Item -LiteralPath $backup -Destination $destination
                }
                throw
            }

            if (Test-Path -LiteralPath $backup) {
                Remove-Item -LiteralPath $backup -Recurse -Force
            }

            Write-Host 'VST3 installation succeeded.' -ForegroundColor Green
            Write-Host "Installed: $destination"
        }
        finally {
            if (Test-Path -LiteralPath $staging) {
                Remove-Item -LiteralPath $staging -Recurse -Force
            }
        }
    }
}
finally {
    Pop-Location
}
