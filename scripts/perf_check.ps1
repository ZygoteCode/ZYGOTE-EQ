<#
.SYNOPSIS
    Performance monitor: runs zygote_eq_perf several times, keeps the minimum of every row (other
    processes only ever add time), compares it with a baseline and appends the result to the history.

.DESCRIPTION
    Rows more than -Tolerance percent slower than the baseline are reported as regressions (exit code
    1). The machine load before and after the runs is recorded, because a loaded machine inflates the
    numbers: compare runs made under similar load.

.EXAMPLE
    .\scripts\perf_check.ps1
    .\scripts\perf_check.ps1 -Runs 3 -Tolerance 15 -Baseline Research\Perf\perf_baseline_0.4.0.csv
#>
param(
    [int] $Runs = 2,
    [double] $Tolerance = 15.0,
    [string] $Baseline = "Research\Perf\perf_baseline_0.4.0.csv",
    [string] $History = "Research\Perf\perf_history.csv"
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root
$exe = Get-ChildItem (Join-Path $root 'build\release') -Recurse -Filter zygote_eq_perf.exe | Select-Object -First 1 -ExpandProperty FullName
if (-not $exe) { throw 'zygote_eq_perf.exe not found: build first (scripts\build.ps1).' }

function Get-Load { [int] (Get-CimInstance Win32_Processor | Measure-Object -Property LoadPercentage -Average).Average }

$loadBefore = Get-Load
$best = @{}
for ($run = 1; $run -le $Runs; ++$run) {
    foreach ($line in (& $exe 2>&1)) {
        $text = "$line".Trim()
        $key = $null; $v48 = $null; $v96 = $null
        if ($text -match '^(.+?)\s+([\d.]+)%\s+([\d.]+)%$') { $key = ($matches[1] -replace ',', ''); $v48 = [double] $matches[2]; $v96 = [double] $matches[3] }
        elseif ($text -match '^ZPBA (\w+) solve, 31 bands: ([\d.]+) us') { $key = "solve $($matches[1]) us"; $v48 = [double] $matches[2] }
        elseif ($text -match '^Linear-phase design \((\w+),.*\): ([\d.]+) ms') { $key = "design $($matches[1]) ms"; $v48 = [double] $matches[2] }
        elseif ($text -match '^calibration: ([\d.]+) ms') { $key = 'calibration ms'; $v48 = [double] $matches[1] }
        if ($null -eq $key) { continue }
        if (-not $best.ContainsKey($key)) { $best[$key] = @($v48, $v96) }
        else {
            if ($v48 -lt $best[$key][0]) { $best[$key][0] = $v48 }
            if ($null -ne $v96 -and ($null -eq $best[$key][1] -or $v96 -lt $best[$key][1])) { $best[$key][1] = $v96 }
        }
    }
}
$loadAfter = Get-Load

$base = @{}
foreach ($row in (Import-Csv $Baseline)) { $base[$row.metric] = $row }
# Machine speed: ratio of this run's calibration to the baseline's (1 = same speed). Values are divided
# by it, so a uniformly slower machine (load, clock) does not read as slower code.
$speed = 1.0
if ($best.ContainsKey('calibration ms') -and $base.ContainsKey('calibration ms') -and [double] $base['calibration ms'].'48k' -gt 0) {
    $speed = $best['calibration ms'][0] / [double] $base['calibration ms'].'48k'
}
$inv = [System.Globalization.CultureInfo]::InvariantCulture
"machine speed factor: {0} (calibration now / baseline; values below are divided by it)" -f $speed.ToString('0.000', $inv)
$regressions = 0
'{0,-52} {1,10} {2,10} {3,10} {4,10}' -f 'metric', 'now 48k', 'base 48k', 'now 96k', 'base 96k'
foreach ($key in ($best.Keys | Sort-Object)) {
    $now = $best[$key]
    $b = $base[$key]
    $flag = ''
    if ($b) {
        foreach ($i in 0, 1) {
            $col = @('48k', '96k')[$i]
            if ($key -ne 'calibration ms' -and $null -ne $now[$i] -and $b.$col -ne '' -and [double] $b.$col -gt 0) {
                $change = 100.0 * ($now[$i] / $speed / [double] $b.$col - 1.0)
                if ($change -gt $Tolerance) { $flag += " SLOWER $col +$([math]::Round($change, 1)) %"; ++$regressions }
            }
        }
    }
    $n0 = if ($null -ne $now[0]) { ($now[0] / ($(if ($key -eq 'calibration ms') { 1.0 } else { $speed }))).ToString('0.00', $inv) } else { '' }
    $n1 = if ($null -ne $now[1]) { ($now[1] / $speed).ToString('0.00', $inv) } else { '' }
    '{0,-52} {1,10} {2,10} {3,10} {4,10}{5}' -f $key, $n0, $b.'48k', $n1, $b.'96k', $flag
}
"machine load: $loadBefore % before, $loadAfter % after"
if ([math]::Max($loadBefore, $loadAfter) -gt 60) { 'WARNING: the machine was busy; even normalised, these numbers are only indicative.' }

$commit = (git rev-parse --short HEAD) 2>$null
$stamp = Get-Date -Format 'yyyy-MM-dd HH:mm'
if (-not (Test-Path $History)) { 'date,commit,load,metric,48k,96k' | Out-File -Encoding ascii $History }
foreach ($key in ($best.Keys | Sort-Object)) {
    $v0 = if ($null -ne $best[$key][0]) { $best[$key][0].ToString($inv) } else { '' }
    $v1 = if ($null -ne $best[$key][1]) { $best[$key][1].ToString($inv) } else { '' }
    '{0},{1},{2},"{3}",{4},{5}' -f $stamp, $commit, [math]::Max($loadBefore, $loadAfter), $key, $v0, $v1 | Out-File -Encoding ascii -Append $History
}
if ($regressions -gt 0) { "$regressions value(s) slower than the baseline by more than $Tolerance %"; exit 1 }
'no regression beyond the tolerance'
