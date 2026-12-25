# smoke-test.ps1 -- GridForge's Windows install tree, run as a user's
# machine would run it (docs/windows-installer.md, steps 2 and 4): nothing
# on PATH but Windows's own folders, no GF_CCX. It says its version, it
# solves the box study with the ccx it carries, the window opens and stays
# open, and it carries the licenses and its icon.
#
#   pwsh tools/windows/smoke-test.ps1 INSTALLED [OPENGL_DIR]
#
# INSTALLED is the tree (bin, lib, share). OPENGL_DIR, if given, holds
# Mesa's opengl32.dll and libgallium_wgl.dll: the runner's own OpenGL is
# too old for VTK, so they go beside GridForge.exe for the window's check
# and are taken away after it.
param(
    [Parameter(Mandatory = $true)][string]$Installed,
    [string]$OpenGL = ""
)
$ErrorActionPreference = "Stop"
$here = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$root = (Resolve-Path $Installed).Path
$bin = Join-Path $root "bin"
$kit = Join-Path $root "lib\gridforge\toolkits\calculix"

function Fail([string]$why) {
    Write-Host "FAIL: $why"
    exit 1
}

$env:PATH = "$env:SystemRoot\system32;$env:SystemRoot;$env:SystemRoot\System32\Wbem"
Remove-Item Env:GF_CCX -ErrorAction SilentlyContinue

$version = & (Join-Path $bin "GridForge.exe") --version
if ($LASTEXITCODE -ne 0 -or -not ($version -match "^GridForge ")) { Fail "--version does not say GridForge (exit $LASTEXITCODE)" }
Write-Host "ok: $version"

foreach ($file in @("$kit\ccx.exe", "$kit\gf-calculix.exe", "$kit\toolkit.json",
                    "$root\share\doc\ccx\gpl-2.0.txt", "$root\share\doc\gridforge\NOTICE",
                    "$root\share\doc\gridforge\LICENSE", "$root\share\doc\gridforge\licenses\MIT.txt",
                    "$bin\platforms\qwindows.dll", "$bin\iconengines\qsvgicon.dll")) {
    if (-not (Test-Path $file)) { Fail "not installed: $file" }
}
Write-Host "ok: ccx, the CalculiX adapter, the licenses and Qt's plugins are in place"

# GridForge.exe carries GridForge's icon: Windows draws it, not the blank
# one it gives a program without one (gf-study.exe, a console program,
# has none).
. (Join-Path $PSScriptRoot "icon.ps1")
$icon = IconPicture (Join-Path $bin "GridForge.exe")
if (SamePicture $icon (IconPicture (Join-Path $bin "gf-study.exe"))) { Fail "GridForge.exe has no icon of its own" }
Write-Host "ok: GridForge.exe carries its icon"

$work = Join-Path ([System.IO.Path]::GetTempPath()) ("gf-smoke-" + [guid]::NewGuid())
New-Item -ItemType Directory $work | Out-Null
try {
    $log = Join-Path $work "solve.log"
    & (Join-Path $bin "gf-study.exe") solve `
        "$here\tests\fixtures\calculix\box-setup\tension.json" "$here\tests\fixtures\step\box.step" `
        --size 5 --order 2 -o (Join-Path $work "job") *> $log
    $code = $LASTEXITCODE
    $text = Get-Content -Raw $log
    if ($code -ne 0) { Write-Host $text; Fail "the box was not solved (exit $code)" }
    if (-not ($text -match "ccx started: .*toolkits[/\\]calculix[/\\]ccx")) { Write-Host $text; Fail "not solved by the ccx it carries" }
    if (-not ($text -match "solved by CalculiX Version 2\.24")) { Write-Host $text; Fail "not CalculiX 2.24" }
    Write-Host "ok: the box solved by the ccx it carries (CalculiX 2.24)"
} finally {
    Remove-Item -Recurse -Force $work -ErrorAction SilentlyContinue
}

# The window: a missing DLL or Qt plugin ends the program at once.
$placed = @()
if ($OpenGL) {
    foreach ($dll in @("opengl32.dll", "libgallium_wgl.dll")) {
        Copy-Item (Join-Path $OpenGL $dll) $bin
        $placed += (Join-Path $bin $dll)
    }
    $env:GALLIUM_DRIVER = "llvmpipe"
}
try {
    $window = Start-Process -FilePath (Join-Path $bin "GridForge.exe") -PassThru
    Start-Sleep -Seconds 20
    if ($window.HasExited) { Fail "the window ended by itself (exit $($window.ExitCode))" }
    Stop-Process -Id $window.Id -Force
    # Ended, so its DLLs are let go before they are taken away below.
    $window.WaitForExit()
    Write-Host "ok: the window opened and stayed open for 20 s"
} finally {
    foreach ($dll in $placed) { Remove-Item -Force $dll }
}
