/*
  xsns_122_ups_apc.ino - APC Back-UPS ES 850G2 / BE850G2 (USB HID) + read-only NUT and apcupsd servers
  Target: ESP32-S3, built WITHOUT USB console (the OTG port is used as host).

  USB transport inspired by Driftah9/esp32-s3-nut-node (MIT, commit 820e339).
  HID report map from the usbhid-ups trace of an ES 850G2 (NUT issue 1304).
  SPDX-License-Identifier: GPL-3.0-only
*/

#if defined(USE_UPS_APC) && defined(CONFIG_IDF_TARGET_ESP32S3)
#ifdef USE_USB_CDC_CONSOLE
#error "USE_UPS_APC : use a build without USE_USB_CDC_CONSOLE"
#endif

#include "include/xsns_122_ups_apc.h"

bool Xsns122(uint32_t function) {
  switch (function) {
    case FUNC_INIT:         UpsLoadConfig(); UpsInit(); break;
    case FUNC_LOOP:         UpsNutLoop(); UpsNisLoop(); break;
    case FUNC_COMMAND:      return DecodeCommand(kUpsCommands, UpsCommand);
    case FUNC_EVERY_SECOND: UpsEverySecond(); break;
    case FUNC_JSON_APPEND:  UpsShow(true); break;
#ifdef USE_WEBSERVER
    case FUNC_WEB_SENSOR:   UpsShow(false); break;
#endif
  }
  return false;
}

#endif  // USE_UPS_APC
