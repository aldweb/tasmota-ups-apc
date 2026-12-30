# HID details and new models

All requests are read-only: interrupt IN, `GET_REPORT` and `GET_DESCRIPTOR`.

| Report | Type | Content | Usage |
|---|---|---|---|
| `0x16` | Input | bit 0 charging, 1 discharging, 2 AC present, 4 below capacity limit, 5 shutdown imminent, 6 time limit expired, 8 need replacement, 9 overload | `85:44 85:45 85:D0 85:42 84:69 85:43 85:4B 84:65` |
| `0x0C` | Input | charge (1 byte), runtime in seconds (2 bytes LE) | `85:66`, `85:68` |
| `0x31` | Feature | input voltage, V (2 bytes LE) | `84:30` |
| `0x50` | Feature | load, % (1 byte) | `84:35` |

Note: on the ES 850G2, report `0x17` is the remaining time limit (120 s), **not** the mains voltage.

## Other models
Product ID `0002` uses the table above (validated). Any other APC product ID is decoded only for fields whose report ID, type, bit offset, size and usage match the descriptor. AC present, discharging, charge and runtime are mandatory, otherwise the status is `UNSUPPORTED`. A matching layout is not proof that values are right: compare with the UPS before relying on it.

## Sending data for a new model
Run `UpsDump` and open an issue with all `UPS:` lines, the model printed on the unit, and readings on mains and on battery. The dump holds no serial number.

Reference: [ES 850G2 descriptor](../tests/es850g2_report_descriptor.hex) (1049 bytes).

Limits: descriptors over 2048 bytes are not read. Non-APC devices and Modbus-only UPS are not supported. One UPS per board.
