[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [ValidatePattern('\A[A-Za-z0-9][A-Za-z0-9_-]{0,79}\z')]
    [string]$Name,
    [hashtable]$Parameters = @{},
    [string]$Reference,
    [string[]]$Include = @(),
    [string[]]$Exclude = @(),
    [string[]]$HoldOut = @(),
    [switch]$Overwrite
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$repo = Split-Path -Parent $PSScriptRoot
$testRoot = Join-Path $PSScriptRoot 'Result'
$batch = Join-Path $testRoot $Name
$python = Join-Path $PSScriptRoot '.venv\Scripts\python.exe'
$analyse = Join-Path $PSScriptRoot 'analyse.py'
$build = Join-Path $repo 'build\cmake\windows'
$cli = Join-Path $build 'DSPTests\Release\LoudnessControlCLI.exe'

function Invoke-Native {
    param([string]$Program, [string[]]$Arguments)
    # Windows PowerShell can surface redirected native stderr as error records.
    $ErrorActionPreference = 'Continue'
    $lines = @(& $Program @Arguments 2>&1 | ForEach-Object { $_.ToString() })
    [pscustomobject]@{ ExitCode = $LASTEXITCODE; Output = $lines }
}

function Invoke-BuildStep {
    param([string[]]$Arguments)
    $run = Invoke-Native -Program $cmake -Arguments $Arguments
    if ($run.ExitCode -ne 0) {
        throw "CMake failed (exit $($run.ExitCode)).`n$($run.Output -join "`n")"
    }
}

function Invoke-Analysis {
    param([string]$ReportName, [string[]]$Arguments)
    $run = Invoke-Native $python (@($analyse) + $Arguments)
    $json = $run.Output | Where-Object { $_.StartsWith('{') } | Select-Object -Last 1
    if ($json) {
        [System.IO.File]::WriteAllText((Join-Path $batch "$ReportName.json"), $json)
    }
    $diagnostics = @($run.Output | Where-Object { $_ -cne $json })
    if ($diagnostics.Count) {
        Set-Content -LiteralPath (Join-Path $batch "$ReportName.log") -Value $diagnostics -Encoding UTF8
    }
    [pscustomobject]@{
        ExitCode = $run.ExitCode
        Report = if ($json) { ConvertFrom-Json -InputObject $json } else { $null }
    }
}

function Test-Selector {
    param([string]$FileName, [string[]]$Patterns)
    foreach ($pattern in $Patterns) {
        if ($FileName -like $pattern) { return $true }
    }
    return $false
}

function Get-ExactIncludes {
    param([string[]]$Names)
    foreach ($fileName in $Names) {
        # Escape fnmatch metacharacters in literal filenames.
        '--include=' + [regex]::Replace($fileName, '[\[\]*?]', { param($m) '[' + $m.Value + ']' })
    }
}

if ($Name -match '^(CON|PRN|AUX|NUL|COM[0-9]|LPT[0-9])$') {
    throw "'$Name' is a reserved Windows name."
}
if (Test-Path -LiteralPath $batch) {
    if (-not $Overwrite) { throw "Result batch '$Name' already exists. Use -Overwrite to archive and replace it." }
    if (-not (Test-Path -LiteralPath $batch -PathType Container)) { throw "Batch path exists and is not a directory: $batch" }
}
if ($Reference) {
    $referenceRoot = Join-Path $PSScriptRoot 'Reference'
    $category = Get-ChildItem -LiteralPath $referenceRoot -Directory | Where-Object Name -eq $Reference | Select-Object -First 1
    if (-not $category) {
        throw "Unknown reference category '$Reference'. Use the name of a folder directly under Reference."
    }
    $Reference = $category.Name
}

$raw = Join-Path $PSScriptRoot 'Raw'
$eligible = @(Get-ChildItem -LiteralPath $raw -Recurse -File | Where-Object {
    $_.Extension -ieq '.wav' -and $_.BaseName -notlike '*_delta'
} | Sort-Object FullName)
foreach ($pattern in (@($Include) + @($Exclude) + @($HoldOut))) {
    if ([string]::IsNullOrWhiteSpace($pattern) -or -not ($eligible | Where-Object { $_.Name -like $pattern } | Select-Object -First 1)) {
        throw "Selector '$pattern' matches no eligible WAV in Raw."
    }
}
$selected = @($eligible | Where-Object {
    (-not $Include.Count -or (Test-Selector $_.Name $Include)) -and -not (Test-Selector $_.Name $Exclude)
})
if (-not $selected.Count) { throw 'No Raw WAV files were selected.' }
foreach ($group in ($eligible | Group-Object Name | Where-Object Count -gt 1)) {
    if ($selected.Name -contains $group.Name) {
        throw "Raw filename '$($group.Name)' is ambiguous. Analysis pairs recordings by filename."
    }
}

$forwarded = [ordered]@{}
$renderArgs = @(
    foreach ($entry in ($Parameters.GetEnumerator() | Sort-Object Key)) {
        $id = [string]$entry.Key -replace '^--', ''
        if ($id -notmatch '^[a-zA-Z0-9][a-zA-Z0-9-]*$' -or $id -in @('input', 'output', 'delta-monitoring')) {
            throw "Parameter '$($entry.Key)' cannot be forwarded. Input, output and delta mode are managed by Test.ps1."
        }
        if ($forwarded.Contains($id)) { throw "Parameter '$id' was supplied twice." }
        $value = $entry.Value
        if ($null -eq $value -or $value -is [System.Collections.IEnumerable] -and $value -isnot [string]) {
            throw "Parameter '$id' needs one scalar value."
        }
        $forwarded[$id] = if ($value -is [bool]) { $value.ToString().ToLowerInvariant() }
                          else { [Convert]::ToString($value, [Globalization.CultureInfo]::InvariantCulture) }
        "--$id"
        $forwarded[$id]
    }
)

$cmake = (Get-Command cmake -CommandType Application | Select-Object -First 1).Source
if (-not (Test-Path -LiteralPath $python -PathType Leaf)) {
    throw "Python environment missing at '$python'. See DSPTests/README.md for setup."
}
$probe = Invoke-Native $python @($analyse, '--help')
if ($probe.ExitCode -ne 0) {
    throw "Python analysis is unavailable. See DSPTests/README.md for setup.`n$($probe.Output -join "`n")"
}

Push-Location -LiteralPath $repo
try {
    if (-not (Test-Path -LiteralPath (Join-Path $build 'CMakeCache.txt') -PathType Leaf)) {
        Invoke-BuildStep -Arguments @('--preset', 'windows')
    }
    Invoke-BuildStep -Arguments @('--build', '--preset', 'windows-release', '--target', 'LoudnessControlCLI')
}
finally { Pop-Location }
if (-not (Test-Path -LiteralPath $cli -PathType Leaf)) { throw "Build did not produce '$cli'." }
$hash = (Get-FileHash -LiteralPath $cli -Algorithm SHA256).Hash

$archive = $null
if (-not (Test-Path -LiteralPath $testRoot -PathType Container)) {
    [System.IO.Directory]::CreateDirectory($testRoot) | Out-Null
}
if ($Overwrite -and (Test-Path -LiteralPath $batch -PathType Container)) {
    $archive = "$Name.previous-$([guid]::NewGuid().ToString('N').Substring(0, 8))"
    Rename-Item -LiteralPath $batch -NewName $archive
}
# New-Item without -Force fails if another invocation has already created it.
New-Item -ItemType Directory -Path $batch | Out-Null
$manifest = [ordered]@{
    name = $Name
    processed_at = [DateTimeOffset]::Now.ToString('o')
    cli_sha256 = $hash
    supplied_parameters = $forwarded
    omitted_parameters = 'production defaults'
    reference = if ($Reference) { $Reference } else { $null }
    selectors = @{ include = @($Include); exclude = @($Exclude); hold_out = @($HoldOut) }
    selected = @($selected.Name)
    rendered = @()
    failed = @()
    archived_batch = $archive
    stages = [ordered]@{}
}
$exitCode = 0
$resultAnalysis = $null
$referenceWarnings = @()
try {
    foreach ($file in $selected) {
        $outputPath = Join-Path $batch $file.Name
        $run = Invoke-Native $cli (@('--input', $file.FullName, '--output', $outputPath) + $renderArgs)
        if ($run.ExitCode -eq 0 -and (Test-Path -LiteralPath $outputPath -PathType Leaf)) {
            $manifest.rendered += $file.Name
        }
        else {
            $manifest.failed += @{ recording = $file.Name; exit_code = $run.ExitCode; diagnostics = @($run.Output) }
            $exitCode = 1
        }
    }
    if ($manifest.rendered.Count) {
        $includes = @(Get-ExactIncludes $manifest.rendered)
        $deltas = Invoke-Analysis 'result-deltas' (@('delta', '--batch', $Name) + $includes)
        $manifest.stages.result_deltas = $deltas.ExitCode
        if ($deltas.ExitCode -ne 0) { $exitCode = 1 }

        $refDeltas = Invoke-Analysis 'reference-deltas' @('delta', '--reference')
        $manifest.stages.reference_deltas = $refDeltas.ExitCode
        if ($refDeltas.ExitCode -ne 0) {
            if ($refDeltas.Report) { $referenceWarnings = @($refDeltas.Report.files) }
            else { $referenceWarnings = @('Reference delta command failed. See reference-deltas.log.') }
        }

        $analysisArgs = if ($Reference) { @('compare', '--batch', $Name, '--category', $Reference) }
                        else { @('result', '--batch', $Name) }
        $hold = @($manifest.rendered | Where-Object { Test-Selector $_ $HoldOut })
        $holdFlags = @(Get-ExactIncludes $hold | ForEach-Object { $_ -replace '^--include=', '--hold-out=' })
        $resultAnalysis = Invoke-Analysis 'analysis' (@($analysisArgs) + $includes + $holdFlags)
        $manifest.stages.analysis = $resultAnalysis.ExitCode
        $coverage = $resultAnalysis.Report.coverage
        if ($resultAnalysis.ExitCode -ne 0 -or $coverage.result_analysed -ne $manifest.rendered.Count) { $exitCode = 1 }
    }
}
finally {
    [System.IO.File]::WriteAllText((Join-Path $batch 'manifest.json'), ($manifest | ConvertTo-Json -Depth 8))
}

$findings = [ordered]@{}
if ($resultAnalysis.Report.groups) {
    foreach ($partition in @('development', 'held_out')) {
        $group = $resultAnalysis.Report.groups.$partition
        if (-not $group.recordings) { continue }
        $findings[$partition] = [ordered]@{}
        foreach ($field in @('loudness_change_lu', 'local_k_energy_p90_minus_p10_db',
                              'transient_movement', 'sustained_tonal_movement', 'weak_input_bin_fraction')) {
            foreach ($label in @('result', 'reference')) {
                $key = "$label.$field"
                $stat = $group.per_recording_distributions.PSObject.Properties[$key]
                if ($stat) { $findings[$partition][$key] = $stat.Value }
            }
        }
    }
}
[ordered]@{
    batch = $batch
    selected = $selected.Count
    rendered = $manifest.rendered.Count
    failed = @($manifest.failed | ForEach-Object {
        @{ recording = $_.recording; exit_code = $_.exit_code; error = @($_.diagnostics | Select-Object -First 2) }
    })
    stages = $manifest.stages
    reference_warnings = @($referenceWarnings | Select-Object -First 10)
    reference_warning_count = $referenceWarnings.Count
    coverage = $resultAnalysis.Report.coverage
    analysis_issues = @($resultAnalysis.Report.issues | Select-Object -First 10)
    findings = $findings
} | ConvertTo-Json -Depth 8 -Compress
exit $exitCode
