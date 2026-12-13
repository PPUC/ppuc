# Installs the PPUC plugin into Visual Pinball X: copies the ppuc folder beside
# this script into the plugins folder of VPX's settings folder and switches it
# on in that folder's VPinballX.ini, with VPX's own PUP and AltSound plugins,
# which PPUC games use.
#
# Double-click install.bat, which runs this. Or:
#   powershell -ExecutionPolicy Bypass -File install.ps1 [<VPX settings folder>]
# Without an argument the settings folder is VPX's usual one, the newest
# version folder in %APPDATA%\VPinballX. Give one when VPX is started with
# -PrefPath.

param([string]$Prefs = "")

$ErrorActionPreference = "Stop"

# The oldest VPX the plugin runs in: it uses VPX's SDL and plugin API at the
# revision ppuc builds against (VPINBALL_SHA in platforms/config.sh).
$minimumVpx = [version]"10.9"

function Fail([string]$message) {
   Write-Host ""
   Write-Host "The PPUC plugin was NOT installed: $message"
   exit 1
}

$sourceDir = Join-Path $PSScriptRoot "ppuc"
if (-not (Test-Path (Join-Path $sourceDir "plugin.cfg"))) {
   Fail "there is no ppuc folder with a plugin.cfg beside this script ($PSScriptRoot)."
}

if ($Prefs -ne "") {
   if (-not (Test-Path $Prefs -PathType Container)) { Fail "$Prefs is not a folder." }
} else {
   $base = Join-Path $env:APPDATA "VPinballX"
   # VPX keeps one settings folder per minor version (10.8, 10.9, ...) and
   # makes it the first time that version starts. Making it here would skip
   # what VPX does on that first start, so it has to exist.
   $versions = @(Get-ChildItem -Path $base -Directory -ErrorAction SilentlyContinue |
      Where-Object { $_.Name -match '^\d+\.\d+$' } |
      Sort-Object { [version]$_.Name })
   if ($versions.Count -eq 0) {
      Fail "Visual Pinball X has no settings folder in $base yet. Start Visual Pinball X once, quit it, and run this again."
   }
   $Prefs = $versions[-1].FullName
   if ([version]$versions[-1].Name -lt $minimumVpx) {
      Fail "the PPUC plugin needs Visual Pinball X $minimumVpx or newer, and the newest one that has run here is $($versions[-1].Name) ($Prefs). Install a newer Visual Pinball X, start it once, quit it, and run this again."
   }
}

# VPX writes its VPinballX.ini when it quits, over what this changes.
if (Get-Process -ErrorAction SilentlyContinue |
      Where-Object { $_.ProcessName -match '^VPinballX(_BGFX|_GL)?(64)?$' }) {
   Fail "Visual Pinball X is running. Quit it and run this again."
}

Write-Host "Installing the PPUC plugin into $Prefs"

$plugins = Join-Path $Prefs "plugins"
$target = Join-Path $plugins "ppuc"
New-Item -ItemType Directory -Force -Path $plugins | Out-Null
if (Test-Path $target) { Remove-Item -Recurse -Force $target }
Copy-Item -Recurse $sourceDir $target
# Files from a downloaded zip carry the mark of the web; take it off.
Get-ChildItem -Recurse -File $target | Unblock-File
Write-Host "  copied to $target"

$ini = Join-Path $Prefs "VPinballX.ini"
$lines = @()
if (Test-Path $ini) {
   Copy-Item $ini "$ini.bak" -Force
   Write-Host "  kept the previous settings as $ini.bak"
   $lines = [System.IO.File]::ReadAllLines($ini)
}

# Enable = 1 in each section, the section added where it is missing. VPX
# writes every setting it knows with an empty value for its default, so the
# line is usually there already.
$want = @("Plugin.PPUC", "Plugin.PUP", "Plugin.AltSound")
$done = @{}
$seen = @{}
$current = ""
$out = New-Object System.Collections.Generic.List[string]
function Close-Section {
   if ($want -contains $script:current -and -not $script:done[$script:current]) {
      $script:out.Add("Enable = 1")
      $script:done[$script:current] = $true
   }
}
foreach ($line in $lines) {
   if ($line -match '^\[([^\]]*)\]\s*$') {
      Close-Section
      $current = $Matches[1]
      $seen[$current] = $true
      $out.Add($line)
      continue
   }
   if ($want -contains $current -and $line -match '^\s*Enable\s*=') {
      if (-not $done[$current]) {
         $out.Add("Enable = 1")
         $done[$current] = $true
      }
      continue
   }
   $out.Add($line)
}
Close-Section
foreach ($section in $want) {
   if (-not $seen[$section]) {
      $out.Add("")
      $out.Add("[$section]")
      $out.Add("Enable = 1")
   }
}
# UTF-8 without a byte order mark, as VPX writes it.
[System.IO.File]::WriteAllLines($ini, $out, (New-Object System.Text.UTF8Encoding $false))
Write-Host "  switched on the PPUC, PUP and AltSound plugins in $ini"

Write-Host ""
Write-Host "Done. Start Visual Pinball X and play a table with PPUC."
