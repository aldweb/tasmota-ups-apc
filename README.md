# Tasmota APC UPS driver (ESP32-S3, USB)

[![Platform](https://img.shields.io/badge/Platform-ESP32-informational?logo=espressif&logoColor=white)](https://www.espressif.com/)
[![Tasmota](https://img.shields.io/badge/Compatible%20with-Tasmota-00ADD8?logo=tasmota&logoColor=white)](https://tasmota.github.io/docs/)
[![Latest Version](https://img.shields.io/github/v/tag/aldweb/tasmota-ups-apc?label=Latest%20Version&logo=github&color=blue)](https://github.com/aldweb/tasmota-ups-apc/releases)
[![License: GPL](https://img.shields.io/badge/License-GPL-yellow.svg)](https://opensource.org/licenses/GPL)

<img width="219" height="165" align="left" alt="image" src="images/back_ups_es_850g2.png" style="margin-right: 20px; margin-bottom: 20px;" />
Turns an ESP32-S3 running [Tasmota](https://tasmota.github.io/docs/) into a network monitor for a USB APC UPS. So far, tested with a Back-UPS ES 850G2.
<br clear="all" />

## Overview
```
APC UPS --USB--> ESP32-S3 (Tasmota) --Wi-Fi--> MQTT, web UI, rules
                                             |-> NUT server      (TCP 3493)
                                             |-> apcupsd server  (TCP 3551)
```

## Features

- Status, battery charge, runtime, input voltage, load and model name
- MQTT telemetry, immediate publish on status change, web UI rows
- Read-only NUT and apcupsd (NIS) servers, each with a configurable port
- apcupsd-like thresholds, set from the Tasmota console
- Report descriptor dump to help add new models

<img width="359" height="560" alt="image" src="images/tasmota_ups_apc_interface.png" />

## Compatibility and test status
| Item | State |
|---|---|
| Back-UPS ES 850G2 / BE850G2-FR (`051d:0002`), 230 V | Tested on hardware: `OL`, `OB DISCHRG`, `OL CHRG`, charge, runtime, voltage, load, model, `UpsDump` |
| USB unplug/replug | `STALE` and recovery observed |
| Other APC models (`051d:xxxx`) | Decoded only where the report descriptor matches; **no hardware test** |
| NUT server (port 3493) | Tested with the Home Assistant integration; `upsc` and `upsmon` not reported |
| apcupsd server (port 3551) | Tested with `apcaccess status` on Windows; automatic shutdown not tested |
| Console commands | Port below 1024 refused and `UpsMinutes` kept after restart: tested. Other commands: host tests or untested |
| On-battery delay | Untested |
| `LB` | Raised by the driver threshold during an outage (`UpsBatteryLevel 100`): tested. Real low battery not tested |
| `RB`, `OVER` | Never triggered on hardware |

Do not rely on this driver for automatic shutdown until you have tested your own chain.

## Quick start
1. Wire the board: [docs/HARDWARE.md](docs/HARDWARE.md)
2. Build and flash: [docs/BUILD.md](docs/BUILD.md)
3. Configure: [docs/CONFIGURATION.md](docs/CONFIGURATION.md)
4. Connect clients: [docs/INTEGRATION.md](docs/INTEGRATION.md)

More: [HID details and new models](docs/HID.md), [troubleshooting](docs/TROUBLESHOOTING.md), [contributing](CONTRIBUTING.md), [changelog](CHANGELOG.md).

## Security
Neither server authenticates anyone, and traffic is not encrypted. Use it on a trusted LAN only and never forward these ports to the Internet. Set a Tasmota web password.

## Prebuilt firmware
A ready-to-use binary is available: [`tasmota32s3-ups-apc_v16.1.0.bin`](firmware/tasmota32s3-ups-apc_v16.1.0.bin). It is for **ESP32-S3 boards with QIO flash** that already run Tasmota32-S3. It is not suitable for octal-flash (OPI) modules, and it does not use PSRAM.

1. Install the standard Tasmota32-S3 firmware with the [Tasmota web installer](https://tasmota.github.io/install/) and set up Wi-Fi.
2. In the Tasmota web UI, open **Firmware Upgrade → Upgrade by file upload**.
3. Select the `.bin` file and click **Start upgrade**.
4. After the reboot, connect the UPS to the native USB port (see [Hardware](docs/HARDWARE.md)).

This file is an update image: do not flash it at address `0x0`. The serial console is on the UART port only. Do not upgrade from the official OTA URL afterwards, as this would remove the driver.

Built from this repository and [Tasmota v16.1.0](https://github.com/arendst/Tasmota/tree/v16.1.0) (GPL-3.0). To build it yourself, see [Build and flash](docs/BUILD.md).

## License and credits
GPL-3.0-only, like Tasmota.
- USB transport inspired by [Driftah9/esp32-s3-nut-node](https://github.com/Driftah9/esp32-s3-nut-node) (declared MIT)
- ES 850G2 report map checked against [NUT issue 1304](https://github.com/networkupstools/nut/issues/1304)
- NIS protocol behaviour read from the [apcupsd sources](https://github.com/networkupstools/apcupsd); no code copied

APC, Back-UPS and Tasmota are names of their respective owners. This project is not affiliated with them.
