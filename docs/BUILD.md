# Build and flash

The native USB port is used as host, so the firmware **must be built without the USB console** (`USE_USB_CDC_CONSOLE`). The build stops with an error otherwise.

Tested: Tasmota v16.1.0 with [TasmoCompiler](https://github.com/benzino77/tasmocompiler).

## TasmoCompiler (Docker)
TasmoCompiler cannot upload extra source files and cleans untracked files, so the driver is committed inside its Tasmota clone.

```sh
docker run -d --name tasmocompiler -p 3000:3000 benzino77/tasmocompiler
# open http://localhost:3000 and wait for the version list
docker cp . tasmocompiler:/tmp/ups-driver      # from this repository's folder
docker exec tasmocompiler sh /tmp/ups-driver/scripts/install_tasmocompiler.sh v16.1.0
```

In the web UI: Wi-Fi settings, board **ESP32 S3**, default features, **Custom parameters** `#define USE_UPS_APC`, version **v16.1.0**, compile.

Run the script again after every driver update. It changes the S3 board definition and moves the tag **in this container only**.

## PlatformIO
Copy both files from `tasmota/` to the same paths in a Tasmota tree, add `#define USE_UPS_APC` to `user_config_override.h`, and add to `platformio_tasmota_cenv.ini` (this environment has not been tested):

```ini
[env:tasmota32s3-ups]
extends     = env:tasmota32_base
board       = esp32s3ser-qio_qspi
build_flags = ${env:tasmota32_base.build_flags} -DFIRMWARE_TASMOTA32 -DOTA_URL='""'
lib_ignore  = ${env:tasmota32_base.lib_ignore}
              Micro-RTSP
```

## Flash
- **First install:** flash `firmware.factory.bin` at `0x0` through the UART port (`esptool --chip esp32s3 --port PORT write-flash 0x0 FILE`), or
- **From a running Tasmota32-S3** (for example from the [web installer](https://tasmota.github.io/install/)): *Firmware Upgrade > Upgrade by file upload* with `firmware.bin`.

The image uses QIO flash and QSPI settings. It does not suit octal-flash modules (OPI flash), and PSRAM of R8 modules is not used.

Do not use the official OTA URL afterwards: it would remove the driver.
