#!/bin/sh
# Run INSIDE the TasmoCompiler container, from a copy of this repository:
#   sh scripts/install_tasmocompiler.sh [tag]
set -e
TAG=${1:-v16.1.0}
SRC=$(cd "$(dirname "$0")/.." && pwd)
cd "${TASMOTA_DIR:-/tmp/Tasmota}"
git checkout -q -f "refs/tags/$TAG"
# ESP32-S3 without USB console: the native port is needed as USB host
cp boards/esp32s3ser-qio_qspi.json boards/esp32s3-qio_qspi.json
sed -i 's/tasmota32s3ser-safeboot/tasmota32s3-safeboot/' boards/esp32s3-qio_qspi.json
rm -f tasmota/include/xsns_122_ups_apc.h tasmota/tasmota_xsns_sensor/xsns_122_ups_apc.ino
cp "$SRC/tasmota/include/xsns_122_ups_apc.h" tasmota/include/
cp "$SRC/tasmota/tasmota_xsns_sensor/xsns_122_ups_apc.ino" tasmota/tasmota_xsns_sensor/
git add boards/esp32s3-qio_qspi.json tasmota/include/xsns_122_ups_apc.h tasmota/tasmota_xsns_sensor/xsns_122_ups_apc.ino
git -c user.name=ups -c user.email=ups@local commit -q --allow-empty -m "UPS APC driver"
git tag -f "$TAG" >/dev/null
# A local branch with the same name would be built instead of the tag
git branch -q -D "$TAG" 2>/dev/null || true
echo "OK: driver installed in $TAG. Reload TasmoCompiler and compile."
