# Integration
Examples use `192.0.2.10` as the ESP32 address. Reserve a fixed address in your router.

## Status values
| Code | Meaning |
|---|---|
| `OL` | On line (mains present) |
| `OB` | On battery |
| `DISCHRG` / `CHRG` | Discharging / charging |
| `LB` | Low battery |
| `RB` | Replace battery |
| `OVER` | Overload |
| `STALE` | No recent data from the UPS (driver state) |
| `UNSUPPORTED` | Report layout does not match (driver state) |

## MQTT and rules
```json
{"UPS":{"Status":"OL","Model":"Back-UPS ES 850G2","ID":"051D:0002",
        "Charge":100,"Runtime":3988,"Voltage":234,"Load":9}}
```
`Runtime` is in seconds, `Charge` and `Load` in percent, `Voltage` in volts. Fields without valid data are omitted.

```
Rule1 ON UPS#Status$<OB DO Publish ups/alert on-battery ENDON
Rule1 1
```

## NUT (Home Assistant, upsc, upsmon)
UPS name `ups`. Home Assistant: add *Network UPS Tools*, host and port, no credentials.

```sh
upsc ups@192.0.2.10
```

For `upsmon` (any user name and password are accepted):
```
MONITOR ups@192.0.2.10 1 monuser secret secondary
```

Implemented: `LIST UPS`, `LIST VAR`, `GET VAR`, `USERNAME`, `PASSWORD`, `LOGIN`, `LOGOUT`. Other commands, including `VER`, return an error. Stale data returns `ERR DATA-STALE`.

Variables: `ups.status`, `ups.load`, `battery.charge`, `battery.charge.low`, `battery.runtime`, `battery.runtime.low`, `input.voltage`, `device.mfr`, `device.model`.

## apcupsd (network client)
In `apcupsd.conf`, then restart the service:
```
UPSCABLE ether
UPSTYPE net
DEVICE 192.0.2.10:3551
```
Check with `apcaccess status`. The client also applies its own thresholds. It may shut down if it loses the link during an outage. With stale data the server closes without a reply, which the client treats as a communication loss. The `events` command returns an empty list.
