param([string]$Lang = '')
if (-not $Lang) { $Lang = if ((Get-UICulture).Name -like 'pl*') { 'pl' } else { 'en' } }
function T($pl, $en) { if ($Lang -eq 'pl') { $pl } else { $en } }
$ErrorActionPreference = 'Stop'
try { [Console]::OutputEncoding = [Text.Encoding]::UTF8 } catch {}
$tool = if ($env:WP_TOOL) { $env:WP_TOOL } else { Join-Path $PSScriptRoot 'esptool.exe' }
$bin = Join-Path $PSScriptRoot 'webasto-pilot-full.bin'
function Ports { if ($env:WP_PORTS) { @(Get-Content $env:WP_PORTS) } else { @([System.IO.Ports.SerialPort]::GetPortNames() | Sort-Object -Unique) } }

Write-Host ''
Write-Host (T '  WEBASTO PILOT - wgrywanie na płytkę T3' '  WEBASTO PILOT - flashing the T3 board') -ForegroundColor Yellow
Write-Host ''
if (-not (Test-Path $tool) -or -not (Test-Path $bin)) { Write-Host (T 'Brakuje plików. Uruchom program z folderu, w którym leżą wszystkie pliki.' 'Files are missing. Extract the whole package and run this from its folder.') -ForegroundColor Red; exit 1 }
Write-Host (T '  1. ODŁĄCZ płytkę od USB.' '  1. UNPLUG the board from USB.')
Write-Host (T '  2. Przykręć do niej antenę 433 MHz.' '  2. Screw on the 433 MHz antenna.')
Write-Host ''
[void](Read-Host (T '  Gotowe? Naciśnij Enter' '  Ready? Press Enter'))
$before = Ports
Write-Host ''
Write-Host (T '  3. Teraz PODŁĄCZ płytkę kablem USB. Czekam...' '  3. Now PLUG IN the board with a USB cable. Waiting...') -ForegroundColor Cyan
$port = $null
$limit = if ($env:WP_WAIT) { [int]$env:WP_WAIT } else { 90 }
for ($i = 0; $i -lt $limit * 2 -and -not $port; $i++) {
  Start-Sleep -Milliseconds 500
  $new = @(Ports | Where-Object { $before -notcontains $_ })
  if ($new.Count -ge 1) { $port = $new[0] }
}
if (-not $port) {
  Write-Host ''
  Write-Host (T '  Komputer nie zobaczył płytki.' '  The computer did not see the board.') -ForegroundColor Red
  Write-Host (T '  - Spróbuj innego kabla USB, bo wiele kabli służy tylko do ładowania.' '  - Try another USB cable, many cables only charge.')
  Write-Host (T '  - Jeśli inny kabel nie pomoże, brakuje sterownika USB (CH9102 albo CP210x).' '  - If that does not help, the USB driver is missing (CH9102 or CP210x).')
  exit 1
}
Write-Host (T "  Płytka jest na porcie $port. Wgrywam, nie odłączaj jej." "  The board is on port $port. Flashing, do not unplug it.") -ForegroundColor Green
Write-Host ''
Start-Sleep -Seconds 2
$done = $false
foreach ($baud in 460800, 115200) {
  & $tool --chip esp32 --port $port --baud $baud write_flash 0x0 $bin
  if ($LASTEXITCODE -eq 0) { $done = $true; break }
  Write-Host ''
  if ($baud -ne 115200) { Write-Host (T '  Nie wyszło, próbuję wolniej...' '  That failed, trying a lower speed...') -ForegroundColor Yellow; Start-Sleep -Seconds 2 }
}
Write-Host ''
if (-not $done) {
  Write-Host (T '  Nie udało się wgrać. Zrób zdjęcie tego okna i zgłoś problem na GitHubie.' '  Flashing failed. Take a photo of this window and open an issue on GitHub.') -ForegroundColor Red
  Write-Host (T '  Zamknij też programy, które mogą używać portu, np. Arduino albo VS Code.' '  Also close programs that may use the port, such as Arduino or VS Code.')
  exit 1
}
Write-Host (T '  GOTOWE!' '  DONE!') -ForegroundColor Green
Write-Host (T '  Połącz telefon z siecią Webasto-Pilot. Hasło jest na ekranie płytki.' '  Connect your phone to the Webasto-Pilot network. The password is on the board''s screen.')
Write-Host (T '  Potem otwórz w telefonie: http://192.168.4.1' '  Then open on the phone: http://192.168.4.1')
