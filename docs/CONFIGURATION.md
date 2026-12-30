# Configuration

## Console commands
Without a value, a command shows the current setting. Settings are stored in `/ups_apc.cfg` on the Tasmota file system.

| Command | Range | Default | Meaning |
|---|---|---|---|
| `UpsBatteryLevel` | 0-100 % | 10 | Low battery at or below this charge |
| `UpsMinutes` | 0-600 min | 5 | Low battery at or below this runtime |
| `UpsTimeout` | 0-36000 s | 0 (off) | Low battery after this long on battery |
| `UpsOnBatteryDelay` | 0-600 s | 6 | Do not immediately publish shorter outages |
| `UpsNetServer` | 0, 1, 1024-65535 | 3551 | apcupsd server: 0 off, 1/ON default port |
| `UpsNutServer` | 0, 1, 1024-65535 | 3493 | NUT server: 0 off, 1/ON default port |
| `UpsDump` | | | Log USB ID, model and report descriptor |

Notes:
- Thresholds apply only while on battery, except flags raised by the UPS itself.
- The UPS has its own limits and can raise `LB` first.
- Ports below 1024 (IANA system ports) and identical ports are refused. Conflicts with other Tasmota services are not checked.
- `UpsOnBatteryDelay` affects only the immediate publish. Periodic telemetry and both servers report the real state.

## Compile-time defaults
`UPS_BATTERYLEVEL`, `UPS_MINUTES`, `UPS_TIMEOUT`, `UPS_ONBATTERYDELAY`, `UPS_NETSERVER`, `UPS_NUTSERVER`. A stored setting takes precedence.
