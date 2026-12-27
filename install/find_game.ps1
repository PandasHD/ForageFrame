# Author: Pandas
# Shared helpers (dot-sourced by install.ps1, uninstall.ps1 and the tests).

# Forager folder from the Steam libraries (registry + libraryfolders.vdf), or $null.
function Find-Game {
  $cands = @()
  $steam = (Get-ItemProperty 'HKCU:\Software\Valve\Steam' -ErrorAction SilentlyContinue).SteamPath
  if ($steam) {
    $cands += (Join-Path $steam 'steamapps\common\Forager')
    $vdf = Join-Path $steam 'steamapps\libraryfolders.vdf'
    if (Test-Path $vdf) {
      foreach ($m in [regex]::Matches((Get-Content $vdf -Raw), '"path"\s+"([^"]+)"')) {
        $cands += (Join-Path ($m.Groups[1].Value -replace '\\\\', '\') 'steamapps\common\Forager')
      }
    }
  }
  foreach ($c in $cands) { if (Test-Path (Join-Path $c 'Forager.exe')) { return $c } }
  return $null
}

# Full path of the 32-bit llvm-mingw g++ (env LLVM_MINGW = llvm-mingw folder, or on PATH), or $null.
function Find-Compiler {
  if ($env:LLVM_MINGW) {
    $p = Join-Path $env:LLVM_MINGW 'bin\i686-w64-mingw32-g++.exe'
    if (Test-Path $p) { return $p }
  }
  $c = Get-Command 'i686-w64-mingw32-g++.exe' -ErrorAction SilentlyContinue
  if ($c) { return $c.Source }
  return $null
}
