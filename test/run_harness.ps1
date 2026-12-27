# Author: Pandas
# Test limitera bez gry: buduje harness (udajacy Forager.exe, D3D11 + vsync) i mierzy
# czasy klatek bez moda oraz z modem dla MaxFPS=60 i 30.
# "harness" = jak czesto gra wola Present (tempo logiki), "mod" = ostatnie podsumowanie
# z ForagerFix.log (klatki naprawde pokazane na ekranie).
# Uzycie: powershell -ExecutionPolicy Bypass -File test\run_harness.ps1
$ErrorActionPreference = 'Stop'
$r = Split-Path $PSScriptRoot -Parent
. (Join-Path $r 'install\find_game.ps1')
$gxx = Find-Compiler; if (-not $gxx) { throw 'llvm-mingw not found - set LLVM_MINGW' }
$tc = Split-Path $gxx -Parent
$t = Join-Path $r 'build\test'
New-Item -ItemType Directory -Force $t | Out-Null
& "$tc\i686-w64-mingw32-g++.exe" -std=c++17 -O2 -static -o "$t\Forager.exe" "$r\test\harness.cpp" -ld3d11 -lwinmm -luser32
if ($LASTEXITCODE) { throw 'build harness' }
$hz = (Get-CimInstance Win32_VideoController | Select-Object -First 1).CurrentRefreshRate
"Monitor: $hz Hz"
Remove-Item "$t\winmm.dll", "$t\ForagerFix.ini", "$t\ForagerFix.log" -ErrorAction SilentlyContinue
"bez moda (vsync gry): harness " + (& "$t\Forager.exe" 5)
Copy-Item "$r\build\winmm.dll" $t -Force
$fail = 0
foreach ($fps in 60, 30, 60, 30) {
  (Get-Content "$r\ForagerFix.ini") -replace '^MaxFPS=.*', "MaxFPS=$fps" -replace '^LogFrameTimes=.*', 'LogFrameTimes=1' |
    Set-Content "$t\ForagerFix.ini" -Encoding ascii
  $out = & "$t\Forager.exe" 8
  $code = $LASTEXITCODE
  if ($code -ne 0) { $fail++ }
  $mod = (Get-Content "$t\ForagerFix.log" | Where-Object { $_ -match '\[FPS\] ekran' } | Select-Object -Last 1) -replace '^.*\[FPS\] ', ''
  "MaxFPS=$fps (kod wyjscia $code): harness $out"
  "             mod: $mod"
}
if ($fail) { "BLAD: $fail uruchomien zakonczonych bledem"; exit 1 }
'OK'
