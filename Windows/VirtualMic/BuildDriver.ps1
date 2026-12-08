# Invoked from Build.ps1 with the repository as the working directory.
param(
    [ValidateSet('Debug', 'Release')][string]$Configuration,
    [switch]$TestSign,
    [switch]$Install
)

$ErrorActionPreference = 'Stop'
$kit = '10.0.26100.0'
$kitsRoot = (Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows Kits\Installed Roots').KitsRoot10
$kitBin = Join-Path $kitsRoot "bin\$kit"
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$msbuild = & $vswhere -latest -products '*' -version '[17.0,18.0)' -requires Microsoft.Component.MSBuild `
    -find 'MSBuild\Current\Bin\amd64\MSBuild.exe' | Select-Object -First 1
if (-not $msbuild -or -not (Test-Path "$kitsRoot\build\$kit\bin\Microsoft.DriverKit.Build.Tasks.17.0.dll")) {
    throw 'The microphone driver requires VS 2022, its v143 x64/x86 Spectre libraries and the 26100 SDK/WDK.'
}

$python = '.\DSPTests\.venv\Scripts\python.exe'
$pythonArgs = @()
if (-not (Test-Path $python)) {
    $launcher = Get-Command py -ErrorAction SilentlyContinue
    if ($launcher) { $python = $launcher.Source; $pythonArgs = @('-3') }
    else { $python = 'python' }
}
Invoke-Checked $python ($pythonArgs + @("$PSScriptRoot\prepare_driver.py"))
Invoke-Checked $msbuild @('build\VirtualMicDriver\SimpleAudioSample.sln', '/m:1', '/nr:false',
    '/v:minimal', '/nologo', "/p:Configuration=$Configuration", '/p:Platform=x64',
    "/p:WindowsTargetPlatformVersion=$kit", '/p:SignMode=Off', '/p:Inf2CatUseLocalTime=true')

$built = "build\VirtualMicDriver\x64\$Configuration\package"
$kind = if ($TestSign) { 'TestSigned' } else { 'Unsigned' }
$dest = Join-Path $PWD "build\cmake\windows\LoudnessControl_artefacts\$Configuration\MicDriver\$kind"
New-Item -ItemType Directory -Force -Path $dest | Out-Null
foreach ($ext in 'sys', 'inf', 'cat') {
    Copy-Item -LiteralPath "$built\LoudnessControlMic.$ext" -Destination $dest -Force
}
$inf = Join-Path $dest 'LoudnessControlMic.inf'
if ($TestSign) {
    # Keep the key with the developer. Machine trust is an explicit one-time
    # setup on the test host; packaging alone must never grant it.
    $subject = 'CN=Loudness Control Virtual Mic Development'
    $cert = Get-ChildItem Cert:\CurrentUser\My -CodeSigningCert |
        Where-Object { $_.Subject -eq $subject -and $_.HasPrivateKey -and $_.NotAfter -gt (Get-Date) } |
        Sort-Object NotAfter -Descending | Select-Object -First 1
    if (-not $cert) {
        $cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject $subject `
            -CertStoreLocation Cert:\CurrentUser\My -KeyExportPolicy NonExportable -HashAlgorithm SHA256
    }
    $cer = Join-Path (Split-Path $dest) 'LoudnessControlMic-development.cer'
    Export-Certificate -Cert $cert -FilePath $cer -Force | Out-Null
    $signtool = "$kitBin\x64\signtool.exe"
    $sign = @('sign', '/fd', 'SHA256', '/s', 'My', '/sha1', $cert.Thumbprint)
    Invoke-Checked $signtool ($sign + "$dest\LoudnessControlMic.sys")
    # The catalog must describe the signed SYS bytes.
    Invoke-Checked "$kitBin\x86\Inf2Cat.exe" @("/driver:$dest", '/os:10_CO_X64,10_NI_X64,10_GE_X64', '/uselocaltime')
    Invoke-Checked $signtool ($sign + "$dest\LoudnessControlMic.cat")
    Write-Host "Development certificate: $cer ($($cert.Thumbprint))"
}
Write-Host "Microphone driver ($kind): $dest"
if ($Install) {
    foreach ($store in 'Root', 'TrustedPublisher') {
        if (-not (Test-Path "Cert:\LocalMachine\$store\$($cert.Thumbprint)")) {
            throw "One-time test-host setup required for $store. See Windows\VirtualMic\README.md. Certificate: $cer"
        }
    }
    $options = @{ FilePath = "$env:SystemRoot\System32\pnputil.exe"
                  ArgumentList = @('/add-driver', ('"' + $inf + '"'), '/install')
                  Wait = $true; PassThru = $true }
    if (-not $isAdmin) { $options.Verb = 'RunAs'; $options.WindowStyle = 'Hidden' }
    $result = Start-Process @options
    if ($result.ExitCode -eq 3010) { Write-Warning 'Windows requires a restart to finish updating the driver.' }
    elseif ($result.ExitCode -ne 0) { throw "PnPUtil failed (exit code $($result.ExitCode)). See $env:windir\inf\setupapi.dev.log." }
    else { Write-Host 'Driver staged. Enable Virtual Mic to use the updated package.' }
}
