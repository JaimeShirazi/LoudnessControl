[CmdletBinding()]
param(
    [string]$Version,
    [Parameter(DontShow)][switch]$ActivateBuildWindow
)

$ErrorActionPreference = 'Stop'

function Invoke-Checked([string]$Program, [string[]]$Arguments) {
    & $Program @Arguments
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
    $totalSteps = 7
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
$revealInstallerArguments = $null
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
            '-File', ('"' + $PSCommandPath + '"'), '-ActivateBuildWindow')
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

    Set-BuildStage 1 'Checking build tools and signing settings'
    $iscc = $env:LC_WINDOWS_ISCC
    if (-not $iscc) { $iscc = Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6/ISCC.exe' }
    if (-not (Test-Path -LiteralPath $iscc -PathType Leaf)) { throw 'Install Inno Setup 6 or set LC_WINDOWS_ISCC to ISCC.exe.' }
    $iscc = (Get-Item -LiteralPath $iscc).FullName

    Push-Location -LiteralPath $PSScriptRoot
    $locationPushed = $true
    $output = Join-Path $PSScriptRoot 'build/installer'
    $pending = Join-Path $output 'pending'
    New-Item -ItemType Directory -Path $pending -Force | Out-Null
    $buildLock = [IO.File]::Open((Join-Path $PSScriptRoot 'build/windows-build.lock'), 'OpenOrCreate', 'Write', 'None')

    $wrapTool = $env:LC_WINDOWS_WRAPTOOL
    if (-not $wrapTool) { $wrapTool = Join-Path $env:ProgramFiles 'PACEAntiPiracy/Eden/Fusion/Versions/6/bin/wraptool.exe' }
    $signingConfig = Join-Path $PSScriptRoot 'Signing/Config.secure.ps1'
    $signAax = $false
    if (Test-Path -LiteralPath $wrapTool -PathType Leaf) {
        $wrapTool = (Get-Item -LiteralPath $wrapTool).FullName
        try {
            if ((Read-Host 'Sign the AAX plug-in with PACE? [y/N]') -match '^\s*y(es)?\s*$') {
                Initialize-AaxSigningConfig $signingConfig
                $signAax = $true
            }
        }
        catch { Write-Warning "AAX signing setup failed. The installer will include unsigned AAX. $($_.Exception.Message)" }
    }

    Set-BuildStage 2 'Configuring and building Loudness Control'
    $env:LOUDNESS_CMAKE_SCOPE = 'installer/'
    $buildArguments = @{ ForInstaller = $true }
    if ($PSBoundParameters.ContainsKey('Version')) { $buildArguments.Version = $Version }
    $build = & (Join-Path $PSScriptRoot 'BuildWithoutInstaller.ps1') @buildArguments
    $signedAaxArguments = @()
    if ($signAax) {
        Set-BuildStage 3 'Signing the AAX plug-in'
        try {
            # Keep the incremental build output unsigned, including if wraptool fails partway through.
            $stagedAaxRoot = (New-Item -ItemType Directory -Path (Join-Path $pending "aax-$([Guid]::NewGuid().ToString('N'))")).FullName
            $aaxBundle = 'LoudnessControl.aaxplugin'
            Copy-Item -LiteralPath (Join-Path $build.Output "AAX/$aaxBundle") -Destination $stagedAaxRoot -Recurse -Force
            Invoke-AaxSigning $wrapTool $signingConfig (Join-Path $stagedAaxRoot $aaxBundle)
            $signedAaxArguments = @("/DSignedAaxRoot=$stagedAaxRoot")
            Write-Host 'AAX signing succeeded.'
        }
        catch { Write-Warning "AAX signing failed. The installer will include unsigned AAX. $($_.Exception.Message)" }
    }
    else { Set-BuildStage 3 'Using the unsigned AAX plug-in' }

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
    $sourceFiles = @('Build.ps1', 'BuildWithoutInstaller.ps1', 'CMakeLists.txt', 'CMakePresets.json',
        'LICENSE.txt', 'README.md', 'Source', 'Resources', 'cmake', 'Windows/LoudnessControl.iss',
        'DSPTests/LoudnessControlCLI.cpp', 'JUCE/CMakeLists.txt', 'JUCE/LICENSE.md', 'JUCE/JUCE.spdx.json',
        'JUCE/modules', 'JUCE/extras/Build')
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
    $explorer = Join-Path $env:SystemRoot 'explorer.exe'
    $revealInstallerArguments = '/select,"' + $installerPath + '"'
    Write-Host "`nBuild complete." -ForegroundColor Green
    Write-Host "Installer: $installerPath"
    Write-Host "Source:    $(Join-Path $output $sourceArchive)"
    Write-Host "For GitHub Releases, attach both files to v$version."
    Write-Host 'Release notes: Formats-Windows: VST3, Standalone, AAX'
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
    if ($stagedAaxRoot) { Remove-Item -LiteralPath $stagedAaxRoot -Recurse -Force -ErrorAction SilentlyContinue }
    if ($buildLock) { $buildLock.Dispose() }
    if ($locationPushed) {
        $env:LOUDNESS_CMAKE_SCOPE = $previousScope
        Pop-Location
    }
}

if (-not [Console]::IsInputRedirected) {
    if ($revealInstallerArguments) { Write-Host "`nPress E to show the installer in File Explorer, or any other key to finish." }
    else { Write-Host "`nPress any key to finish." }

    $key = $null
    try { $key = [Console]::ReadKey($true) }
    catch [InvalidOperationException] { }
    catch [IO.IOException] { }
    if ($revealInstallerArguments -and $key.Key -eq [ConsoleKey]::E) {
        try { Start-Process -FilePath $explorer -ArgumentList $revealInstallerArguments }
        catch { Write-Warning "Could not show the installer in File Explorer. $($_.Exception.Message)" }
    }
}
exit $buildExitCode
