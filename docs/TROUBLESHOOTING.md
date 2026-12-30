# Troubleshooting

| Symptom | Check |
|---|---|
| Always `STALE`, no model | 5 V on the native port, data cable, UPS data port, adapter |
| `UNSUPPORTED` | Run `UpsDump`, see [HID.md](HID.md) |
| Build error about `USE_USB_CDC_CONSOLE` | The S3 board with USB console is selected; rerun the install script |
| `'UpsData' does not name a type` | The code is in the `.ino`; it must be in `tasmota/include/*.h` |
| Old driver still built | `git branch --list v16.1.0` must print nothing in the container |
| `firmware.factory.bin` fails on `tasmota32s3ser-safeboot.bin` | The safeboot name was not replaced; rerun the install script |
| Client cannot connect | IP, port (`UpsNutServer`, `UpsNetServer`), firewall |

On Windows, verify the UPS and cable first: Device Manager should show hardware ID `VID_051D&PID_0002`.

Known risk: a USB control request that never completes can leave data `STALE` until the UPS is replugged or the board restarts.
