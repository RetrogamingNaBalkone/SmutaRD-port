param([switch]$KeepResults, [switch]$EncounterAudio, [switch]$Descent, [switch]$Automap)
$ErrorActionPreference = 'Stop'
function New-MenuTestRoot {
    $root = Join-Path 'build/windows/menu-runs' ([guid]::NewGuid().ToString('N') + '/menu-qa')
    $testFolders.Add((Split-Path -Parent $root))
    New-Item -ItemType Directory -Path $root | Out-Null
    foreach ($folder in 'smuta','rd') {
        $target = (Resolve-Path -LiteralPath "build/windows/$folder").Path
        New-Item -ItemType Junction -Path "$root/$folder" -Target $target | Out-Null
    }
    Write-Host "Menu test in $root"
    return $root
}
$testFolders = [System.Collections.Generic.List[string]]::new()
try {
    $root = New-MenuTestRoot
    if ($Automap) {
        & build/windows/check-menu.exe $root --map | Out-Host
        exit $LASTEXITCODE
    }
    if ($Descent) {
        & build/windows/check-menu.exe $root --descent | Out-Host
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        py tools/research/check-descent.py $root
        exit $LASTEXITCODE
    }
    if ($EncounterAudio) {
        & build/windows/check-menu.exe $root --encounter-audio | Out-Host
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        py tools/research/check-encounter-audio.py $root
        exit $LASTEXITCODE
    }
    & build/windows/check-menu.exe $root | Out-Host
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    foreach ($game in 'smuta','rd') {
        & build/windows/check-menu.exe $root $game | Out-Host
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
    }

    # Read back the literal semicolon emitted by older releases as well.
    $bindings = Join-Path $root 'user-data/controls.ini'
    $text = [IO.File]::ReadAllText((Resolve-Path -LiteralPath $bindings).Path)
    if (!$text.Contains('left=scancode:51')) { throw 'Unexpected semicolon binding' }
    [IO.File]::WriteAllText((Resolve-Path -LiteralPath $bindings).Path, $text.Replace('left=scancode:51','left=;'))
    & build/windows/check-menu.exe $root smuta | Out-Host
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    foreach ($game in 'smuta','rd') {
        $root = New-MenuTestRoot
        & build/windows/check-menu.exe $root --pointer $game | Out-Host
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        foreach ($row in 0,22,23) {
            $software = Get-FileHash -LiteralPath (Join-Path $root "software-$row.png")
            $hardware = Get-FileHash -LiteralPath (Join-Path $root "opengl-$row.png")
            if ($software.Hash -ne $hardware.Hash) { throw "$game binding screen differs at row $row" }
        }
    }

    $root = New-MenuTestRoot
    & build/windows/check-menu.exe $root --loss | Out-Host
    if ($LASTEXITCODE) { exit $LASTEXITCODE }

    $root = New-MenuTestRoot
    & build/windows/check-menu.exe $root --checkpoint | Out-Host
    if ($LASTEXITCODE) { exit $LASTEXITCODE }

    $root = New-MenuTestRoot
    & build/windows/check-menu.exe $root --encounter | Out-Host
    if ($LASTEXITCODE) { exit $LASTEXITCODE }

    $root = New-MenuTestRoot
    & build/windows/check-menu.exe $root --voices | Out-Host
    if ($LASTEXITCODE) { exit $LASTEXITCODE }

    $root = New-MenuTestRoot
    & build/windows/check-menu.exe $root --look | Out-Host
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
} finally {
    if (!$KeepResults) {
        foreach ($directory in $testFolders) {
            if ($directory -and (Test-Path -LiteralPath $directory -PathType Container)) {
                py "$PSScriptRoot/clean-test-run.py" $directory
                if ($LASTEXITCODE) { throw "Cannot clean $directory" }
            }
        }
    }
}
