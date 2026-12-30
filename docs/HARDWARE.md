# Hardware

## Required
- ESP32-S3 board with two USB ports (UART and native USB). Tested with an ESP32-S3-N16R8 board.
- The UPS USB **data** cable, plugged into the UPS data port. The UPS charging sockets carry no data.
- A USB-C (male) to USB-A (female) OTG adapter, depending on your cable.
- A 5 V supply for the board.

## VBUS: 5 V on the native port
Most boards do not output 5 V on the native USB port. Without it the UPS is not detected.

- Boards with `USB-OTG` solder pads: unplug everything, bridge **only** those two pads, inspect.
- Otherwise: use a powered OTG Y adapter that really supplies the device in host mode. Check your schematic.

**After bridging, never connect the native port to a PC.** Use the UART/COM port for console and flashing.

## Power
Plug the board's supply, your router and your switch into **battery-backed** UPS sockets. Otherwise clients never receive the outage.

| Port | Use |
|---|---|
| UART / COM | Power, serial console, flashing |
| Native USB | UPS only |
