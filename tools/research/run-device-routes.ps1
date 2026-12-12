# Run with check-campaign built. The hidden native window supports relative mouse input.
param([ValidateSet("software","opengl","gles2")][string]$Renderer="software",
      [ValidateRange(1,11)][int]$ThroughLevel=1,
      [ValidateSet("smuta","rd","both")][string]$GameName="both",
      [ValidateSet("keyboard","twin","both")][string]$Controls="both",
      [switch]$ProfileFrames,
      [ValidateSet("auto","ru","en")][string]$Language="auto")
$ErrorActionPreference='Stop'
$root="build/windows/campaign-runs/"+[guid]::NewGuid().ToString("N")
Write-Output $root
if ($ThroughLevel -gt 1) {
    $routes=Join-Path $root 'routes'
    New-Item -ItemType Directory -Path $root | Out-Null
    py tools/research/check-campaign-paths.py build/windows/smuta build/windows/rd --route-dir $routes > "$root/paths.log"
    if ($LASTEXITCODE) { throw 'Campaign route generation failed' }
}
foreach ($game in 'rd','smuta') {
 if ($GameName -ne 'both' -and $GameName -ne $game) { continue }
 $count=if ($game -eq 'rd') { 11 } else { 10 }
 $last=[Math]::Min($ThroughLevel,$count)
 $ending=if ($last -eq $count) { 'and final menu$' } else { 'and next checkpoint$' }
 foreach ($inputName in 'keyboard','twin') {
    if ($Controls -ne 'both' -and $Controls -ne $inputName) { continue }
    $base="$root/$game-$inputName/campaign-qa"
    New-Item -ItemType Directory -Path $base | Out-Null
    foreach ($folder in 'smuta','rd') {
        New-Item -ItemType Junction -Path "$base/$folder" -Target (Resolve-Path "build/windows/$folder").Path | Out-Null
    }
    $a=@('build/windows/smuta','build/windows/rd',$game,$Renderer,$last,'1',$base,"--$inputName")
    if ($last -gt 1) { $a+=$routes }
    if ($ProfileFrames) { $a+='--profile' }
    $a+=@('--language',$Language)
    $p=Start-Process -FilePath build/windows/check-campaign.exe -ArgumentList $a -RedirectStandardOutput "$base/replay.log" -RedirectStandardError "$base/error.log" -WindowStyle Hidden -PassThru
    $null=$p.Handle
    if ($ProfileFrames) {
        "ms,private,working,peakWorking" | Set-Content "$base/memory.csv" -Encoding ascii
        $clock=[Diagnostics.Stopwatch]::StartNew()
        while (-not $p.WaitForExit(500)) {
            $p.Refresh()
            if (!$p.HasExited) {
                "$($clock.ElapsedMilliseconds),$($p.PrivateMemorySize64),$($p.WorkingSet64),$($p.PeakWorkingSet64)" | Add-Content "$base/memory.csv" -Encoding ascii
            }
        }
    }
    $p.WaitForExit()
    Write-Output "$game $inputName code=$($p.ExitCode)"
    Get-Content "$base/replay.log" -Tail 2
    if ($p.ExitCode -ne 0 -or (Get-Content "$base/replay.log" -Tail 1) -notmatch $ending) {
        Get-Content "$base/error.log" -Tail 6
        throw "Failed to replay $game with $inputName"
    }
    if ($ProfileFrames) {
        if ($Renderer -ne 'software' -and !(Test-Path "$base/graphics.csv")) {
            throw 'Rebuild check-campaign with GL counters enabled'
        }
        py tools/research/campaign-timings.py $base
        if ($LASTEXITCODE) { throw 'Invalid campaign profile' }
    }
 }
}
