# Protokół radiowy

**Polski** | [English](protocol.en.md)

Źródła: DieselHeaterRF, DieselPilot oraz nasłuch prawdziwego pieca V1 (12 V). Rzeczy niepewne są oznaczone.
Wartości w ramkach są szesnastkowe.

## Parametry radia

| | V1 | V2 |
|---|---|---|
| Częstotliwość | 433,920 MHz | 433,92-434,00 MHz, zależnie od egzemplarza |
| Modulacja | GFSK | GFSK |
| Prędkość | 2,4 kb/s | 9,99 kb/s |
| Dewiacja | 25,4 kHz | 11,1 kHz |
| Słowo synchronizacji | `09 1A` | `7E 3C 7E 3C` |
| Długość | stała, 10 bajtów | zmienna, pierwszy bajt to długość |
| Suma kontrolna | brak | CRC-16/Modbus i sprzętowe CRC układu CC1101 |

## V1

    2B  A1 A2 A3 A4  CMD SUB  D1 D2  X

- `A1..A4` to 4-bajtowy adres pilota. Pierwszy bajt **nie jest stały**: DieselPilot używa `01`, a badany pilot miał `06`.
  Program z innym adresem niż zapamiętany nie dostanie odpowiedzi.
- W `X` pewny jest tylko najstarszy bit. Reszta to szum po końcu nadawania.

### Przesunięcie o jeden bit

Dane w takim zapisie są przesunięte o jeden bit, bo prawdziwe słowo synchronizacji to najpewniej `12 34 56`, a nie `09 1A 2B`.
Dlatego wartość składa się z dwóch sąsiednich bajtów: `wartość = D1 * 2 + (D2 >> 7)`.

### Ramki pieca

| CMD SUB | Znaczenie | Wartość z D1 i D2 |
|---|---|---|
| `31 00` | wyłączony | napięcie [V]; gdy D1 to `61`, `62`, `63`: błąd pompy, świecy, czujnika |
| `31 20` | pracuje, także w rozruchu | 1-6: moc H1-H6; od 64: termostat, temperatura = wartość - 64 |
| `32 20` | pracuje | napięcie [V] |
| `31 A0` | dowolny stan pracy | temperatura wymiennika [°C] |
| `31 60` | wychładzanie | gdy D1 to `64`: płomień zgasł |

Kody błędów pochodzą z DieselPilot i nie były sprawdzone.

Temperatura otoczenia jest we wszystkich ramkach poza `31 A0`:

    T = ((D2 & 7F) << 1 | X >> 7) - 30

Przykład: `D2 = 13`, najstarszy bit `X = 0` daje 38 - 30 = 8 °C, tyle samo pokazywał pilot.
Wzór potwierdza jeden odczyt, więc poza okolicą 8 °C traktuj go jako przybliżony.

### Komendy pilota

| CMD SUB D1 | Działanie |
|---|---|
| `29 00 00` | zapytanie o stan |
| `2B AA 80` | następna strona wartości |
| `2B AD 80` | włącz |
| `2B AE 00` | wyłącz |
| `2B A9 00` | więcej |
| `2B A9 80` | mniej |
| `2B AA 00` | zmiana trybu: termostat lub stała moc |
| `21 00 00` | parowanie nowego pilota (niepotwierdzone) |

Włączanie i wyłączanie to osobne komendy, więc można je bezpiecznie powtarzać. Piec podaje jedną wartość naraz.

## V2

Komenda pilota:

    09  CMD  A1 A2 A3 A4  SEQ  CRC_H CRC_L  00  HW_H HW_L

| CMD | Działanie |
|---|---|
| `23` | zapytanie o stan |
| `24` | zmiana trybu |
| `2B` | POWER, **przełącznik** włącz/wyłącz |
| `3C` / `3E` | więcej / mniej |

Ramkę powtarza się 10 razy z tym samym `SEQ`. `CRC` to Modbus z pierwszych 7 bajtów.
`HW` to CRC układu CC1101 (wielomian `8005`, start `FFFF`) z 10 bajtów. SX1278 go nie liczy, więc robi to program.

Status pieca, bajty liczone od zera:

| Bajt | Znaczenie |
|---|---|
| 0 | długość, `15` albo `17` |
| 1 | `AA` w trybie parowania |
| 2-5 | adres |
| 6 | stan: 0 wyłączony, 1-4 rozruch, 5 grzeje, 6-8 wyłączanie i wychładzanie |
| 7 | kod błędu |
| 8-9 | napięcie × 10 |
| 10 | temperatura otoczenia, ze znakiem |
| 12 | temperatura wymiennika |
| 13 | temperatura zadana |
| 14 | `32`: termostat, inaczej stała moc |
| 15 | pompa × 10 [Hz] |
| ostatnie dwa | CRC Modbus z poprzednich bajtów |
