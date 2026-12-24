$ErrorActionPreference = 'Stop'
try { [Console]::OutputEncoding = [Text.Encoding]::UTF8 } catch {}
$tool = if ($env:WP_TOOL) { $env:WP_TOOL } else { Join-Path $PSScriptRoot 'esptool.exe' }
$bin = Join-Path $PSScriptRoot 'webasto-pilot-full.bin'
function Ports { if ($env:WP_PORTS) { @(Get-Content $env:WP_PORTS) } else { @([System.IO.Ports.SerialPort]::GetPortNames() | Sort-Object -Unique) } }

Write-Host ''
Write-Host '  WEBASTO PILOT - wgrywanie na płytkę T3' -ForegroundColor Yellow
Write-Host ''
if (-not (Test-Path $tool) -or -not (Test-Path $bin)) { Write-Host 'Brakuje plików. Uruchom program z folderu, w którym leżą wszystkie pliki.' -ForegroundColor Red; exit 1 }
Write-Host '  1. ODŁĄCZ płytkę od USB.'
Write-Host '  2. Przykręć do niej antenę 433 MHz.'
Write-Host ''
[void](Read-Host '  Gotowe? Naciśnij Enter')
$before = Ports
Write-Host ''
Write-Host '  3. Teraz PODŁĄCZ płytkę kablem USB. Czekam...' -ForegroundColor Cyan
$port = $null
$limit = if ($env:WP_WAIT) { [int]$env:WP_WAIT } else { 90 }
for ($i = 0; $i -lt $limit * 2 -and -not $port; $i++) {
  Start-Sleep -Milliseconds 500
  $new = @(Ports | Where-Object { $before -notcontains $_ })
  if ($new.Count -ge 1) { $port = $new[0] }
}
if (-not $port) {
  Write-Host ''
  Write-Host '  Komputer nie zobaczył płytki.' -ForegroundColor Red
  Write-Host '  - Spróbuj innego kabla USB, bo wiele kabli służy tylko do ładowania.'
  Write-Host '  - Jeśli inny kabel nie pomoże, brakuje sterownika USB (CH9102 albo CP210x).'
  exit 1
}
Write-Host "  Płytka jest na porcie $port. Wgrywam, nie odłączaj jej." -ForegroundColor Green
Write-Host ''
Start-Sleep -Seconds 2
$done = $false
foreach ($baud in 460800, 115200) {
  & $tool --chip esp32 --port $port --baud $baud write_flash 0x0 $bin
  if ($LASTEXITCODE -eq 0) { $done = $true; break }
  Write-Host ''
  if ($baud -ne 115200) { Write-Host '  Nie wyszło, próbuję wolniej...' -ForegroundColor Yellow; Start-Sleep -Seconds 2 }
}
Write-Host ''
if (-not $done) {
  Write-Host '  Nie udało się wgrać. Zrób zdjęcie tego okna i wyślij je Claude.' -ForegroundColor Red
  Write-Host '  Zamknij też programy, które mogą używać portu, np. Arduino albo VS Code.'
  exit 1
}
Write-Host '  GOTOWE!' -ForegroundColor Green
Write-Host '  Połącz telefon z siecią Webasto-Pilot. Hasło jest na ekranie płytki.'
Write-Host '  Potem otwórz w telefonie: http://192.168.4.1'
