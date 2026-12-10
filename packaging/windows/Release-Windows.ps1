[CmdletBinding()]
param(
    [ValidateSet('Stage', 'Smoke', 'Preview', 'Release')] [string]$Mode = 'Preview',
    [ValidateSet('Full', 'WithoutAAX')] [string]$Profile = 'WithoutAAX',
    [string]$StageDirectory,
    [switch]$CheckInstaller,
    [string]$UpdateTestRepository
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

function Invoke-Checked([string]$Program, [string[]]$Arguments) {
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program failed (exit code $LASTEXITCODE)." }
}

function Write-Inventory([string]$Directory) {
    $Directory = (Get-Item -LiteralPath $Directory).FullName
    Get-ChildItem -LiteralPath $Directory -File -Recurse -Force | Sort-Object FullName | ForEach-Object {
        $relative = $_.FullName.Substring($Directory.Length + 1).Replace('\', '/')
        "$( (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash )  $relative"
    }
}

function Assert-Layout([string]$Directory) {
    $names = @(Get-ChildItem -LiteralPath $Directory -Force | Select-Object -ExpandProperty Name)
    if (@(Compare-Object @($formats + 'Notices') $names).Count -ne 0) { throw 'The staged format folders do not match the selected profile.' }
    foreach ($file in @($binaries.Values) + 'Notices/LoudnessControl-Notices.txt') {
        if (-not (Test-Path -LiteralPath (Join-Path $Directory $file) -PathType Leaf)) { throw "Missing staged file: $file" }
    }
}

function Assert-TrustedSignature([string]$File) {
    # /tw warns on missing timestamps. Treat any SignTool warning exit code as a failure.
    Invoke-Checked $signTool @('verify', '/pa', '/v', '/tw', $File)
}

function Invoke-LocalAdapter([string]$Path, [string]$File) {
    # Adapters run in a child process and must signal failure with a nonzero exit code.
    Invoke-Checked $powershell @('-NoProfile', '-NonInteractive', '-File', $Path, $File)
}

if ($Mode -in @('Smoke', 'Preview') -and $Profile -eq 'Full') { throw 'Unsigned installers require the WithoutAAX profile.' }
if ($Mode -eq 'Stage' -and $StageDirectory) { throw 'Stage always builds from the checked-out commit.' }
if ($Mode -ne 'Stage' -and $CheckInstaller) { throw 'CheckInstaller is a Stage option.' }
if ($UpdateTestRepository -and ($Mode -ne 'Smoke' -or $StageDirectory -or $UpdateTestRepository -cnotmatch '^[A-Za-z0-9-]+/[A-Za-z0-9_-][A-Za-z0-9._-]*$')) {
    throw 'UpdateTestRepository requires an owner/repo value and a local Smoke build.'
}
$previousScope = $env:LOUDNESS_CMAKE_SCOPE
$transcribing = $false
Push-Location -LiteralPath (Join-Path $PSScriptRoot '../..')
try {
    $root = (Get-Location).Path
    if ($StageDirectory) { $StageDirectory = (Get-Item -LiteralPath $StageDirectory).FullName }
    $project = Get-Content -Raw -LiteralPath CMakeLists.txt
    $versions = [regex]::Matches($project, '(?m)^[ \t]*project\(LoudnessControl[ \t]+VERSION[ \t]+((?:0|[1-9][0-9]{0,2})\.(?:0|[1-9][0-9]{0,2})\.(?:0|[1-9][0-9]{0,2}))(?=[ \t]+LANGUAGES\b)')
    if ($versions.Count -ne 1) { throw 'Expected one valid CMake project version.' }
    $version = $versions[0].Groups[1].Value
    if (@($version.Split('.') | Where-Object { [int]$_ -gt 255 }).Count -ne 0) { throw 'CMake project version fields must be at most 255.' }
    $tag = "v$version"
    $commit = Invoke-Checked git @('rev-parse', 'HEAD')
    if ((Invoke-Checked git @('tag', '--list', $tag, '--points-at', 'HEAD')) -cne $tag) { throw "Check out the release commit tagged $tag." }
    # Local refs can give the same pinned commit a different describe suffix.
    $submodules = @(Invoke-Checked git @('submodule', 'status', '--recursive') | ForEach-Object { $_ -replace ' \([^)]*\)$', '' })
    if (-not ($submodules -match ' JUCE( |$)') -or ($submodules -match '^[-+U]')) { throw 'Initialise and use the pinned recursive submodules.' }
    if (Invoke-Checked git @('status', '--porcelain', '--ignore-submodules=none')) { throw 'Release requires a clean checkout and submodules.' }

    $formats = @('VST3', 'Standalone')
    $binaries = @{
        VST3 = 'VST3/LoudnessControl.vst3/Contents/x86_64-win/LoudnessControl.vst3'
        Standalone = 'Standalone/LoudnessControl.exe'
    }
    if ($Profile -eq 'Full') {
        $formats += 'AAX'
        $binaries.AAX = 'AAX/LoudnessControl.aaxplugin/Contents/x64/LoudnessControl.aaxplugin'
    }
    $runName = "windows-$version-" + [guid]::NewGuid().ToString('N').Substring(0, 12)
    $run = Join-Path $root "build/release/$runName"
    $stage = Join-Path $run 'stage'
    $payload = Join-Path $stage 'payload'
    New-Item -ItemType Directory -Path $stage | Out-Null
    Start-Transcript -LiteralPath (Join-Path $run 'build.log') | Out-Null
    $transcribing = $true
    Write-Host "Tag: $tag`nCommit: $commit`nSubmodules:`n$($submodules -join "`n")`nMode: $Mode`nFormats: $($formats -join ',')`nPowerShell: $($PSVersionTable.PSVersion)"
    Invoke-Checked git @('--version')
    Invoke-Checked cmake @('--version')

    if ($Mode -ne 'Stage' -or $CheckInstaller) {
        $iscc = $env:LC_WINDOWS_ISCC
        if (-not $iscc) { $iscc = Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6/ISCC.exe' }
        if (-not (Test-Path -LiteralPath $iscc -PathType Leaf)) { throw 'Set LC_WINDOWS_ISCC to ISCC.exe.' }
        # ISCC reports the actual compiler version on a normal compile.
        if ($Mode -eq 'Release') {
            $signTool = $env:LC_WINDOWS_SIGNTOOL
            if (-not $signTool) { $signTool = 'signtool.exe' }
            $signTool = (Get-Command $signTool -CommandType Application).Source
            Write-Host "SignTool: $((Get-Item -LiteralPath $signTool).VersionInfo.FileVersion)"
            $powershell = (Get-Command powershell.exe -CommandType Application).Source
            $adapters = @('LC_WINDOWS_SIGN')
            if ($Profile -eq 'Full') { $adapters += @('LC_WINDOWS_PACE_SIGN', 'LC_WINDOWS_PACE_VERIFY') }
            foreach ($name in $adapters) {
                $path = [Environment]::GetEnvironmentVariable($name)
                if (-not $path -or -not [IO.Path]::IsPathRooted($path) -or -not (Test-Path -LiteralPath $path -PathType Leaf)) {
                    throw "Set $name to the absolute path of your local PowerShell adapter."
                }
            }
        }
    }

    if ($StageDirectory) {
        $metadata = Get-Content -Raw -LiteralPath (Join-Path $StageDirectory 'stage.json') | ConvertFrom-Json
        if ($metadata.tag -cne $tag -or $metadata.commit -cne $commit -or $metadata.profile -cne $Profile -or
            ($metadata.submodules -join "`n") -cne ($submodules -join "`n")) { throw 'Stage metadata does not match this tag, checkout and profile.' }
        $inputPayload = Join-Path $StageDirectory 'payload'
        Assert-Layout $inputPayload
        $expected = @(Get-Content -LiteralPath (Join-Path $StageDirectory 'SHA256SUMS.txt'))
        Copy-Item -LiteralPath $inputPayload -Destination $payload -Recurse -Force
        if (($expected -join "`n") -cne (@(Write-Inventory $payload) -join "`n")) { throw 'Stage file inventory or SHA-256 mismatch.' }
        Write-Host "Verified stage from $StageDirectory"
    }
    else {
        $env:LOUDNESS_CMAKE_SCOPE = "release/$runName/"
        Invoke-Checked cmake @('--preset', 'windows', "-DLOUDNESS_FORMATS=$($formats -join ';')",
            '-DLOUDNESS_COPY_PLUGIN_AFTER_BUILD=OFF', "-DLOUDNESS_UPDATE_TEST_REPOSITORY=$UpdateTestRepository")
        $targets = @($formats | ForEach-Object { "LoudnessControl_$_" })
        Invoke-Checked cmake (@('--build', '--preset', 'windows-release', '--target') + $targets + '--parallel')
        $artifacts = Join-Path $run 'cmake/windows/LoudnessControl_artefacts/Release'
        $products = @{ VST3 = 'LoudnessControl.vst3'; AAX = 'LoudnessControl.aaxplugin'; Standalone = 'LoudnessControl.exe' }
        foreach ($format in $formats) {
            $destination = Join-Path $payload $format
            New-Item -ItemType Directory -Path $destination -Force | Out-Null
            Copy-Item -LiteralPath (Join-Path $artifacts "$format/$($products[$format])") -Destination $destination -Recurse -Force
        }
        Invoke-Checked cmake @("-DOUTPUT_DIR=$(Join-Path $payload 'Notices')", "-DFORMATS=$($formats -join ';')", '-P', 'packaging/Notices.cmake')
        Assert-Layout $payload
    }

    if ($Mode -eq 'Stage') {
        if ($CheckInstaller) {
            $check = @('/O-', "/O$run", "/DReleaseVersion=$version", "/DPayloadRoot=$payload")
            if ($Profile -eq 'Full') { $check += '/DWithAAX' }
            Invoke-Checked $iscc ($check + (Join-Path $PSScriptRoot 'LoudnessControl.iss'))
        }
        @{ tag = $tag; commit = $commit; profile = $Profile; submodules = $submodules; formats = $formats } |
            ConvertTo-Json | Set-Content -LiteralPath (Join-Path $stage 'stage.json') -Encoding UTF8
        Write-Inventory $payload | Set-Content -LiteralPath (Join-Path $stage 'SHA256SUMS.txt') -Encoding UTF8
        Write-Host "Unsigned stage: $stage"
        if ($env:GITHUB_OUTPUT) { "stage=$stage" >> $env:GITHUB_OUTPUT; "log=$run\build.log" >> $env:GITHUB_OUTPUT }
        return
    }

    if ($Mode -eq 'Release') {
        foreach ($format in $formats) {
            if ($format -eq 'AAX') {
                # The owner adapter performs the entire approved PACE and Authenticode sequence.
                Invoke-LocalAdapter $env:LC_WINDOWS_PACE_SIGN (Join-Path $payload 'AAX/LoudnessControl.aaxplugin')
            }
            else { Invoke-LocalAdapter $env:LC_WINDOWS_SIGN (Join-Path $payload $binaries[$format]) }
        }
        Assert-Layout $payload
        foreach ($binary in $binaries.Values) { Assert-TrustedSignature (Join-Path $payload $binary) }
        if ($Profile -eq 'Full') { Invoke-LocalAdapter $env:LC_WINDOWS_PACE_VERIFY (Join-Path $payload 'AAX/LoudnessControl.aaxplugin') }
    }

    $outputName = "LoudnessControl-$version-Windows-x64"
    if ($Mode -eq 'Smoke') { $outputName += '-SMOKE' }
    $pending = Join-Path $run 'pending'
    New-Item -ItemType Directory -Path $pending | Out-Null
    $arguments = @("/DReleaseVersion=$version", "/DPayloadRoot=$payload", "/O$pending", "/F$outputName")
    if ($Profile -eq 'Full') { $arguments += '/DWithAAX' }
    $innoSigns = $Mode -eq 'Release' -and $env:LC_WINDOWS_SIGN_OUTER_ONLY -ne '1'
    if ($innoSigns) {
        $arguments += '/DSignInno'
        $arguments += '/SLoudnessControlPublisher=powershell.exe -NoProfile -NonInteractive -File $q' + $env:LC_WINDOWS_SIGN.Replace('$', '$$') + '$q $f'
    }
    Invoke-Checked $iscc ($arguments + (Join-Path $PSScriptRoot 'LoudnessControl.iss'))
    $installer = Join-Path $pending "$outputName.exe"
    if ($Mode -eq 'Release') {
        if (-not $innoSigns) { Invoke-LocalAdapter $env:LC_WINDOWS_SIGN $installer }
        else {
            $uninstaller = @(Get-ChildItem -LiteralPath $pending -File -Filter 'uninst-*.e32')
            if ($uninstaller.Count -ne 1) { throw 'Expected one Inno signed uninstaller.' }
            Assert-TrustedSignature $uninstaller[0].FullName
        }
        Assert-TrustedSignature $installer
    }
    Move-Item -LiteralPath $installer -Destination $run
    $installer = Join-Path $run "$outputName.exe"
    $checksum = "$installer.sha256"
    $hash = (Get-FileHash -LiteralPath $installer -Algorithm SHA256).Hash
    "$hash  $outputName.exe" | Set-Content -LiteralPath $checksum -Encoding ASCII
    if ($env:GITHUB_OUTPUT -and $Mode -eq 'Preview') {
        "installer=$installer" >> $env:GITHUB_OUTPUT
        "checksum=$checksum" >> $env:GITHUB_OUTPUT
        "log=$run\build.log" >> $env:GITHUB_OUTPUT
    }
    Write-Host "Installer and build log: $run`nShipped formats: $($formats -join ',')"
}
finally {
    if ($transcribing) { Stop-Transcript | Out-Null }
    $env:LOUDNESS_CMAKE_SCOPE = $previousScope
    Pop-Location
}
