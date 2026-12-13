# Hidden Windows SDL windows and dummy audio. Launch from repository root.
param([switch]$KeepResults, [ValidateRange(1,1000)][int]$Cycles = 30)
$ErrorActionPreference = 'Stop'
$base = Join-Path 'build/windows/menu-runs' ([guid]::NewGuid().ToString('N'))
try {
    Write-Output $base
    foreach ($game in 'smuta','rd') {
        foreach ($api in 'opengl','gles2') {
            $root = Join-Path $base "$game-$api/menu-qa"
            New-Item -ItemType Directory -Path $root | Out-Null
            foreach ($folder in 'smuta','rd') {
                $target = (Resolve-Path -LiteralPath "build/windows/$folder").Path
                New-Item -ItemType Junction -Path "$root/$folder" -Target $target | Out-Null
            }
            & build/windows/check-menu.exe $root --video $game $api $Cycles | Out-Host
            if ($LASTEXITCODE) { throw "Switching failed for $game $api" }
            $rows = Import-Csv "$root/resources.csv"
            foreach ($mode in 'software',$api) {
                $samples = @($rows | Where-Object { $_.renderer -eq $mode })
                if ($samples.Count -ne $Cycles) { throw "Missing $mode samples" }
                $start = [Math]::Min(4,$Cycles-1)
                $last = $samples[-1]
                $delta = ([long]$last.private - [long]$samples[$start].private) / 1MB
                Write-Output ("{0} {1} {2} private delta from cycle {3}: {4:F2} MiB, handles {5}, GDI {6}, USER {7}" -f $game,$api,$mode,($start+1),$delta,$last.handles,$last.gdi,$last.user)
            }
        }
    }
} finally {
    if (!$KeepResults) {
        foreach ($directory in $base) {
            if ($directory -and (Test-Path -LiteralPath $directory -PathType Container)) {
                py "$PSScriptRoot/clean-test-run.py" $directory
                if ($LASTEXITCODE) { throw "Cannot clean $directory" }
            }
        }
    }
}
