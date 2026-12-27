# Author: Pandas
# Test modulu Display bez gry. Uzycie:
#   powershell -ExecutionPolicy Bypass -File test\run_display_harness.ps1 [-Dll <sciezka winmm.dll>]
param([string]$Dll = (Join-Path (Split-Path $PSScriptRoot -Parent) 'build\winmm.dll'))
$ErrorActionPreference = 'Stop'
$r = Split-Path $PSScriptRoot -Parent
. (Join-Path $r 'install\find_game.ps1')
$gxx = Find-Compiler; if (-not $gxx) { throw 'llvm-mingw not found - set LLVM_MINGW' }
$tc = Split-Path $gxx -Parent
$t = Join-Path $r 'build\test_display'
New-Item -ItemType Directory -Force $t | Out-Null
& "$tc\i686-w64-mingw32-g++.exe" -std=c++17 -O2 -static -o "$t\Forager.exe" "$PSScriptRoot\display_harness.cpp" -ld3d11 -lwinmm -luser32
if ($LASTEXITCODE) { throw 'build harness' }
Copy-Item $Dll "$t\winmm.dll" -Force
$fail = 0
foreach ($mode in 'borderless', 'windowed') {
  Remove-Item "$t\ForagerFix.log" -ErrorAction SilentlyContinue
  "[General]`r`nEnabled=1`r`n[FPS]`r`nMaxFPS=0`r`n[Display]`r`nMode=$mode`r`nDebug=1`r`n" | Set-Content "$t\ForagerFix.ini" -Encoding ascii
  "=== Mode=$mode"
  Push-Location $t
  & "$t\Forager.exe" $mode
  if ($LASTEXITCODE) { $fail++ }
  Pop-Location
  Copy-Item "$t\ForagerFix.log" "$t\ForagerFix_$mode.log" -Force
}
if ($fail) { "HARNESS: BLEDY ($fail)"; exit 1 } else { "HARNESS: OK" }
