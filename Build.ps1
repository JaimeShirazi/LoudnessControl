[CmdletBinding()]
param(
    [string]$Version,
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Release',
    [ValidateSet('All', 'VST3', 'AAX', 'Standalone')]
    [string]$Format = 'All',
    [Parameter(DontShow)][switch]$ActivateBuildWindow
)

$ErrorActionPreference = 'Stop'

function Invoke-Checked([string]$Program, [string[]]$Arguments) {
    & $Program @Arguments | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "$Program failed (exit code $LASTEXITCODE)." }
}

function Request-BuildWindowFocus {
    try {
        $windowTitle = "Loudness Control build [$PID]"
        $Host.UI.RawUI.WindowTitle = $windowTitle
        $shell = New-Object -ComObject WScript.Shell
        # Give the terminal a short time to display its new title after elevation.
        for ($attempt = 0; $attempt -lt 5; $attempt++) {
            if ($shell.AppActivate($windowTitle) -or $shell.AppActivate("Administrator: $windowTitle")) { break }
            Start-Sleep -Milliseconds 100
        }
    }
    catch { } # Focus depends on the terminal and Windows foreground rules.
}

function Set-BuildStage([int]$Step, [string]$Message) {
    $status = "[$Step/$totalSteps] $Message"
    Write-Host ''
    if ($null -ne $originalWindowTitle) {
        Write-Host " BUILD $status " -ForegroundColor Black -BackgroundColor Cyan
        try { $Host.UI.RawUI.WindowTitle = "Build $status - Loudness Control" }
        catch { }
    }
    else { Write-Host "BUILD $status" }
    if ($supportsTerminalSequences) {
        # Keep the progress indicator outside the command output and its scrollback.
        $percent = [math]::Floor(100 * ($Step - 1) / $totalSteps)
        Write-Host -NoNewline "$escape]9;4;1;$percent$bell"
    }
}

function Read-BuildChoice([string]$Prompt, [bool]$Default = $false) {
    $choices = if ($Default) { '[Y/n]' } else { '[y/N]' }
    do {
        $answer = ([string](Read-Host "$Prompt $choices")).Trim()
        if ($answer -eq '') { return $Default }
        if ($answer -match '^y(es)?$') { return $true }
        if ($answer -match '^n(o)?$') { return $false }
        Write-Host 'Enter yes or no.'
    } while ($true)
}

function Invoke-PluginBuild([string]$Version, [switch]$ForInstaller) {
    Get-Command cmake -CommandType Application | Out-Null
    $cmakeFile = Join-Path $PSScriptRoot 'CMakeLists.txt'
    $contents = [IO.File]::ReadAllText($cmakeFile)
    $pattern = '(?m)^[ \t]*project\([ \t]*LoudnessControl[ \t]+VERSION[ \t]+(?<version>\d+\.\d+\.\d+)(?=[ \t]+LANGUAGES\b)'
    $matchesFound = [regex]::Matches($contents, $pattern)
    if ($matchesFound.Count -ne 1) {
        throw 'Expected exactly one LoudnessControl project version in CMakeLists.txt.'
    }
    $versionGroup = $matchesFound[0].Groups['version']
    $currentVersion = $versionGroup.Value
    if (-not $PSBoundParameters.ContainsKey('Version')) {
        $Version = Read-Host "Build version [$currentVersion] (Enter to keep)"
        if ([string]::IsNullOrWhiteSpace($Version)) { $Version = $currentVersion }
    }

    $Version = $Version.Trim()
    if ($Version -notmatch '^(0|[1-9][0-9]{0,2})\.(0|[1-9][0-9]{0,2})\.(0|[1-9][0-9]{0,2})$' -or
        @($Version.Split('.') | Where-Object { [int]$_ -gt 255 }).Count -gt 0) {
        throw 'Use MAJOR.MINOR.PATCH with each component between 0 and 255 (no leading zeros).'
    }

    if (-not (Test-Path -LiteralPath 'JUCE/CMakeLists.txt' -PathType Leaf) -or
        -not (Test-Path -LiteralPath 'ThirdParty/HarfBuzz/src/harfbuzz-subset.cc' -PathType Leaf)) {
        if ($ForInstaller -or -not (Test-Path -LiteralPath '.git')) {
            throw 'Build dependencies are missing. Run git submodule update --init --recursive or extract the complete source archive.'
        }
        Write-Host 'Initialising pinned build dependencies...'
        Invoke-Checked git @('submodule', 'update', '--init', '--recursive')
    }

    if ($Version -cne $currentVersion) {
        $contents = $contents.Remove($versionGroup.Index, $versionGroup.Length).Insert($versionGroup.Index, $Version)
        [IO.File]::WriteAllText($cmakeFile, $contents, [Text.UTF8Encoding]::new($false))
        Write-Host "Project version updated: $currentVersion -> $Version"
    }

    Write-Host "Configuring Windows build (v$Version)..."
    $configure = @('--preset', 'windows')
    if ($ForInstaller) { $configure += '-DLOUDNESS_UPDATE_TEST_REPOSITORY=' }
    Invoke-Checked cmake $configure

    $preset = 'windows-' + $Configuration.ToLowerInvariant()
    $target = @{
        All = 'LoudnessControl_All'
        VST3 = 'LoudnessControl_VST3'
        AAX = 'LoudnessControl_AAX'
        Standalone = 'LoudnessControl_Standalone'
    }[$Format]
    Write-Host "Building $target ($Configuration)..."
    Invoke-Checked cmake @('--build', '--preset', $preset, '--target', $target, '--parallel')

    $artefacts = Join-Path $PSScriptRoot "build/$($env:LOUDNESS_CMAKE_SCOPE)cmake/windows/LoudnessControl_artefacts/$Configuration"
    return @{ Version = $Version; Output = (Get-Item -LiteralPath $artefacts).FullName }
}

function Install-PluginBundle([string]$Source, [string]$Root) {
    if (-not (Test-Path -LiteralPath $Source -PathType Container)) { throw "Built bundle not found: $Source" }
    $Root = (Get-Item -LiteralPath $Root).FullName
    $bundle = Split-Path -Leaf $Source
    $destination = Join-Path $Root $bundle
    $installId = [Guid]::NewGuid().ToString('N')
    $staging = Join-Path $Root "$bundle.staging-$installId"
    $backup = Join-Path $Root "$bundle.backup-$installId"
    foreach ($path in @($destination, $staging, $backup)) {
        if ([IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($path)) -ne $Root) {
            throw "Bundle path is outside the installation directory: $path"
        }
    }

    try {
        Copy-Item -LiteralPath $Source -Destination $staging -Recurse -Force
        $previousBundle = $null
        if (Test-Path -LiteralPath $destination) {
            $previousBundle = Get-Item -LiteralPath $destination -Force
            if ($previousBundle.PSIsContainer) { [IO.Directory]::Move($destination, $backup) }
            else { [IO.File]::Move($destination, $backup) }
        }
        try {
            [IO.Directory]::Move($staging, $destination)
        }
        catch {
            if ($null -ne $previousBundle) {
                try {
                    if ($previousBundle.PSIsContainer) { [IO.Directory]::Move($backup, $destination) }
                    else { [IO.File]::Move($backup, $destination) }
                }
                catch { throw "Could not restore $destination. The previous bundle is at $backup. $($_.Exception.Message)" }
            }
            throw
        }
        if (Test-Path -LiteralPath $backup) {
            try {
                $backupItem = Get-Item -LiteralPath $backup -Force
                if ($backupItem.PSIsContainer -and ($backupItem.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
                    [IO.Directory]::Delete($backup)
                }
                else { Remove-Item -LiteralPath $backup -Recurse -Force }
            }
            catch { Write-Warning "The new bundle is in place. Could not remove the backup at $backup. $($_.Exception.Message)" }
        }
    }
    finally {
        if (Test-Path -LiteralPath $staging) {
            Remove-Item -LiteralPath $staging -Recurse -Force -ErrorAction SilentlyContinue
        }
    }
}

function Initialize-AaxSigningConfig([string]$Path) {
    $acl = [Security.AccessControl.FileSecurity]::new()
    # Administrators own the file. Only Administrators and SYSTEM have access.
    $acl.SetSecurityDescriptorSddlForm('O:BAD:P(A;;FA;;;BA)(A;;FA;;;SY)', 'Owner, Access')
    if (Test-Path -LiteralPath $Path -PathType Leaf) {
        Set-Acl -LiteralPath $Path -AclObject $acl
        return
    }

    $account = Read-Host 'iLok username'
    $securePassword = Read-Host 'iLok password' -AsSecureString
    try {
        $fields = [ordered]@{
            iLokAccount = $account
            iLokPassword = [Net.NetworkCredential]::new('', $securePassword).Password
            PACECustomerNumber = Read-Host 'PACE customer number'
            PACECustomerName = Read-Host 'PACE customer name'
            CertificateThumbprint = Read-Host 'Authenticode certificate thumbprint'
        }
    }
    finally { $securePassword.Dispose() }

    $lines = foreach ($field in $fields.GetEnumerator()) {
        if ([string]::IsNullOrWhiteSpace($field.Value)) { throw "$($field.Key) is required." }
        $escaped = [System.Management.Automation.Language.CodeGeneration]::EscapeSingleQuotedStringContent($field.Value)
        '$' + $field.Key + " = '$escaped'"
    }

    New-Item -ItemType Directory -Path (Split-Path -Parent $Path) -Force | Out-Null
    $temporaryConfig = "$Path.$([Guid]::NewGuid().ToString('N')).tmp"
    try {
        # Apply the ACL at creation and publish the file only after the write completes.
        if ($PSVersionTable.PSEdition -eq 'Desktop') {
            $stream = [IO.FileStream]::new($temporaryConfig, 'CreateNew',
                [Security.AccessControl.FileSystemRights]::FullControl, 'None', 4096, 'None', $acl)
        }
        else {
            $stream = [IO.FileSystemAclExtensions]::Create([IO.FileInfo]::new($temporaryConfig), 'CreateNew',
                [Security.AccessControl.FileSystemRights]::FullControl, 'None', 4096, 'None', $acl)
        }
        try {
            $encoding = [Text.UTF8Encoding]::new($true)
            [byte[]]$contents = $encoding.GetPreamble() + $encoding.GetBytes(($lines -join "`r`n") + "`r`n")
            $stream.Write($contents, 0, $contents.Length)
        }
        finally { $stream.Dispose() }
        [IO.File]::Move($temporaryConfig, $Path)
    }
    finally {
        if (Test-Path -LiteralPath $temporaryConfig) {
            Remove-Item -LiteralPath $temporaryConfig -ErrorAction SilentlyContinue
        }
    }
}

function Invoke-AaxSigning([string]$WrapTool, [string]$ConfigPath, [string]$PluginPath) {
    $iLokAccount = $iLokPassword = $PACECustomerNumber = $PACECustomerName = $CertificateThumbprint = $null
    try { . $ConfigPath }
    catch { throw 'Could not load Signing/Config.secure.ps1.' }
    foreach ($field in @($iLokAccount, $iLokPassword, $PACECustomerNumber, $PACECustomerName, $CertificateThumbprint)) {
        if ([string]::IsNullOrWhiteSpace($field)) { throw 'Signing/Config.secure.ps1 is missing a required signing value.' }
    }

    $arguments = @('sign', '--account', $iLokAccount, '--password', $iLokPassword,
        '--customernumber', $PACECustomerNumber, '--customername', $PACECustomerName,
        '--signid', $CertificateThumbprint, '--productname', 'Loudness Control',
        '--in', $PluginPath, '--out', $PluginPath)
    $startInfo = [Diagnostics.ProcessStartInfo]::new()
    $startInfo.FileName = $WrapTool
    $startInfo.WorkingDirectory = $PSScriptRoot
    $startInfo.UseShellExecute = $false
    # Preserve literal quotes and trailing backslashes in Windows native arguments.
    $startInfo.Arguments = ($arguments | ForEach-Object {
        '"' + ([string]$_ -replace '(\\*)"', '$1$1\"' -replace '(\\+)$', '$1$1') + '"'
    }) -join ' '
    $process = [Diagnostics.Process]::Start($startInfo)
    try {
        $process.WaitForExit()
        if ($process.ExitCode -ne 0) { throw "wraptool failed (exit code $($process.ExitCode))." }
    }
    finally { $process.Dispose() }
}

$previousScope = $env:LOUDNESS_CMAKE_SCOPE
$buildLock = $null
$stagedAaxRoot = $null
$locationPushed = $false
$buildExitCode = 0
$originalWindowTitle = $null
$supportsTerminalSequences = $false
$revealArguments = $null
$revealDescription = $null
$escape = [char]27
$bell = [char]7
try {
    $identity = [Security.Principal.WindowsIdentity]::GetCurrent()
    try {
        $isAdministrator = ([Security.Principal.WindowsPrincipal]::new($identity)).IsInRole(
            [Security.Principal.WindowsBuiltInRole]::Administrator)
    }
    finally { $identity.Dispose() }

    if (-not $isAdministrator) {
        $powerShellExe = if ($PSVersionTable.PSEdition -eq 'Desktop') { 'powershell.exe' } else { 'pwsh.exe' }
        $elevationArguments = @('-NoLogo', '-NoProfile', '-ExecutionPolicy', (Get-ExecutionPolicy),
            '-File', ('"' + $PSCommandPath + '"'), '-ActivateBuildWindow',
            '-Configuration', $Configuration, '-Format', $Format)
        if ($PSBoundParameters.ContainsKey('Version')) {
            $Version = $Version.Trim()
            if ($Version -notmatch '^[0-9]+\.[0-9]+\.[0-9]+$') { throw 'Use MAJOR.MINOR.PATCH for the version.' }
            $elevationArguments += @('-Version', $Version)
        }

        Start-Process -FilePath (Join-Path $PSHOME $powerShellExe) -Verb RunAs -WindowStyle Normal `
            -WorkingDirectory $PSScriptRoot -ArgumentList $elevationArguments
        # The elevated process owns the build and its final pause.
        exit 0
    }

    if ($Host.Name -eq 'ConsoleHost' -and -not [Console]::IsOutputRedirected) {
        try { $originalWindowTitle = $Host.UI.RawUI.WindowTitle }
        catch { }
        if ($ActivateBuildWindow -and $null -ne $originalWindowTitle) { Request-BuildWindowFocus }
        $supportsTerminalSequences = $Host.UI.SupportsVirtualTerminal
    }

    $wrapTool = $env:LC_WINDOWS_WRAPTOOL
    if (-not $wrapTool) { $wrapTool = Join-Path $env:ProgramFiles 'PACEAntiPiracy/Eden/Fusion/Versions/6/bin/wraptool.exe' }
    $wantsAaxSigning = ($Format -in @('All', 'AAX')) -and (Test-Path -LiteralPath $wrapTool -PathType Leaf) -and
        (Read-BuildChoice 'Sign the AAX plug-in with PACE?')
    $buildInstaller = Read-BuildChoice 'Build the Windows installer too?' $true
    $totalSteps = if ($buildInstaller) { 7 } else { 4 }

    Set-BuildStage 1 'Checking build tools and signing settings'
    if ($buildInstaller -and ($Configuration -ne 'Release' -or $Format -ne 'All')) {
        throw 'Installer builds require Release and All formats. Choose No at the installer prompt for a custom build.'
    }
    Push-Location -LiteralPath $PSScriptRoot
    $locationPushed = $true
    $buildRoot = (New-Item -ItemType Directory -Path 'build' -Force).FullName
    $buildLock = [IO.File]::Open((Join-Path $buildRoot 'windows-build.lock'), 'OpenOrCreate', 'Write', 'None')
    $signingParent = $buildRoot
    if ($buildInstaller) {
        $iscc = $env:LC_WINDOWS_ISCC
        if (-not $iscc) { $iscc = Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6/ISCC.exe' }
        if (-not (Test-Path -LiteralPath $iscc -PathType Leaf)) { throw 'Install Inno Setup 6 or set LC_WINDOWS_ISCC to ISCC.exe.' }
        $iscc = (Get-Item -LiteralPath $iscc).FullName

        $output = Join-Path $buildRoot 'installer'
        $pending = (New-Item -ItemType Directory -Path (Join-Path $output 'pending') -Force).FullName
        $signingParent = $pending
        $env:LOUDNESS_CMAKE_SCOPE = 'installer/'
    }

    $signingConfig = Join-Path $PSScriptRoot 'Signing/Config.secure.ps1'
    $signAax = $false
    if ($wantsAaxSigning) {
        $wrapTool = (Get-Item -LiteralPath $wrapTool).FullName
        try {
            Initialize-AaxSigningConfig $signingConfig
            $signAax = $true
        }
        catch { Write-Warning "AAX signing setup failed. Using the unsigned bundle. $($_.Exception.Message)" }
    }

    Set-BuildStage 2 'Configuring and building Loudness Control'
    $buildArguments = @{ ForInstaller = $buildInstaller }
    if ($PSBoundParameters.ContainsKey('Version')) { $buildArguments.Version = $Version }
    $build = Invoke-PluginBuild @buildArguments
    $aaxBundle = 'LoudnessControl.aaxplugin'
    $aaxSource = Join-Path $build.Output "AAX/$aaxBundle"
    $aaxSigned = $false
    $signedAaxArguments = @()
    if ($signAax) {
        Set-BuildStage 3 'Signing the AAX plug-in'
        try {
            # Keep the incremental build output unsigned, including if wraptool fails partway through.
            $stagedAaxRoot = (New-Item -ItemType Directory -Path (Join-Path $signingParent "aax-$([Guid]::NewGuid().ToString('N'))")).FullName
            Copy-Item -LiteralPath $aaxSource -Destination $stagedAaxRoot -Recurse -Force
            $signedBundle = Join-Path $stagedAaxRoot $aaxBundle
            Invoke-AaxSigning $wrapTool $signingConfig $signedBundle
            if ($buildInstaller) {
                $signedAaxArguments = @("/DSignedAaxRoot=$stagedAaxRoot")
            }
            else {
                $signedRoot = (New-Item -ItemType Directory -Path (Join-Path $build.Output 'AAX-Signed') -Force).FullName
                Install-PluginBundle $signedBundle $signedRoot
                $aaxSource = Join-Path $signedRoot $aaxBundle
            }
            $aaxSigned = $true
            Write-Host 'AAX signing succeeded.'
        }
        catch { Write-Warning "Could not prepare signed AAX. Using the unsigned bundle. $($_.Exception.Message)" }
    }
    elseif ($Format -in @('All', 'AAX')) { Set-BuildStage 3 'Using the unsigned AAX plug-in' }
    else { Set-BuildStage 3 'Preparing built artefacts' }

    if ($buildInstaller) {
        $version = $build.Version
        $notices = Join-Path $output 'Notices'
        $name = "LoudnessControl-$version"
        $sourceArchive = "$name-source.zip"
        $sourceUrl = "https://github.com/JaimeShirazi/LoudnessControl/releases/download/v$version/$sourceArchive"

        Set-BuildStage 4 'Generating third-party notices'
        Invoke-Checked cmake @("-DOUTPUT_DIR=$notices", '-DFORMATS=VST3;Standalone;AAX',
            "-DLOUDNESS_SOURCE_URL=$sourceUrl", '-P', 'cmake/Notices.cmake')

        Set-BuildStage 5 'Packaging the source archive'
        # Include build inputs and the vendored SDKs. Leave test recordings and local build files out.
        $sourceFiles = @('Build.ps1', 'CMakeLists.txt', 'CMakePresets.json',
            'LICENSE.txt', 'README.md', 'Source', 'Resources', 'cmake', 'Windows/LoudnessControl.iss',
            'DSPTests/LoudnessControlCLI.cpp', 'JUCE/CMakeLists.txt', 'JUCE/LICENSE.md', 'JUCE/JUCE.spdx.json',
            'JUCE/modules', 'JUCE/extras/Build',
            'ThirdParty/HarfBuzz/src', 'ThirdParty/HarfBuzz/COPYING')
        $sourceFiles += @(Get-ChildItem -LiteralPath 'DSPTests' -File -Filter '*.h' | ForEach-Object { "DSPTests/$($_.Name)" })
        Invoke-Checked cmake (@('-E', 'tar', 'cf', (Join-Path $pending $sourceArchive), '--format=zip', '--') + $sourceFiles)

        Set-BuildStage 6 'Compiling the Windows installer'
        $installer = "$name-Windows-x64"
        $installerArguments = @("/DReleaseVersion=$version", "/DPayloadRoot=$($build.Output)",
            "/DNoticesFile=$(Join-Path $notices 'LoudnessControl-Notices.txt')", "/O$pending", "/F$installer")
        Invoke-Checked $iscc ($installerArguments + $signedAaxArguments + (Join-Path $PSScriptRoot 'Windows/LoudnessControl.iss'))

        Set-BuildStage 7 'Moving the installer and source archive into place'
        Move-Item -LiteralPath (Join-Path $pending $sourceArchive) -Destination $output -Force
        Move-Item -LiteralPath (Join-Path $pending "$installer.exe") -Destination $output -Force

        $installerPath = Join-Path $output "$installer.exe"
        $revealArguments = '/select,"' + $installerPath + '"'
        $revealDescription = 'show the installer'
        Write-Host "`nBuild complete." -ForegroundColor Green
        Write-Host "Installer: $installerPath"
        Write-Host "Source:    $(Join-Path $output $sourceArchive)"
        Write-Host "For GitHub Releases, attach both files to v$version."
        Write-Host 'Release notes: Formats-Windows: VST3, Standalone, AAX'
    }
    else {
        $revealArguments = '"' + $build.Output + '"'
        $revealDescription = 'open the artefacts folder'
        Set-BuildStage 4 'Finishing the artefact build'
        Write-Host "`nBuild complete: v$($build.Version) ($Configuration, $Format)." -ForegroundColor Green
        Write-Host "Artefacts: $($build.Output)"
        if ($aaxSigned) { Write-Host "Signed AAX: $aaxSource" }

        $commonFiles = if ($env:CommonProgramW6432) { $env:CommonProgramW6432 } else { $env:CommonProgramFiles }
        $plugins = @(
            @{ Format = 'VST3'; Source = (Join-Path $build.Output 'VST3/LoudnessControl.vst3'); Root = (Join-Path $commonFiles 'VST3') }
            @{ Format = 'AAX'; Source = $aaxSource; Root = (Join-Path $commonFiles 'Avid/Audio/Plug-Ins') }
        )
        $available = @($plugins | Where-Object {
            ($Format -eq 'All' -or $Format -eq $_.Format) -and
                (Test-Path -LiteralPath $_.Source -PathType Container) -and
                (Test-Path -LiteralPath $_.Root -PathType Container)
        })
        if ($available.Count -gt 0) {
            foreach ($plugin in $available) {
                $label = if ($plugin.Format -eq 'AAX' -and -not $aaxSigned) { 'AAX (unsigned)' } else { $plugin.Format }
                Write-Host "$label install folder: $($plugin.Root)"
            }
            if (Read-BuildChoice 'Install or replace the listed plug-ins?') {
                foreach ($plugin in $available) {
                    try {
                        Install-PluginBundle $plugin.Source $plugin.Root
                        Write-Host "Installed $($plugin.Format): $(Join-Path $plugin.Root (Split-Path -Leaf $plugin.Source))" -ForegroundColor Green
                    }
                    catch {
                        $buildExitCode = 1
                        Write-Warning "Could not install $($plugin.Format). $($_.Exception.Message)"
                    }
                }
            }
        }
        elseif ($Format -ne 'Standalone') { Write-Host 'No built plug-ins have an existing default installation folder.' }
    }
}
catch {
    $buildExitCode = 1
    Write-Error -ErrorRecord $_ -ErrorAction Continue
}
finally {
    if ($supportsTerminalSequences) { Write-Host -NoNewline "$escape]9;4;0;0$bell" }
    if ($null -ne $originalWindowTitle) {
        try { $Host.UI.RawUI.WindowTitle = $originalWindowTitle }
        catch { }
    }
    if ($stagedAaxRoot -and [IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($stagedAaxRoot)) -eq $signingParent) {
        Remove-Item -LiteralPath $stagedAaxRoot -Recurse -Force -ErrorAction SilentlyContinue
    }
    if ($buildLock) { $buildLock.Dispose() }
    if ($locationPushed) {
        $env:LOUDNESS_CMAKE_SCOPE = $previousScope
        Pop-Location
    }
}

if (-not [Console]::IsInputRedirected) {
    if ($revealArguments) { Write-Host "`nPress E to $revealDescription in File Explorer, or any other key to finish." }
    else { Write-Host "`nPress any key to finish." }

    $key = $null
    try { $key = [Console]::ReadKey($true) }
    catch [InvalidOperationException] { }
    catch [IO.IOException] { }
    if ($revealArguments -and $key.Key -eq [ConsoleKey]::E) {
        try { Start-Process -FilePath (Join-Path $env:SystemRoot 'explorer.exe') -ArgumentList $revealArguments }
        catch { Write-Warning "Could not $revealDescription in File Explorer. $($_.Exception.Message)" }
    }
}
exit $buildExitCode
