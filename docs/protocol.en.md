# Radio protocol

[Polski](protokol.md) | **English**

Sources: DieselHeaterRF, DieselPilot and listening to a real V1 heater (12 V). Uncertain points are marked.
Values in frames are hexadecimal.

## Radio parameters

| | V1 | V2 |
|---|---|---|
| Frequency | 433.920 MHz | 433.92-434.00 MHz, varies between units |
| Modulation | GFSK | GFSK |
| Bit rate | 2.4 kb/s | 9.99 kb/s |
| Deviation | 25.4 kHz | 11.1 kHz |
| Sync word | `09 1A` | `7E 3C 7E 3C` |
| Length | fixed, 10 bytes | variable, the first byte is the length |
| Checksum | none | CRC-16/Modbus and the CC1101 hardware CRC |

## V1

    2B  A1 A2 A3 A4  CMD SUB  D1 D2  X

- `A1..A4` is the remote's 4-byte address. The first byte is **not constant**: DieselPilot uses `01`, the tested remote had `06`.
  A transmitter with an address the heater hasn't stored gets no answer.
- Only the top bit of `X` is reliable. The rest is noise after the end of the transmission.

### One-bit shift

Written this way, the data is shifted by one bit, because the real sync word is most likely `12 34 56` rather than `09 1A 2B`.
That is why a value is assembled from two neighbouring bytes: `value = D1 * 2 + (D2 >> 7)`.

### Heater frames

| CMD SUB | Meaning | Value from D1 and D2 |
|---|---|---|
| `31 00` | off | voltage [V]; when D1 is `61`, `62`, `63`: pump, glow plug, sensor fault |
| `31 20` | running, start-up included | 1-6: power H1-H6; from 64: thermostat, temperature = value - 64 |
| `32 20` | running | voltage [V] |
| `31 A0` | any running state | heat exchanger temperature [°C] |
| `31 60` | cooling down | when D1 is `64`: flame went out |

The fault codes come from DieselPilot and have not been verified.

Ambient temperature is in every frame except `31 A0`:

    T = ((D2 & 7F) << 1 | X >> 7) - 30

Example: `D2 = 13` with the top bit of `X = 0` gives 38 - 30 = 8 °C, the same as the remote showed.
A single reading confirms the formula, so treat it as approximate away from 8 °C.

### Remote commands

| CMD SUB D1 | Action |
|---|---|
| `29 00 00` | status request |
| `2B AA 80` | next page of values |
| `2B AD 80` | turn on |
| `2B AE 00` | turn off |
| `2B A9 00` | up |
| `2B A9 80` | down |
| `2B AA 00` | change mode: thermostat or fixed power |
| `21 00 00` | pair a new remote (unconfirmed) |

On and off are separate commands, so they are safe to repeat. The heater reports one value at a time.

## V2

Remote command:

    09  CMD  A1 A2 A3 A4  SEQ  CRC_H CRC_L  00  HW_H HW_L

| CMD | Action |
|---|---|
| `23` | status request |
| `24` | change mode |
| `2B` | POWER, an on/off **toggle** |
| `3C` / `3E` | up / down |

A frame is repeated 10 times with the same `SEQ`. `CRC` is Modbus over the first 7 bytes.
`HW` is the CC1101 CRC (polynomial `8005`, initial value `FFFF`) over 10 bytes. The SX1278 doesn't compute it, so the firmware does.

Heater status, bytes counted from zero:

| Byte | Meaning |
|---|---|
| 0 | length, `15` or `17` |
| 1 | `AA` in pairing mode |
| 2-5 | address |
| 6 | state: 0 off, 1-4 start-up, 5 heating, 6-8 shutting and cooling down |
| 7 | fault code |
| 8-9 | voltage × 10 |
| 10 | ambient temperature, signed |
| 12 | heat exchanger temperature |
| 13 | set temperature |
| 14 | `32`: thermostat, otherwise fixed power |
| 15 | pump × 10 [Hz] |
| last two | Modbus CRC of the preceding bytes |
