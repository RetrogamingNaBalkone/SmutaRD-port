# Run from the repository root after building the check-campaign CMake target.
param([switch]$AllFrames, [ValidateRange(1,11)][int]$ThroughLevel)
$ErrorActionPreference = 'Stop'
$build = 'build/windows'
$exe = Join-Path $build 'check-campaign.exe'
if (!(Test-Path -LiteralPath $exe -PathType Leaf)) { throw "Build the check-campaign target first" }

# Each run has its own settings, saves and logs. Only the installed data is shared.
$runRoot = Join-Path $build ('campaign-runs/' + [guid]::NewGuid().ToString('N'))
$routes = Join-Path $runRoot 'routes'
New-Item -ItemType Directory -Path $runRoot | Out-Null
Write-Output "Logs and checkpoints in $runRoot"
py tools/research/check-campaign-paths.py "$build/smuta" "$build/rd" --compare-smuta-10-2 --route-dir $routes > "$runRoot/paths.log"
if ($LASTEXITCODE -ne 0) { throw "Campaign path generation failed" }

$tasks = foreach ($id in 'smuta-1','smuta-2','smuta-3','rd-1') {
    $game, $difficulty = $id.Split('-')
    $last = if ($game -eq 'rd') { 11 } else { 10 }
    $partial = $ThroughLevel -and $ThroughLevel -lt $last
    if ($partial) { $last = $ThroughLevel }
    $root = Join-Path $runRoot "$id/campaign-qa"
    New-Item -ItemType Directory -Path $root | Out-Null
    foreach ($folder in 'smuta','rd') {
        $target = (Resolve-Path -LiteralPath "$build/$folder").Path
        New-Item -ItemType Junction -Path "$root/$folder" -Target $target | Out-Null
    }
    $arguments = @("$build/smuta", "$build/rd", $game, $routes, $last, $difficulty, $root)
    if ($AllFrames) { $arguments += '--all-frames' }
    $log = "$runRoot/$id/replay.log"
    $process = Start-Process -FilePath $exe -WindowStyle Hidden -PassThru -ArgumentList $arguments `
        -RedirectStandardOutput $log -RedirectStandardError "$runRoot/$id/events.log"
    # Windows PowerShell loses ExitCode after redirected processes exit unless
    # their handle was acquired while they were still running.
    $null = $process.Handle
    [pscustomobject]@{ Id = $id; Process = $process; Log = $log; Partial = $partial }
}
$failed = @()
foreach ($task in $tasks) {
    $task.Process.WaitForExit()
    $summary = Get-Content -LiteralPath $task.Log -Tail 1
    $ending = if ($task.Partial) { 'rendered frames and next checkpoint$' } else { 'rendered frames and final menu$' }
    if ($task.Process.ExitCode -ne 0 -or $summary -notmatch $ending) {
        $failed += $task.Id
    }
    Write-Output $summary
}
if ($failed) { throw "Campaign playback failed for $($failed -join ', ')" }
