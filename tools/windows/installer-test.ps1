# installer-test.ps1 -- GridForge's Windows installer and .zip, as a user
# gets them (docs/windows-installer.md, step 4). The .zip holds the
# tree's files. The .exe carries GridForge's icon and installs silently
# both ways it offers, as FreeCAD's: for all users (/AllUsers: listed in
# the machine's installed programs, the Start menu's shortcut for
# everyone) and for the user alone (/CurrentUser: the user's own entry
# and shortcut). The first copy passes smoke-test.ps1 (version, the box
# solved by the ccx it carries, the window, the licenses); each time the
# uninstaller then leaves nothing behind: no files, no entry, no shortcut.
#
#   pwsh tools/windows/installer-test.ps1 PACKAGES TREE [OPENGL_DIR]
#
# PACKAGES holds cpack's GridForge-*-Windows-x86_64.exe and .zip; TREE is
# the install tree they were made from; OPENGL_DIR as for smoke-test.ps1.
param(
    [Parameter(Mandatory = $true)][string]$Packages,
    [Parameter(Mandatory = $true)][string]$Tree,
    [string]$OpenGL = ""
)
$ErrorActionPreference = "Stop"

function Fail([string]$why) {
    Write-Host "FAIL: $why"
    exit 1
}

function FileList([string]$root) {
    $root = (Resolve-Path $root).Path
    Get-ChildItem -Recurse -File $root |
        ForEach-Object { $_.FullName.Substring($root.Length + 1) } | Sort-Object
}

# Windows's installed programs: the 64-bit and the 32-bit registry views
# (NSIS installers are 32-bit, so theirs is WOW6432Node), and the user's own.
function InstalledEntries {
    $roots = @("HKLM:\Software\Microsoft\Windows\CurrentVersion\Uninstall",
               "HKLM:\Software\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall",
               "HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall")
    foreach ($root in $roots) {
        if (Test-Path $root) {
            Get-ChildItem $root | Where-Object { $_.PSChildName -like "GridForge *" }
        }
    }
}

$exe = @(Get-ChildItem (Join-Path $Packages "GridForge-*-Windows-x86_64.exe"))
$zip = @(Get-ChildItem (Join-Path $Packages "GridForge-*-Windows-x86_64.zip"))
if ($exe.Count -ne 1 -or $zip.Count -ne 1) { Fail "expected one .exe and one .zip in $Packages" }
Write-Host ("the installer: {0} ({1:N0} MB)" -f $exe[0].Name, ($exe[0].Length / 1MB))
Write-Host ("the .zip: {0} ({1:N0} MB)" -f $zip[0].Name, ($zip[0].Length / 1MB))
$treeFiles = FileList $Tree

# The .zip: one top folder, holding the tree's files and no others.
$unzipped = Join-Path $env:RUNNER_TEMP "gridforge-zip"
Expand-Archive -Path $zip[0].FullName -DestinationPath $unzipped -Force
$top = @(Get-ChildItem -Directory $unzipped)
if ($top.Count -ne 1) { Fail "the .zip has $($top.Count) top folders, not one" }
$inZip = FileList $top[0].FullName
$diff = Compare-Object $treeFiles $inZip
if ($diff) { $diff | ForEach-Object { Write-Host "$($_.SideIndicator) $($_.InputObject)" }; Fail "the .zip's files are not the tree's" }
Write-Host "ok: the .zip holds the tree's $($treeFiles.Count) files, in $($top[0].Name)"

# The installer carries GridForge's icon, as GridForge.exe does.
. (Join-Path $PSScriptRoot "icon.ps1")
if (-not (SamePicture (IconPicture $exe[0].FullName) (IconPicture (Join-Path $Tree "bin\GridForge.exe")))) {
    Fail "the installer's icon is not GridForge's"
}
Write-Host "ok: the installer carries GridForge's icon"

# The Start menu's folders: everyone's, and the user's own.
$menus = @{ AllUsers = Join-Path $env:ProgramData "Microsoft\Windows\Start Menu\Programs";
            CurrentUser = Join-Path $env:APPDATA "Microsoft\Windows\Start Menu\Programs" }
function Shortcuts([string]$menu) {
    @(Get-ChildItem -Recurse -File -Filter "GridForge*.lnk" $menu -ErrorAction SilentlyContinue)
}

$smoked = $false
foreach ($mode in @("AllUsers", "CurrentUser")) {
    # Silently, into a folder of the test's own (/D comes last, unquoted,
    # as NSIS takes it).
    $dir = Join-Path $env:RUNNER_TEMP "GridForge installed $mode"
    $p = Start-Process -FilePath $exe[0].FullName -ArgumentList "/S", "/$mode", "/D=$dir" -Wait -PassThru
    if ($p.ExitCode -ne 0) { Fail "the installer ($mode) ended with $($p.ExitCode)" }
    $installed = FileList $dir
    $extra = @($installed | Where-Object { $_ -ne "Uninstall.exe" })
    $diff = Compare-Object $treeFiles $extra
    if ($diff) { $diff | ForEach-Object { Write-Host "$($_.SideIndicator) $($_.InputObject)" }; Fail "the installed files are not the tree's ($mode)" }
    if ($installed -notcontains "Uninstall.exe") { Fail "no Uninstall.exe ($mode)" }
    $key = @(InstalledEntries)
    if ($key.Count -ne 1) { Fail "the installer ($mode) left $($key.Count) entries in installed programs, not one" }
    $where = if ($mode -eq "AllUsers") { "HKEY_LOCAL_MACHINE" } else { "HKEY_CURRENT_USER" }
    if (-not $key[0].Name.StartsWith($where)) { Fail "listed as '$($key[0].Name)', not under $where ($mode)" }
    $other = if ($mode -eq "AllUsers") { "CurrentUser" } else { "AllUsers" }
    if ((Shortcuts $menus[$mode]).Count -ne 1) { Fail "no shortcut in $($menus[$mode]) ($mode)" }
    if ((Shortcuts $menus[$other]).Count -ne 0) { Fail "a shortcut in $($menus[$other]) ($mode)" }
    Write-Host "ok: installed for $mode into '$dir' (the tree's files and Uninstall.exe), listed as '$($key[0].Name)', its shortcut in $($menus[$mode])"

    if (-not $smoked) {
        & pwsh (Join-Path $PSScriptRoot "smoke-test.ps1") $dir $OpenGL
        if ($LASTEXITCODE -ne 0) { Fail "the installed copy failed the smoke test" }
        $smoked = $true
    }

    # The uninstaller, silently; _?= keeps it in place, so it is waited
    # for, and leaves only itself (NSIS cannot delete the running file).
    $p = Start-Process -FilePath (Join-Path $dir "Uninstall.exe") -ArgumentList "/S", "_?=$dir" -Wait -PassThru
    if ($p.ExitCode -ne 0) { Fail "the uninstaller ($mode) ended with $($p.ExitCode)" }
    $left = @(FileList $dir | Where-Object { $_ -ne "Uninstall.exe" })
    if ($left.Count -ne 0) { $left | Write-Host; Fail "the uninstaller ($mode) left $($left.Count) files" }
    if (@(InstalledEntries).Count -ne 0) { Fail "the entry in installed programs is still there ($mode)" }
    if ((Shortcuts $menus[$mode]).Count -ne 0) { Fail "the shortcut is still there ($mode)" }
    Write-Host "ok: uninstalled ($mode): no files left but the uninstaller itself, no entry, no shortcut"
}
