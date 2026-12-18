@echo off
rem Rayman Legends Retold VR installer. Double click it, or use: "Install RaymanRetoldVR.bat" install   or   "Install RaymanRetoldVR.bat" uninstall
rem It only touches the game folder. No game files are changed, and uninstall puts the game folder back as it was.
setlocal
set "RRVR_HERE=%~dp0"
set "RRVR_ARG=%~1"
set "RRVR_SELF=%~f0"
powershell -NoProfile -ExecutionPolicy Bypass -Command "$t = Get-Content -LiteralPath $env:RRVR_SELF -Raw; $s = $t.Substring($t.IndexOf('#PS' + 'START') + 8); Invoke-Expression $s"
set "RRVR_RESULT=%ERRORLEVEL%"
if "%RRVR_ARG%"=="" pause
exit /b %RRVR_RESULT%

#PSSTART
$ErrorActionPreference = 'Stop'
$here = $env:RRVR_HERE
$files = Join-Path $here 'files'
$arg = $env:RRVR_ARG
$exe = 'RaymanLegendsRetold_steam.exe'
$appid = '4084710'
$backupLoader = 'openxr_loader.dll.before_vr'

function Find-Game {
    $roots = New-Object System.Collections.ArrayList
    try {
        $steam = (Get-ItemProperty 'HKCU:\Software\Valve\Steam').SteamPath
        if ($steam) {
            $steam = $steam -replace '/', '\'
            [void]$roots.Add($steam)
            $vdf = Join-Path $steam 'steamapps\libraryfolders.vdf'
            if (Test-Path -LiteralPath $vdf) {
                foreach ($m in [regex]::Matches((Get-Content -LiteralPath $vdf -Raw), '"path"\s+"([^"]+)"')) {
                    [void]$roots.Add(($m.Groups[1].Value -replace '\\\\', '\'))
                }
            }
        }
    } catch { }
    foreach ($r in $roots) {
        $acf = Join-Path $r "steamapps\appmanifest_$appid.acf"
        if (Test-Path -LiteralPath $acf) {
            $m = [regex]::Match((Get-Content -LiteralPath $acf -Raw), '"installdir"\s+"([^"]+)"')
            if ($m.Success) {
                $g = Join-Path $r ('steamapps\common\' + $m.Groups[1].Value)
                if (Test-Path -LiteralPath (Join-Path $g $exe)) { return $g }
            }
        }
        $g = Join-Path $r 'steamapps\common\Rayman Legends Retold'
        if (Test-Path -LiteralPath (Join-Path $g $exe)) { return $g }
    }
    return $null
}

function Fail($text) {
    Write-Host ''
    Write-Host "Rayman VR: $text" -ForegroundColor Red
    exit 1
}

# Our version.dll carries the text RaymanRetoldVR. Any other version.dll belongs to another mod.
function Is-Ours($path) {
    if (-not (Test-Path -LiteralPath $path)) { return $false }
    $bytes = [System.IO.File]::ReadAllBytes($path)
    $text = [System.Text.Encoding]::ASCII.GetString($bytes)
    return $text.Contains('RaymanRetoldVR')
}

function Same-File($a, $b) {
    return (Get-FileHash -LiteralPath $a -Algorithm SHA256).Hash -eq (Get-FileHash -LiteralPath $b -Algorithm SHA256).Hash
}

function Install-Mod($game) {
    $proxy = Join-Path $game 'version.dll'
    $chain = Join-Path $game 'version_chain.dll'
    if ((Test-Path -LiteralPath $proxy) -and -not (Is-Ours $proxy)) {
        # Another mod's version.dll: keep it, and ours loads it.
        if (Test-Path -LiteralPath $chain) { Fail 'version.dll from another mod is in the game folder, and version_chain.dll is too. Move one of them away, then run this again.' }
        Rename-Item -LiteralPath $proxy -NewName 'version_chain.dll'
        Write-Host 'Another mod''s version.dll was found. It was renamed to version_chain.dll and still loads with this mod.' -ForegroundColor Yellow
    }
    $loader = Join-Path $game 'openxr_loader.dll'
    $keep = Join-Path $game $backupLoader
    if ((Test-Path -LiteralPath $loader) -and -not (Test-Path -LiteralPath $keep) -and -not (Same-File $loader (Join-Path $files 'openxr_loader.dll'))) {
        Rename-Item -LiteralPath $loader -NewName $backupLoader
        Write-Host "An openxr_loader.dll was already in the game folder. It was kept as $backupLoader and comes back on uninstall." -ForegroundColor Yellow
    }
    foreach ($f in Get-ChildItem -LiteralPath $files -File) {
        Copy-Item -LiteralPath $f.FullName -Destination $game -Force
        $dst = Join-Path $game $f.Name
        if (-not (Test-Path -LiteralPath $dst)) { Fail "$($f.Name) did not copy." }
        if (-not (Same-File $f.FullName $dst)) { Fail "$($f.Name) did not copy correctly." }
        # Files from a downloaded zip carry a "came from the internet" mark, which can stop the DLLs loading.
        Unblock-File -LiteralPath $dst
    }
    Write-Host ''
    Write-Host 'Rayman Legends Retold VR is installed.' -ForegroundColor Green
    Write-Host 'Start SteamVR or connect Virtual Desktop, then start the game from Steam. VR starts by itself.'
    Write-Host 'Hold both sticks in for half a second, or press Insert, to open the VR settings menu.'
    $runtime = $null
    try { $runtime = (Get-ItemProperty 'HKLM:\SOFTWARE\Khronos\OpenXR\1' -ErrorAction Stop).ActiveRuntime } catch { }
    if (-not $runtime) {
        Write-Host ''
        Write-Host 'Warning: no OpenXR runtime is set on this PC.' -ForegroundColor Yellow
        Write-Host 'In SteamVR settings, under OpenXR, set SteamVR as the OpenXR runtime, or use Virtual Desktop.'
    } else {
        Write-Host "OpenXR runtime: $runtime"
    }
    $sac = $null
    try { $sac = (Get-MpComputerStatus -ErrorAction Stop).SmartAppControlState } catch { }
    if ($sac -and $sac -ne 'Off') {
        Write-Host ''
        Write-Host "Warning: Windows Smart App Control is $sac on this PC." -ForegroundColor Yellow
        Write-Host 'It can block mod DLLs that are not signed, and this mod is not signed. If the game runs flat, check this first. See the README.'
    }
}

function Uninstall-Mod($game) {
    $proxy = Join-Path $game 'version.dll'
    if (Is-Ours $proxy) { Remove-Item -LiteralPath $proxy -Force }
    $chain = Join-Path $game 'version_chain.dll'
    if ((Test-Path -LiteralPath $chain) -and -not (Test-Path -LiteralPath $proxy)) {
        Rename-Item -LiteralPath $chain -NewName 'version.dll'
        Write-Host 'The other mod''s version.dll was put back.'
    }
    $loader = Join-Path $game 'openxr_loader.dll'
    if ((Test-Path -LiteralPath $loader) -and (Same-File $loader (Join-Path $files 'openxr_loader.dll'))) { Remove-Item -LiteralPath $loader -Force }
    $keep = Join-Path $game $backupLoader
    if ((Test-Path -LiteralPath $keep) -and -not (Test-Path -LiteralPath $loader)) {
        Rename-Item -LiteralPath $keep -NewName 'openxr_loader.dll'
        Write-Host 'The openxr_loader.dll that was there before was put back.'
    }
    foreach ($n in @('RaymanRetoldVR.ini', 'RaymanRetoldVR.log', 'RaymanRetoldVR_prev1.log', 'RaymanRetoldVR_prev2.log', 'vrlab_command.txt')) {
        $p = Join-Path $game $n
        if (Test-Path -LiteralPath $p) { Remove-Item -LiteralPath $p -Force }
    }
    Write-Host ''
    Write-Host 'Rayman Legends Retold VR is uninstalled. The game folder is back to how it was.' -ForegroundColor Green
    Write-Host 'The game''s own settings are kept. Settings the VR mod changed in the game (for example ray tracing) stay as they are; set them in the game''s options if you want them back.'
}

if (-not (Test-Path -LiteralPath (Join-Path $files 'version.dll'))) { Fail 'the files folder is missing. Unzip everything before running this.' }
if (Get-Process -Name 'RaymanLegendsRetold_steam' -ErrorAction SilentlyContinue) { Fail 'close the game first, then run this again.' }

$game = Find-Game
if (-not $game) {
    Write-Host 'Could not find Rayman Legends Retold automatically.'
    if ($arg) { Fail 'game folder not found.' }
    $game = Read-Host "Paste the game folder (the one holding $exe)"
    $game = $game.Trim('"', ' ')
    if (-not (Test-Path -LiteralPath (Join-Path $game $exe))) { Fail "$exe is not in that folder." }
}
Write-Host "Game folder: $game"

$choice = $arg
if (-not $choice) {
    Write-Host ''
    Write-Host '  1  Install or update Rayman Legends Retold VR'
    Write-Host '  2  Uninstall'
    $pick = Read-Host 'Type 1 or 2 and press Enter'
    if ($pick -eq '1') { $choice = 'install' }
    elseif ($pick -eq '2') { $choice = 'uninstall' }
    else { Fail 'nothing done.' }
}
if ($choice -eq 'install') { Install-Mod $game }
elseif ($choice -eq 'uninstall') { Uninstall-Mod $game }
else { Fail "unknown choice $choice" }
exit 0
