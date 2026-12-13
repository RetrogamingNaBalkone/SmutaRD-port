param([switch]$KeepResults)
$ErrorActionPreference = 'Stop'
function New-RestartTestRoot {
    $root = Join-Path 'build/windows/restart-runs' ([guid]::NewGuid().ToString('N') + '/restart-qa')
    New-Item -ItemType Directory -Path $root | Out-Null
    foreach ($folder in 'smuta','rd') {
        $target = (Resolve-Path -LiteralPath "build/windows/$folder").Path
        New-Item -ItemType Junction -Path "$root/$folder" -Target $target | Out-Null
    }
    Write-Host "Restart test in $root"
    return $root
}
try {
    $root = New-RestartTestRoot
    & build/windows/check-restart.exe $root | Out-Host
    exit $LASTEXITCODE
} finally {
    if (!$KeepResults) {
        foreach ($directory in (Split-Path -Parent $root)) {
            if ($directory -and (Test-Path -LiteralPath $directory -PathType Container)) {
                py "$PSScriptRoot/clean-test-run.py" $directory
                if ($LASTEXITCODE) { throw "Cannot clean $directory" }
            }
        }
    }
}
