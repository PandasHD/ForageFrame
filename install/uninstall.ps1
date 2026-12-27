# Author: Pandas
# ForagerFix uninstaller. Removes the mod's winmm.dll (only if it is ours), moves ForagerFix.ini
# and the logs to ForagerFix_backup\<date>_uninstall\ and puts back a foreign winmm.dll if the
# installer found one. Does not touch any other game file.
param([string]$GameDir = '')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'find_game.ps1')
if (-not $GameDir) { $GameDir = Find-Game }
if (-not $GameDir -or -not (Test-Path (Join-Path $GameDir 'Forager.exe'))) { throw 'Forager.exe not found. Run: uninstall.ps1 -GameDir "path\to\Forager"' }
$full = (Resolve-Path $GameDir).Path.TrimEnd('\') + '\'
if (Get-Process Forager -ErrorAction SilentlyContinue | Where-Object { -not $_.Path -or $_.Path.StartsWith($full, [StringComparison]::OrdinalIgnoreCase) }) {
  throw 'Forager is running - close the game and try again.'
}

# Manifest; also accepts the old Polish file and key names from earlier versions.
$dll = Join-Path $GameDir 'winmm.dll'
$m = @{}
foreach ($name in 'ForagerFix_install.txt', 'ForagerFix_instalacja.txt') {
  $p = Join-Path $GameDir $name
  if (Test-Path $p) { Get-Content $p | ForEach-Object { $k, $v = $_ -split '=', 2; $m[$k] = $v }; break }
}
if (-not $m['backup'] -and $m['kopia']) { $m['backup'] = $m['kopia'] }
if (-not $m['restore_foreign_winmm'] -and $m['obca_winmm_przywroc']) { $m['restore_foreign_winmm'] = $m['obca_winmm_przywroc'] }

$stamp = Get-Date -Format 'yyyy-MM-dd_HHmmss'
$save = Join-Path $GameDir "ForagerFix_backup\${stamp}_uninstall"
$n = 2; while (Test-Path $save) { $save = Join-Path $GameDir "ForagerFix_backup\${stamp}_uninstall_$n"; $n++ }
New-Item -ItemType Directory -Force $save | Out-Null

if (Test-Path $dll) {
  $ours = ($m['sha256'] -and (Get-FileHash $dll).Hash -eq $m['sha256']) -or
          [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($dll)).Contains('ForagerFix')
  if ($ours) {
    Remove-Item $dll
    Write-Host 'Removed winmm.dll (ForagerFix).'
  } else {
    Write-Host 'winmm.dll in the game folder is not from ForagerFix - leaving it.'
  }
}
foreach ($f in 'ForagerFix.ini', 'ForagerFix.log', 'ForagerFix_frametimes.csv', 'ForagerFix_install.txt', 'ForagerFix_instalacja.txt') {
  $p = Join-Path $GameDir $f
  if (Test-Path $p) { Move-Item $p (Join-Path $save $f) }
}
if ($m['restore_foreign_winmm'] -eq 'True' -and $m['backup'] -and (Test-Path (Join-Path $m['backup'] 'winmm.dll')) -and -not (Test-Path $dll)) {
  Copy-Item (Join-Path $m['backup'] 'winmm.dll') $dll
  Write-Host 'Restored the previous winmm.dll (from before the install).'
}
Write-Host "Done. Settings and logs moved to: $save"
Write-Host 'The game''s own fullscreen setting is unchanged; "borderless" becomes normal fullscreen.'
