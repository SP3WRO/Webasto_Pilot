# Webasto Pilot

**Polski** | [English](README.en.md)

Sterowanie chińskim ogrzewaniem postojowym (tzw. „chińskie webasto”) z telefonu, na płytce LilyGO/TTGO T3 V1.6.1 433 MHz.
Płytka udaje oryginalnego pilota radiowego. Nie trzeba otwierać pieca, ciąć kabli ani dokładać modułu CC1101,
bo program używa radia SX1278, które już jest na płytce.

![Panel w telefonie](docs/img/panel.png)

## Uwaga na spaliny

Piec włączany zdalnie spala olej, gdy nikt przy nim nie stoi.

- Wydech musi wychodzić na zewnątrz, z dala od wlotu powietrza i okien.
- W ogrzewanym miejscu musi działać czujnik tlenku węgla (czadu).
- Nie uruchamiaj pieca w garażu ani w zamkniętym pomieszczeniu.
- Nie odcinaj zasilania, dopóki piec się wychładza.

Używasz programu na własną odpowiedzialność.

## Co potrafi

- Włączanie na 30 min, 1 h, 2 h, 4 h albo bez limitu, z automatycznym wyłączeniem.
- Tryb termostatu (temperatura) albo stałej mocy.
- Odczyt stanu, błędów, napięcia, temperatury wymiennika i otoczenia, z wykresami do 12 godzin wstecz.
- 8 timerów tygodniowych lub jednorazowych.
- MQTT z automatycznym dodaniem do Home Assistant.
- Do trzech sieci WiFi, a bez zasięgu własna sieć `Webasto-Pilot`.
- Panel, ekran, dziennik i MQTT po polsku lub angielsku.
- Ekran OLED z dużymi wartościami zmienianymi co 3 sekundy.
- Aktualizacja z panelu, bez kabla.
- Opcjonalnie: hasło do panelu, limit czasu pracy, wyłączenie przy niskim napięciu.

Wychładzanie, parowanie i aktualizacja:

![Wychładzanie, parowanie i aktualizacja](docs/img/panel2.png)

Ekran płytki (wizualizacja):

![Ekran płytki](docs/img/oled.png)

## Jaki sterownik obsługuje

| Sterownik | Stan |
|---|---|
| Starszy, z mocą H1-H6 (protokół V1) | Działa, sprawdzone na prawdziwym piecu 12 V |
| Z ekranem OLED i nastawą pompy w Hz (protokół V2) | Napisane, sprawdzone tylko na symulatorze |
| Prosty brelok bez ekranu, Bluetooth, inny protokół | Nie zadziała |

Masz piec z protokołem V2? Daj znać w Issues, czy działa, i dołącz raport z diagnostyki.

## Czego potrzebujesz

- LilyGO/TTGO T3 V1.6 lub V1.6.1 w wersji **433 MHz**. Wersja 868/915 MHz się nie nadaje.
- Antena 433 MHz. Nie włączaj płytki bez anteny, bo możesz uszkodzić nadajnik.
- Kabel USB przesyłający dane i zasilanie 5 V.
- Oryginalny pilot, do pierwszego parowania.

## Wgranie

Gotowe pliki wersji 1.3.0 (folder [download](download)):

- [`webasto-pilot-windows.zip`](https://github.com/SP3WRO/Webasto_Pilot/raw/main/download/webasto-pilot-windows.zip) (Windows)
- [`webasto-pilot-full.bin`](https://github.com/SP3WRO/Webasto_Pilot/raw/main/download/webasto-pilot-full.bin), pierwsze wgranie kablem
- [`webasto-pilot-ota.bin`](https://github.com/SP3WRO/Webasto_Pilot/raw/main/download/webasto-pilot-ota.bin), aktualizacja z panelu

### Windows, najprościej

1. Pobierz i **rozpakuj** [`webasto-pilot-windows.zip`](https://github.com/SP3WRO/Webasto_Pilot/raw/main/download/webasto-pilot-windows.zip).
2. Uruchom `WGRAJ.bat` i rób to, co wyświetla. Program sam znajdzie płytkę po podłączeniu.

### Dowolny system

    pip install esptool
    esptool --chip esp32 --baud 460800 write_flash 0x0 webasto-pilot-full.bin

`webasto-pilot-full.bin` kasuje ustawienia i parowanie. Następne wersje wgrywaj z panelu:
Ustawienia → System → plik `webasto-pilot-ota.bin`.

## Pierwsze uruchomienie

1. Połącz telefon z siecią `Webasto-Pilot`. Hasło jest na ekranie płytki.
2. Otwórz `http://192.168.4.1`.
3. Wejdź w Ustawienia → Parowanie pieca i naciśnij **Szukaj pieca**.
4. Naciskaj co chwilę dowolny przycisk na oryginalnym pilocie, żeby nie zgasł.
5. Gdy piec pojawi się na liście, naciśnij **To mój**. Oryginalny pilot działa dalej.
6. W Ustawienia → Język / Language sprawdź język i strefę czasową. Nowa płytka bierze je z pierwszego telefonu,
   który otworzy panel. Od strefy zależą godziny timerów.
7. W Ustawienia → WiFi wpisz domową sieć. Potem panel jest pod `http://webasto.local`
   albo pod adresem z ekranu płytki.

Bez oryginalnego pilota wybierz „Nie mam pilota, stary sterownik H1-H6” i włącz tryb parowania na sterowniku.
Ta droga nie została potwierdzona na prawdziwym piecu. W protokole V2 wystarczy tryb parowania na sterowniku.

## Dlaczego można mu zaufać

- **Każda komenda jest potwierdzana.** Program czeka, aż piec sam zgłosi zmianę, i dopiero wtedy ją pokazuje.
- **Wyłączenie nie odpali pieca.** W protokole V2 POWER działa jak przełącznik. Program wysyła go tylko wtedy,
  gdy zna aktualny stan, a ponawia, gdy dwa kolejne odczyty pokażą brak zmiany.
- **Spóźnione włączenie nie zaskoczy.** Żądanie wygasa po 45 s bez odpowiedzi pieca.
- **Wyłącznik czasowy przeżywa restart płytki.** Rozruch pieca potrafi mocno obciążyć akumulator.
- **Stare komendy MQTT są pomijane.** Komenda „retained” nie włączy pieca po ponownym połączeniu.

Na symulatorze, przy połowie gubionych pakietów, wyłączenie udało się 1000 razy na 1000,
a wszystkie nieudane włączenia (około 3%) zostały zgłoszone.

## Panel i bezpieczeństwo sieci

Domyślnie panel nie ma hasła, więc każdy w Twojej sieci WiFi może włączyć piec. Hasło ustawisz w Ustawienia → Hasło do panelu
(login `admin`). Połączenie nie jest szyfrowane, dlatego **nie wystawiaj panelu do internetu**. Do dostępu z zewnątrz użyj VPN.

Sam protokół V1 nie ma żadnych zabezpieczeń. Kto zna adres Twojego pilota i jest w zasięgu, może sterować piecem.
Usuń adres i ramki z raportu diagnostycznego, zanim go opublikujesz.

## MQTT i Home Assistant

Włącz w Ustawienia → MQTT i Home Assistant. Domyślny temat to `webasto`.

| Temat | Kierunek | Treść |
|---|---|---|
| `webasto/online` | z płytki | `online` / `offline` |
| `webasto/state` | z płytki | JSON: `on`, `state`, `status`, `mode`, `setpoint`, `ambient`, `case`, `voltage`, `pump`, `remaining`, `error` |
| `webasto/set/power` | do płytki | `ON` (bez limitu) lub `OFF` |
| `webasto/set/run` | do płytki | włącz na tyle minut, 1-1440 |
| `webasto/set/mode` | do płytki | `auto` lub `manual` |
| `webasto/set/temp` | do płytki | 8-36 °C |
| `webasto/set/pump` | do płytki | 0.8-7 Hz (V2) albo 1-6 (V1) |

Pola `status` i `error` są w języku ustawionym na płytce. Do automatyzacji używaj pola `state`, które się nie zmienia:
`off`, `startup`, `warming`, `warm_wait`, `pre_run`, `running`, `shutdown`, `shutting`, `cooling`, `unknown`. `offline` oznacza brak łączności z płytką albo z piecem.

## HTTP API

Każde żądanie POST wymaga nagłówka `X-Webasto: 1` i treści JSON.

    curl http://webasto.local/api/state
    curl -X POST http://webasto.local/api/cmd -H "X-Webasto: 1" -H "Content-Type: application/json" -d '{"a":"on","min":60}'
    curl -X POST http://webasto.local/api/cmd -H "X-Webasto: 1" -H "Content-Type: application/json" -d '{"a":"off"}'

Inne komendy: `{"a":"temp","v":20}`, `{"a":"pump","v":3}`, `{"a":"mode","auto":true}`, `{"a":"run","min":90}`.
Pozostałe adresy: `/api/timers`, `/api/history`, `/api/config`, `/api/diag`.

## Gdy coś nie działa

| Objaw | Co zrobić |
|---|---|
| Komputer nie widzi płytki | Zmień kabel USB, wiele służy tylko do ładowania. Potem zainstaluj sterownik CH9102 albo CP210x |
| Timer włącza piec o złej godzinie | Ustaw strefę czasową w Ustawienia → Język / Language |
| „Błąd radia” na ekranie | Zła wersja płytki albo uszkodzone radio. Zanotuj kod |
| Piec nie pojawia się na liście | Podejdź na 3 metry i naciskaj przyciski na pilocie przez całe szukanie |
| „Piec nie odpowiada” | Sprawdź antenę i zasilanie pieca, podejdź bliżej |
| Kilka minut widać „Grzeje”, a jest zimno | W V1 piec tak zgłasza też rozruch. Patrz, czy rośnie temperatura wymiennika |
| Coś innego | Ustawienia → Diagnostyka → Kopiuj raport i załóż Issue |

## Kompilacja

Potrzebne jest [PlatformIO](https://platformio.org/).

    pio run -e t3 -t upload     # kompilacja i wgranie na płytkę
    pio test -e native          # testy logiki na symulowanym piecu
    pio run -e sim              # cały firmware z symulowanym piecem, do QEMU
    node scripts/mock.js        # panel bez płytki, http://localhost:8090

Gdy esptool z PlatformIO zgłosi błąd `get_metavar`, zainstaluj `click==8.1.8` w środowisku PlatformIO.

| Folder | Zawartość |
|---|---|
| `lib/core` | protokół, sterowanie, parowanie i timery, bez zależności od sprzętu |
| `src` | radio, sieć, MQTT, serwer WWW, OLED |
| `web` | panel, pakowany do firmware podczas kompilacji |
| `test` | testy i ramki w formacie z prawdziwych pieców |
| `tools/windows` | wgrywarka dla Windows |
| `download` | gotowe pliki do wgrania |

Historia zmian: [CHANGELOG.md](CHANGELOG.md). Opis ramek radiowych: [docs/protokol.md](docs/protokol.md).

## Przepisy radiowe

Domyślna moc to 10 dBm. W Europie pasmo 433,05-434,79 MHz jest dostępne bez pozwolenia przy małej mocy i ograniczonym czasie nadawania.
Sprawdź zasady w swoim kraju, zanim zwiększysz moc w ustawieniach.

## Licencja i podziękowania

Kod jest na licencji [MIT](LICENSE). Autor: SP3WRO.

Protokół opisali wcześniej [jakkik/DieselHeaterRF](https://github.com/jakkik/DieselHeaterRF)
i [PPTG/DieselPilot](https://github.com/PPTG/DieselPilot) (MIT). Biblioteki i ich licencje: [THIRD_PARTY.md](THIRD_PARTY.md).
Program i dokumentacja powstały z pomocą Claude.

Projekt nie jest związany z firmą Webasto. Nazwa jest znakiem towarowym jej właściciela i pojawia się tu tylko dlatego,
że tak potocznie nazywa się te ogrzewacze.
