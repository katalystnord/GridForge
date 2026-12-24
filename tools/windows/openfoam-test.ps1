# openfoam-test.ps1: a flow solved on Windows by OpenCFD's own build of
# OpenFOAM(R), v2512, as a user has it: its package's files where its
# installer puts them, Microsoft MPI from the same package, no variable set.
#
#     openfoam-test.ps1 CACHE BUILD
#
# CACHE keeps the files the solver needs (its programs and etc, of the
# package's 1.2 GB) between runs; BUILD is GridForge's build folder.
param([Parameter(Mandatory)] [string]$Cache, [Parameter(Mandatory)] [string]$Build)
$ErrorActionPreference = 'Stop'

$url = 'https://dl.openfoam.com/source/v2512/OpenFOAM-v2512-windows-mingw.exe'
$sum = '5fd48b65b77efffa3a773b9cba4160e0a9edabc592ead83264252126f88751eb'
$inside = 'msys64/home/ofuser/OpenFOAM/OpenFOAM-v2512'

if (-not (Test-Path "$Cache/msmpisetup.exe")) {
    New-Item -ItemType Directory -Force $Cache | Out-Null
    curl.exe -sSfL --retry 3 -o package.exe $url
    if ($LASTEXITCODE -ne 0) { throw 'the package did not download' }
    $got = (Get-FileHash package.exe -Algorithm SHA256).Hash
    if ($got -ne $sum) { throw "the package is not the one checked: $got" }
    7z x -y -opackage package.exe msys64.7z thirdParty | Out-Null
    7z x -y "-o$Cache" package/msys64.7z "$inside/platforms" "$inside/etc" "$inside/META-INFO" "$inside/COPYING" | Out-Null
    if ($LASTEXITCODE -ne 0) { throw 'the package did not unpack' }
    Copy-Item package/thirdParty/msmpisetup.exe "$Cache/msmpisetup.exe"
    Remove-Item -Recurse -Force package, package.exe
}

$to = 'C:/Program Files/ESI-OpenCFD/OpenFOAM/v2512'
New-Item -ItemType Directory -Force $to | Out-Null
Copy-Item -Recurse -Force "$Cache/msys64" $to
$root = Split-Path (Split-Path $PSScriptRoot)
$test = (Resolve-Path "$Build/tests/test_openfoam_flow.exe").Path
$study = (Resolve-Path "$Build/src/gf-study.exe").Path
$out = "$env:RUNNER_TEMP/flow"

# Both start at all, their own DLLs found: one that does not says nothing.
& $test | Out-Null
if ($LASTEXITCODE -ne 0) { throw "the test does not run by itself ($LASTEXITCODE)" }
& $study --help | Out-Null
if ($LASTEXITCODE -ne 0) { throw "gf-study does not run ($LASTEXITCODE)" }

# Without Microsoft MPI the solver does not start; GridForge says why.
if (-not (Test-Path "$env:SystemRoot/System32/msmpi.dll")) {
    $env:GF_OPENFOAM_HERE = '1'
    $said = & $test --solve $study "$root/examples" "$out-no-mpi" | Out-String
    if ($said -notmatch 'needs Microsoft MPI') { Write-Host $said; throw 'a missing Microsoft MPI is not said' }
    Write-Host 'without Microsoft MPI: said'
    Start-Process -Wait "$Cache/msmpisetup.exe" -ArgumentList '-unattend', '-force'
    if (-not (Test-Path "$env:SystemRoot/System32/msmpi.dll")) { throw 'Microsoft MPI did not install' }
}

$env:GF_OPENFOAM_HERE = '1'
foreach ($case in '--solve', '--solve-turbulent-pipe', '--pipe-from-rest') {
    & $test $case $study "$root/examples" "$out$case"
    if ($LASTEXITCODE -ne 0) { throw "$case failed ($LASTEXITCODE)" }
}
