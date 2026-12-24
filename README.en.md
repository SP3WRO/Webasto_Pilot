# Webasto Pilot

[Polski](README.md) | **English**

Control a Chinese diesel parking heater (often called a "Chinese Webasto") from your phone, using a LilyGO/TTGO T3 V1.6.1 433 MHz board.
The board acts as the original radio remote. You don't open the heater, cut wires or add a CC1101 module,
because the firmware uses the SX1278 radio already on the board.

![Phone panel](docs/img/panel.png)

> The panel, the OLED screen and the log are in Polish only for now. The [label table](#polish-labels) below covers what you need.

## Exhaust fumes warning

A heater started remotely burns fuel while nobody is next to it.

- The exhaust must lead outside, away from the air intake and windows.
- The heated space must have a working carbon monoxide alarm.
- Don't run the heater in a garage or any closed room.
- Don't cut the power while the heater is cooling down.

You use this software at your own risk.

## Features

- Start for 30 min, 1 h, 2 h, 4 h or without a limit, with automatic shut-off.
- Thermostat mode (temperature) or fixed power mode.
- State, faults, voltage, heat exchanger and ambient temperature, with charts going back up to 12 hours.
- 8 weekly or one-time timers.
- MQTT with Home Assistant discovery.
- Up to three WiFi networks, plus its own `Webasto-Pilot` network when none is in range.
- OLED screen with large values that change every 3 seconds.
- Updates from the panel, without a cable.
- Optional: panel password, maximum run time, low-voltage shut-off.

Cooling down, pairing and updating:

![Cooling down, pairing and updating](docs/img/panel2.png)

Board screen (rendering):

![Board screen](docs/img/oled.png)

## Supported controllers

| Controller | Status |
|---|---|
| Older one with power levels H1-H6 (protocol V1) | Works, tested on a real 12 V heater |
| With an OLED screen and pump rate in Hz (protocol V2) | Implemented, tested on a simulator only |
| Simple key fob without a screen, Bluetooth, other protocols | Won't work |

Do you have a V2 heater? Please open an issue to say whether it works, and attach a diagnostic report.

## What you need

- LilyGO/TTGO T3 V1.6 or V1.6.1, **433 MHz** version. The 868/915 MHz version is not suitable.
- A 433 MHz antenna. Don't power the board without it, as that can damage the transmitter.
- A USB data cable and 5 V power.
- The original remote, for the first pairing.

## Flashing

Ready-made files for version 1.2.0 (folder [download](download)):

- [`webasto-pilot-windows.zip`](https://github.com/SP3WRO/Webasto_Pilot/raw/main/download/webasto-pilot-windows.zip) (Windows)
- [`webasto-pilot-full.bin`](https://github.com/SP3WRO/Webasto_Pilot/raw/main/download/webasto-pilot-full.bin), first flash over USB
- [`webasto-pilot-ota.bin`](https://github.com/SP3WRO/Webasto_Pilot/raw/main/download/webasto-pilot-ota.bin), update from the panel

### Windows, the easy way

1. Download and **extract** [`webasto-pilot-windows.zip`](https://github.com/SP3WRO/Webasto_Pilot/raw/main/download/webasto-pilot-windows.zip).
2. Run `WGRAJ.bat`. Its messages are in Polish. The steps are: unplug the board and attach the antenna, press Enter, plug the board in.
   It finds the board by itself and shows `GOTOWE!` when it is done.

### Any system

    pip install esptool
    esptool --chip esp32 --baud 460800 write_flash 0x0 webasto-pilot-full.bin

`webasto-pilot-full.bin` erases settings and pairing. Install later versions from the panel:
Ustawienia → System → `webasto-pilot-ota.bin`.

## First start

1. Connect your phone to the `Webasto-Pilot` network. The password is on the board's screen.
2. Open `http://192.168.4.1`.
3. Go to Ustawienia → Parowanie pieca (Settings → Heater pairing) and tap **Szukaj pieca** (Find heater).
4. Keep pressing any button on the original remote so that it stays awake.
5. When the heater appears in the list, tap **To mój** (It's mine). The original remote keeps working.
6. Enter your home network in Ustawienia → WiFi. The panel is then at `http://webasto.local`
   or at the address shown on the board's screen.

Without the original remote, choose "Nie mam pilota, stary sterownik H1-H6" and put the controller in pairing mode.
This route has not been confirmed on a real heater. With protocol V2, the controller's pairing mode is enough.

## Why you can rely on it

- **Every command is confirmed.** The firmware waits until the heater itself reports the change, and only then shows it.
- **Switching off can't start the heater.** In protocol V2, POWER is a toggle. The firmware sends it only when it knows
  the current state, and repeats it only after two consecutive readings show no change.
- **No late surprises.** A start request expires after 45 s without an answer from the heater.
- **The shut-off timer survives a board restart.** Starting the heater can put a heavy load on the battery.
- **Old MQTT commands are skipped.** A retained command won't start the heater after a reconnect.

On the simulator, with half of the packets lost, switching off succeeded 1000 times out of 1000,
and every failed start (about 3%) was reported.

## Panel and network security

The panel has no password by default, so anyone on your WiFi can start the heater. Set one in Ustawienia → Hasło do panelu
(user name `admin`). The connection is not encrypted, so **don't expose the panel to the internet**. Use a VPN for remote access.

Protocol V1 itself has no protection. Anyone in range who knows your remote's address can control the heater.
Remove the address and the frames from a diagnostic report before you publish it.

## MQTT and Home Assistant

Turn it on in Ustawienia → MQTT i Home Assistant. The default topic is `webasto`.

| Topic | Direction | Content |
|---|---|---|
| `webasto/online` | from the board | `online` / `offline` |
| `webasto/state` | from the board | JSON: `on`, `status`, `mode`, `setpoint`, `ambient`, `case`, `voltage`, `pump`, `remaining`, `error` |
| `webasto/set/power` | to the board | `ON` (no limit) or `OFF` |
| `webasto/set/run` | to the board | start for this many minutes, 1-1440 |
| `webasto/set/mode` | to the board | `auto` or `manual` |
| `webasto/set/temp` | to the board | 8-36 °C |
| `webasto/set/pump` | to the board | 0.8-7 Hz (V2) or 1-6 (V1) |

The `status` and `error` fields are in Polish. `offline` means no contact with either the board or the heater.

## HTTP API

Every POST request needs the `X-Webasto: 1` header and a JSON body.

    curl http://webasto.local/api/state
    curl -X POST http://webasto.local/api/cmd -H "X-Webasto: 1" -H "Content-Type: application/json" -d '{"a":"on","min":60}'
    curl -X POST http://webasto.local/api/cmd -H "X-Webasto: 1" -H "Content-Type: application/json" -d '{"a":"off"}'

Other commands: `{"a":"temp","v":20}`, `{"a":"pump","v":3}`, `{"a":"mode","auto":true}`, `{"a":"run","min":90}`.
Other paths: `/api/timers`, `/api/history`, `/api/config`, `/api/diag`.

## Troubleshooting

| Symptom | What to do |
|---|---|
| The computer doesn't see the board | Try another USB cable, many only charge. Then install the CH9102 or CP210x driver |
| "Błąd radia" (radio error) on the screen | Wrong board version or a damaged radio. Note the code |
| The heater doesn't appear in the list | Get within 3 metres and keep pressing buttons on the remote during the whole search |
| "Piec nie odpowiada" (heater not responding) | Check the antenna and the heater's power, move closer |
| "Grzeje" (heating) for minutes while it's still cold | V1 heaters report this during start-up too. Watch whether the heat exchanger temperature rises |
| Something else | Ustawienia → Diagnostyka → Kopiuj raport (copy report), then open an issue |

## Polish labels

| Polish | English | Polish | English |
|---|---|---|---|
| Piec | Heater | Wyłączony | Off |
| Timery | Timers | Rozruch | Starting |
| Ustawienia | Settings | Grzeje | Heating |
| Włącz / Wyłącz | Turn on / Turn off | Wychładzanie | Cooling down |
| Bez limitu | No limit | Brak łączności | No connection |
| Termostat | Thermostat | wymiennik | heat exchanger |
| Stała moc | Fixed power | otoczenie, przy sterowniku | ambient, at the controller |
| Zapisz | Save | napięcie | voltage |

## Building

You need [PlatformIO](https://platformio.org/).

    pio run -e t3 -t upload     # build and flash the board
    pio test -e native          # logic tests on a simulated heater
    pio run -e sim              # full firmware with a simulated heater, for QEMU
    node scripts/mock.js        # panel without a board, http://localhost:8090

If PlatformIO's esptool fails with a `get_metavar` error, install `click==8.1.8` in the PlatformIO environment.

| Folder | Contents |
|---|---|
| `lib/core` | protocol, control, pairing and timers, independent of the hardware |
| `src` | radio, network, MQTT, web server, OLED |
| `web` | the panel, packed into the firmware at build time |
| `test` | tests, with frames in the format used by real heaters |
| `tools/windows` | Windows flasher |
| `download` | ready-made files to flash |

Radio frame description: [docs/protocol.en.md](docs/protocol.en.md). Code comments are in Polish.

## Radio regulations

The default power is 10 dBm. In Europe the 433.05-434.79 MHz band is licence-free at low power and with limited transmit time.
Check the rules in your country before raising the power in the settings.

## Licence and credits

The code is released under the [MIT](LICENSE) licence. Author: SP3WRO.

The protocol was described earlier by [jakkik/DieselHeaterRF](https://github.com/jakkik/DieselHeaterRF)
and [PPTG/DieselPilot](https://github.com/PPTG/DieselPilot) (MIT). Libraries and their licences: [THIRD_PARTY.md](THIRD_PARTY.md).
The software and documentation were made with the help of Claude.

This project is not affiliated with Webasto. The name is a trademark of its owner and appears here only because
these heaters are commonly called that.
