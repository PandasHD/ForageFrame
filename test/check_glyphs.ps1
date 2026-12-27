# Author: Pandas
# Test tlumaczen moda: buduje test\lang_test.exe, sprawdza, ze kazdy jezyk gry z local\
# ma tlumaczenie i ze kazdy znak napisu wystepuje juz w pliku jezyka gry (czcionki gry
# maja tylko uzyte glify - nowy znak bylby niewidoczny). Kod wyjscia 0 = OK.
# Uzycie: check_glyphs.ps1 [-GameDir <folder gry>] (domyslnie szuka gry w bibliotekach Steam)
param([string]$GameDir = '')
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
. (Join-Path $repo 'install\find_game.ps1')
if (-not $GameDir) { $GameDir = Find-Game }
if (-not $GameDir) { throw 'Forager not found - use -GameDir' }
$gxx = Find-Compiler
if (-not $gxx) { throw 'llvm-mingw not found - set LLVM_MINGW' }
$out = Join-Path $repo 'build\lang_test.exe'
New-Item -ItemType Directory -Force (Join-Path $repo 'build') | Out-Null
& $gxx -std=c++17 -O1 -static -o $out `
  (Join-Path $repo 'test\lang_test.cpp') (Join-Path $repo 'src\core\lang.cpp')
if ($LASTEXITCODE) { throw 'Budowanie lang_test nieudane' }
$txt = Join-Path $repo 'build\lang_out.txt'
& $out $txt
if ($LASTEXITCODE) { throw "lang_test kod $LASTEXITCODE" }
$lines = [IO.File]::ReadAllLines($txt, [Text.Encoding]::UTF8)
$bad = 0
$seen = @{}
foreach ($ln in $lines) {
  $c = $ln -split "`t"
  if ($c[0] -eq 'config') { "jezyk z config.txt: $($c[1])"; continue }
  if ($c[0] -eq 'fallback') {
    if ($c[1] -ne 'english' -or $c[2] -ne 'nieznany') { $bad++; "BLAD zapasu: $ln" } else { 'zapas (nieznany jezyk -> english): OK' }
    continue
  }
  if ($c[0] -eq 'ERR') { $bad++; "BLAD: jezyk $($c[1]) nie rozpoznany"; continue }
  $lang = $c[0]; $seen[$lang] = $true
  $file = Join-Path $GameDir "local\$lang.json"
  if (-not (Test-Path $file)) { $bad++; "BLAD: brak $file"; continue }
  $set = New-Object 'System.Collections.Generic.HashSet[string]'
  $e = [Globalization.StringInfo]::GetTextElementEnumerator([IO.File]::ReadAllText($file, [Text.Encoding]::UTF8))
  while ($e.MoveNext()) { [void]$set.Add($e.GetTextElement()) }
  foreach ($s in $c[1..2]) {
    $miss = @(); $e2 = [Globalization.StringInfo]::GetTextElementEnumerator($s)
    while ($e2.MoveNext()) { $ch = $e2.GetTextElement(); if ($ch -ne '*' -and -not $set.Contains($ch)) { $miss += $ch } }
    if ($miss) { $bad++; "BLAD ${lang}: '$s' - brak znakow w czcionce: $($miss -join ' ')" }
  }
  "{0,-20} {1,-14} {2}" -f $lang, $c[1], $c[2]
}
foreach ($f in Get-ChildItem (Join-Path $GameDir 'local') -Filter *.json) {
  if (-not $seen[$f.BaseName]) { $bad++; "BLAD: gra ma jezyk $($f.BaseName), a mod nie ma tlumaczenia" }
}
if ($bad) { "BLEDOW: $bad"; exit 1 }
'OK'
