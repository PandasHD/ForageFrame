# Author: Pandas
# ForagerFix installer. Adds only two files to the game folder: winmm.dll and ForagerFix.ini.
# Does not change data.win, Forager.exe, language files, the Polish translation, the co-op
# mod (version.dll) or saves. If files with these names already exist, they are first copied
# to <game>\ForagerFix_backup\<date_time>\ (an existing backup is never overwritten).
param([string]$GameDir = '')
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent

. (Join-Path $PSScriptRoot 'find_game.ps1')

# Reads a manifest (key=value). Accepts the old Polish file and key names from earlier versions.
function Read-Manifest([string]$dir) {
  $m = @{}
  foreach ($name in 'ForagerFix_install.txt', 'ForagerFix_instalacja.txt') {
    $p = Join-Path $dir $name
    if (Test-Path $p) { Get-Content $p | ForEach-Object { $k, $v = $_ -split '=', 2; $m[$k] = $v }; break }
  }
  if (-not $m['backup'] -and $m['kopia']) { $m['backup'] = $m['kopia'] }
  if (-not $m['restore_foreign_winmm'] -and $m['obca_winmm_przywroc']) { $m['restore_foreign_winmm'] = $m['obca_winmm_przywroc'] }
  return $m
}

if (-not $GameDir) { $GameDir = Find-Game }
if (-not $GameDir -or -not (Test-Path (Join-Path $GameDir 'Forager.exe'))) {
  throw 'Forager.exe not found. Run: install.ps1 -GameDir "path\to\Forager"'
}
$full = (Resolve-Path $GameDir).Path.TrimEnd('\') + '\'
if (Get-Process Forager -ErrorAction SilentlyContinue | Where-Object { -not $_.Path -or $_.Path.StartsWith($full, [StringComparison]::OrdinalIgnoreCase) }) {
  throw 'Forager is running - close the game and try again.'
}

# The DLL: a release package has winmm.dll next to Install.bat; a source checkout builds
# build\winmm.dll (when a compiler is available and the sources are newer).
$dll = Join-Path $repo 'build\winmm.dll'
$src = Join-Path $repo 'src'
if ((Test-Path $src) -and (Find-Compiler)) {
  $srcNewer = (Test-Path $dll) -and [bool](Get-ChildItem $src -Recurse -File | Where-Object { $_.LastWriteTime -gt (Get-Item $dll).LastWriteTime })
  if (-not (Test-Path $dll) -or $srcNewer) {
    Write-Host 'Building build\winmm.dll...'
    & (Join-Path $repo 'build.cmd')
    if ($LASTEXITCODE) { throw 'Build failed.' }
  }
}
if (-not (Test-Path $dll)) { $dll = Join-Path $repo 'winmm.dll' }
if (-not (Test-Path $dll)) {
  throw 'winmm.dll not found. Download the release package (it contains winmm.dll), or build it from source (see README).'
}

$stamp = Get-Date -Format 'yyyy-MM-dd_HHmmss'
$backup = Join-Path $GameDir "ForagerFix_backup\$stamp"
$n = 2; while (Test-Path $backup) { $backup = Join-Path $GameDir "ForagerFix_backup\${stamp}_$n"; $n++ }  # never overwrite an old backup
$manifest = Join-Path $GameDir 'ForagerFix_install.txt'
$old = Read-Manifest $GameDir

# Back up existing files (for example another mod that uses winmm.dll)
$existingDll = Join-Path $GameDir 'winmm.dll'
$foreignDll = $false
if (Test-Path $existingDll) {
  $isOurs = $old['sha256'] -and ((Get-FileHash $existingDll).Hash -eq $old['sha256'])
  # ours = hash from the manifest, or the file contains the text ForagerFix (e.g. a newer build copied by hand)
  if (-not $isOurs) { $isOurs = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($existingDll)).Contains('ForagerFix') }
  if (-not $isOurs) { $foreignDll = $true }
}
# When installing again, keep the information about a foreign winmm.dll from the first install.
$foreignFrom = ''
if (-not $foreignDll -and $old['restore_foreign_winmm'] -eq 'True' -and $old['backup']) { $foreignDll = $true; $foreignFrom = $old['backup'] }
foreach ($f in 'winmm.dll', 'ForagerFix.ini') {
  $p = Join-Path $GameDir $f
  if (Test-Path $p) {
    New-Item -ItemType Directory -Force $backup | Out-Null
    Copy-Item $p (Join-Path $backup $f)
  }
}

Copy-Item $dll $existingDll -Force
$ini = Join-Path $GameDir 'ForagerFix.ini'
if (Test-Path $ini) {
  Write-Host 'ForagerFix.ini already exists - keeping your settings (a copy is in ForagerFix_backup).'
  # Add sections missing from an older file (e.g. [Display]), with comments and default values.
  $have = @([regex]::Matches((Get-Content $ini -Raw), '(?m)^\s*\[([^\]]+)\]') | ForEach-Object { $_.Groups[1].Value.ToLower() })
  $tpl = Get-Content (Join-Path $repo 'ForagerFix.ini') -Raw
  foreach ($blk in [regex]::Split($tpl, '(?m)(?=^\[)')) {
    $m = [regex]::Match($blk, '^\[([^\]]+)\]')
    if ($m.Success -and ($have -notcontains $m.Groups[1].Value.ToLower())) {
      Add-Content $ini ("`r`n" + $blk.TrimEnd()) -Encoding ascii
      Write-Host "Added the missing section [$($m.Groups[1].Value)] to ForagerFix.ini."
    }
  }
} else {
  Copy-Item (Join-Path $repo 'ForagerFix.ini') $ini
}

@(
  "installed=$stamp",
  "sha256=$((Get-FileHash $existingDll).Hash)",
  "backup=$(if ($foreignFrom) { $foreignFrom } elseif (Test-Path $backup) { $backup } else { '' })",
  "restore_foreign_winmm=$foreignDll"
) | Set-Content $manifest -Encoding ascii
$oldManifest = Join-Path $GameDir 'ForagerFix_instalacja.txt'
if (Test-Path $oldManifest) { Remove-Item $oldManifest }  # replaced by ForagerFix_install.txt (same data)

Write-Host ''
Write-Host "ForagerFix installed in: $GameDir"
Write-Host "Settings: $ini (also in the game: Options)"
if (Test-Path $backup) { Write-Host "Backup of previous files: $backup" }
