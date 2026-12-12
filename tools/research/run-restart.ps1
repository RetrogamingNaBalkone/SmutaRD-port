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
$root = New-RestartTestRoot
& build/windows/check-restart.exe $root
exit $LASTEXITCODE
