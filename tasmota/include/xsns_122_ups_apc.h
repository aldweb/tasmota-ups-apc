/*
  xsns_122_ups_apc.ino - APC Back-UPS ES 850G2 / BE850G2 (USB HID) + read-only NUT server
  Target: ESP32-S3, built WITHOUT USB console (the OTG port is used as host).

  USB transport inspired by Driftah9/esp32-s3-nut-node (MIT, commit 820e339).
  HID report map from the usbhid-ups trace of an ES 850G2 (NUT issue 1304).
  SPDX-License-Identifier: GPL-3.0-only
*/

// Code kept in a .h: no automatic prototypes are generated for this file.
#pragma once

#define XSNS_122            122
#define UPS_STALE_MS        15000
#define UPS_POLL_MS         2000
#define UPS_NUT_PORT        3493
#define UPS_NUT_CLIENTS     4
#define UPS_NIS_PORT        3551   // apcupsd Network Information Server
#define UPS_NIS_CLIENTS     3
#define UPS_CFG_FILE        "/ups_apc.cfg"

// Same meaning as in apcupsd.conf; override in user_config_override.h
#ifndef UPS_BATTERYLEVEL
#define UPS_BATTERYLEVEL    10     // %  : low battery at or below
#endif
#ifndef UPS_MINUTES
#define UPS_MINUTES         5      // min: low battery at or below this runtime
#endif
#ifndef UPS_TIMEOUT
#define UPS_TIMEOUT         0      // s  : low battery after this long on battery, 0 = off
#endif
#ifndef UPS_NETSERVER
#define UPS_NETSERVER       UPS_NIS_PORT  // apcupsd server port, 0 = off
#endif
#ifndef UPS_NUTSERVER
#define UPS_NUTSERVER       UPS_NUT_PORT  // NUT server port, 0 = off
#endif
#ifndef UPS_ONBATTERYDELAY
#define UPS_ONBATTERYDELAY  6      // s  : shorter outages are not published immediately
#endif

#include "usb/usb_host.h"

struct UpsData {
  uint8_t charge, load;
  uint16_t flags;                      // PresentStatus (report 0x16)
  uint16_t runtime, volts;
  uint32_t t_batt, t_stat, t_volt, t_load;
  uint32_t t_onbatt;                   // start of outage, 0 = on AC     // 0 = never received
};

struct UpsConfig {
  uint32_t magic;
  uint16_t batterylevel, minutes, timeout, onbatterydelay, netserver, nutserver;
};
static UpsConfig ups_cfg = { 0x55505332, UPS_BATTERYLEVEL, UPS_MINUTES, UPS_TIMEOUT,
                             UPS_ONBATTERYDELAY, UPS_NETSERVER, UPS_NUTSERVER };

static UpsData ups_data;

// Which measurements this UPS publishes at the expected report ID and bit position
struct UpsLayout { uint16_t flag_mask; bool batt, volts, load; };
static UpsLayout ups_layout;
static uint16_t ups_vid, ups_pid, ups_rdesc_len, ups_rdesc_want;
static uint8_t ups_rdesc[2048], ups_rdesc_tries;
static char ups_model[48] = "APC UPS";
static portMUX_TYPE ups_mux = portMUX_INITIALIZER_UNLOCKED;

static usb_host_client_handle_t ups_client;
static usb_device_handle_t ups_dev;
static usb_transfer_t *ups_intr, *ups_ctrl;
static volatile bool ups_gone, ups_intr_busy, ups_ctrl_busy;
static volatile uint8_t ups_new_addr;
static uint8_t ups_ep;

static WiFiServer *ups_server;
static uint16_t ups_server_port;
static WiFiClient ups_clients[UPS_NUT_CLIENTS];
static char ups_line[UPS_NUT_CLIENTS][96];
static uint8_t ups_len[UPS_NUT_CLIENTS];
static char ups_last_status[32];

/* ---------- HID report descriptor ---------- */

struct UpsField { uint32_t usage; uint8_t type, rid; uint16_t bit, size; };   // type: 0 Input, 1 Feature

// Fields decoded by UpsDecode. The first 8 are PresentStatus bits.
static const UpsField kUpsFields[] = {
  { 0x850044, 0, 0x16, 0, 1 }, { 0x850045, 0, 0x16, 1, 1 }, { 0x8500D0, 0, 0x16, 2, 1 },
  { 0x850042, 0, 0x16, 4, 1 }, { 0x840069, 0, 0x16, 5, 1 }, { 0x850043, 0, 0x16, 6, 1 },
  { 0x85004B, 0, 0x16, 8, 1 }, { 0x840065, 0, 0x16, 9, 1 },
  { 0x850066, 0, 0x0C, 0, 8 }, { 0x850068, 0, 0x0C, 8, 16 },
  { 0x840030, 1, 0x31, 0, 16 }, { 0x840035, 1, 0x50, 0, 8 } };

// Returns a bit mask of the kUpsFields entries found in the descriptor
static uint32_t UpsParseDescriptor(const uint8_t *d, size_t len) {
  static uint16_t offset[2][256];
  memset(offset, 0, sizeof(offset));
  uint32_t found = 0, usages[16], umin = 0;
  uint16_t page = 0, size = 0, count = 0;
  uint8_t rid = 0, nu = 0;
  bool range = false;
  for (size_t i = 0; i < len;) {
    uint8_t b = d[i++];
    if (0xFE == b) { if (i < len) i += d[i] + 2; continue; }     // long item
    uint8_t n = (3 == (b & 3)) ? 4 : (b & 3);
    if (i + n > len) break;
    uint32_t v = 0;
    for (uint8_t k = 0; k < n; k++) v |= (uint32_t)d[i + k] << (8 * k);
    i += n;
    switch (b & 0xFC) {
      case 0x04: page = v; break;
      case 0x74: size = v; break;
      case 0x84: rid = v; break;
      case 0x94: count = v; break;
      case 0x08: if (nu < 16) usages[nu++] = (4 == n) ? v : ((uint32_t)page << 16) | v; break;
      case 0x18: umin = (4 == n) ? v : ((uint32_t)page << 16) | v; range = true; break;
      case 0x80:                      // Input
      case 0xB0: {                    // Feature
        uint8_t type = ((b & 0xFC) == 0x80) ? 0 : 1;
        for (uint16_t c = 0; c < count && c < 256; c++) {
          uint32_t usage = nu ? usages[c < nu ? c : nu - 1] : range ? umin + c : 0;
          for (uint8_t f = 0; f < sizeof(kUpsFields) / sizeof(kUpsFields[0]); f++) {
            const UpsField &x = kUpsFields[f];
            if (!(v & 1) && x.usage == usage && x.type == type && x.rid == rid &&
                x.bit == offset[type][rid] && x.size == size) found |= 1UL << f;
          }
          offset[type][rid] += size;
        }
      }                               // fall through: a main item clears local items
      case 0x90: case 0xA0: case 0xC0: nu = 0; range = false; break;
    }
  }
  return found;
}

static void UpsSetLayout(uint32_t found) {
  static const uint16_t bits[8] = { 0x001, 0x002, 0x004, 0x010, 0x020, 0x040, 0x100, 0x200 };
  UpsLayout l = {};
  for (int i = 0; i < 8; i++) if (found & (1UL << i)) l.flag_mask |= bits[i];
  if ((l.flag_mask & 0x006) != 0x006) l.flag_mask = 0;   // AC present + discharging required
  l.batt = (found & 0x300) == 0x300;
  l.volts = found & 0x400;
  l.load = found & 0x800;
  if (0x0002 == ups_pid) l = { 0x377, true, true, true };    // validated on real hardware
  ups_layout = l;
}

static bool UpsUnsupported(void) {
  return ups_pid && ups_rdesc_len && !(ups_layout.flag_mask && ups_layout.batt);
}

// Product string "Back-UPS ES 850G2 FW:938.a2 ..." -> model name, safe for JSON and NUT
static void UpsSetModel(const uint16_t *w, size_t chars) {
  char m[sizeof(ups_model)];
  size_t n = 0;
  for (size_t i = 0; i < chars && n < sizeof(m) - 1; i++) {
    char c = (w[i] >= 32 && w[i] < 127 && w[i] != '"' && w[i] != '\\') ? w[i] : ' ';
    m[n++] = c;
  }
  m[n] = 0;
  char *fw = strstr(m, " FW");
  if (fw) *fw = 0;
  if (m[0]) strlcpy(ups_model, m, sizeof(ups_model));
}

/* ---------- Decoding ---------- */

static void UpsDecode(const uint8_t *d, size_t len) {
  if (len < 2) return;
  uint32_t now = millis() | 1;
  portENTER_CRITICAL(&ups_mux);
  if (0x0C == d[0] && len >= 4 && d[1] <= 100 && ups_layout.batt) {          // charge + runtime
    ups_data.charge = d[1];
    ups_data.runtime = d[2] | (d[3] << 8);
    ups_data.t_batt = now;
  } else if (0x16 == d[0] && len >= 3 && ups_layout.flag_mask) {                  // PresentStatus
    ups_data.flags = (d[1] | (d[2] << 8)) & ups_layout.flag_mask;
    ups_data.t_stat = now;
    if (ups_data.flags & 0x004) ups_data.t_onbatt = 0;
    else if (!ups_data.t_onbatt) ups_data.t_onbatt = now;
  } else if (0x31 == d[0] && len >= 3 && ups_layout.volts) {                  // input voltage (V)
    ups_data.volts = d[1] | (d[2] << 8);
    ups_data.t_volt = now;
  } else if (0x50 == d[0] && ups_layout.load) {                              // output load (%)
    ups_data.load = d[1];
    ups_data.t_load = now;
  }
  portEXIT_CRITICAL(&ups_mux);
}

static UpsData UpsSnapshot(void) {
  portENTER_CRITICAL(&ups_mux);
  UpsData s = ups_data;
  portEXIT_CRITICAL(&ups_mux);
  return s;
}

static bool UpsFresh(uint32_t t) { return t && ((millis() | 1) - t) < UPS_STALE_MS; }

// false = stale data: NEVER assume "OL" without a status report
static bool UpsStatus(const UpsData &s, char *out, size_t size) {
  if (!UpsFresh(s.t_stat) || !UpsFresh(s.t_batt)) return false;
  uint16_t f = s.flags;    // b0 CHRG, b1 DISCHRG, b2 AC present, b4-6 low battery, b8 RB, b9 overload
  bool ob = !(f & 0x004);
  bool lb = (f & 0x070) || (ob && (s.charge <= ups_cfg.batterylevel ||
             (s.runtime && s.runtime <= ups_cfg.minutes * 60) ||
             (ups_cfg.timeout && s.t_onbatt && ((millis() | 1) - s.t_onbatt) >= ups_cfg.timeout * 1000UL)));
  snprintf(out, size, "%s%s%s%s%s%s", ob ? "OB" : "OL",
           (f & 0x002) ? " DISCHRG" : "", (f & 0x001) ? " CHRG" : "", lb ? " LB" : "",
           (f & 0x100) ? " RB" : "", (f & 0x200) ? " OVER" : "");
  return true;
}

/* ---------- USB ---------- */

static void UpsIntrCb(usb_transfer_t *t) {
  if (USB_TRANSFER_STATUS_COMPLETED == t->status) UpsDecode(t->data_buffer, t->actual_num_bytes);
  if (ups_gone || USB_TRANSFER_STATUS_COMPLETED != t->status || usb_host_transfer_submit(t) != ESP_OK) {
    ups_intr_busy = false;
  }
}

static void UpsCtrlCb(usb_transfer_t *t) {
  if (USB_TRANSFER_STATUS_COMPLETED == t->status && t->actual_num_bytes > sizeof(usb_setup_packet_t)) {
    UpsDecode(t->data_buffer + sizeof(usb_setup_packet_t), t->actual_num_bytes - sizeof(usb_setup_packet_t));
  }
  ups_ctrl_busy = false;
}

static void UpsRdescCb(usb_transfer_t *t) {
  const size_t head = sizeof(usb_setup_packet_t);
  if (USB_TRANSFER_STATUS_COMPLETED == t->status && t->actual_num_bytes > (int)head) {
    size_t n = t->actual_num_bytes - head;
    if (n > ups_rdesc_want) n = ups_rdesc_want;
    memcpy(ups_rdesc, t->data_buffer + head, n);
    UpsSetLayout(UpsParseDescriptor(ups_rdesc, n));
    ups_rdesc_len = n;
  }
  ups_ctrl_busy = false;
}

// Standard GET_DESCRIPTOR (read only) for the HID report descriptor
static void UpsGetReportDescriptor(void) {
  usb_setup_packet_t *p = (usb_setup_packet_t*)ups_ctrl->data_buffer;
  p->bmRequestType = 0x81;
  p->bRequest = 0x06;
  p->wValue = 0x2200;
  p->wIndex = 0;
  p->wLength = ups_rdesc_want;
  ups_ctrl->num_bytes = sizeof(usb_setup_packet_t) + ((ups_rdesc_want + 63) & ~63);
  ups_ctrl->device_handle = ups_dev;
  ups_ctrl->bEndpointAddress = 0;
  ups_ctrl->callback = UpsRdescCb;
  ups_rdesc_tries++;
  ups_ctrl_busy = true;
  if (usb_host_transfer_submit_control(ups_client, ups_ctrl) != ESP_OK) ups_ctrl_busy = false;
}

// GET_REPORT (read only). type: 1 = Input, 3 = Feature
static void UpsGetReport(uint8_t type, uint8_t rid) {
  usb_setup_packet_t *p = (usb_setup_packet_t*)ups_ctrl->data_buffer;
  p->bmRequestType = 0xA1;
  p->bRequest = 0x01;
  p->wValue = (type << 8) | rid;
  p->wIndex = 0;
  p->wLength = 64;
  ups_ctrl->num_bytes = sizeof(usb_setup_packet_t) + 64;
  ups_ctrl->device_handle = ups_dev;
  ups_ctrl->bEndpointAddress = 0;
  ups_ctrl->callback = UpsCtrlCb;
  ups_ctrl_busy = true;
  if (usb_host_transfer_submit_control(ups_client, ups_ctrl) != ESP_OK) ups_ctrl_busy = false;
}

static void UpsClose(void) {
  if (ups_dev) {
    usb_host_interface_release(ups_client, ups_dev, 0);
    usb_host_device_close(ups_client, ups_dev);
    ups_dev = nullptr;
  }
  if (ups_intr) { usb_host_transfer_free(ups_intr); ups_intr = nullptr; }
  if (ups_ctrl) { usb_host_transfer_free(ups_ctrl); ups_ctrl = nullptr; }
  portENTER_CRITICAL(&ups_mux);
  ups_data = {};
  ups_layout = {};
  ups_vid = ups_pid = ups_rdesc_len = ups_rdesc_want = 0;
  ups_rdesc_tries = 0;
  strlcpy(ups_model, "APC UPS", sizeof(ups_model));
  portEXIT_CRITICAL(&ups_mux);
  ups_gone = false;
}

static void UpsOpen(uint8_t addr) {
  const usb_device_desc_t *dd;
  const usb_config_desc_t *cfg;
  if (usb_host_device_open(ups_client, addr, &ups_dev) != ESP_OK) { ups_dev = nullptr; return; }
  if (usb_host_get_device_descriptor(ups_dev, &dd) != ESP_OK ||
      dd->idVendor != 0x051D ||                    // any APC product ID
      usb_host_get_active_config_descriptor(ups_dev, &cfg) != ESP_OK ||
      usb_host_interface_claim(ups_client, ups_dev, 0, 0) != ESP_OK) {
    usb_host_device_close(ups_client, ups_dev);
    ups_dev = nullptr;
    return;
  }
  ups_vid = dd->idVendor;
  ups_pid = dd->idProduct;
  if (0x0002 == ups_pid) UpsSetLayout(0);
  usb_device_info_t info;
  if (usb_host_device_info(ups_dev, &info) == ESP_OK && info.str_desc_product) {
    UpsSetModel((const uint16_t*)((const uint8_t*)info.str_desc_product + 2),
                (info.str_desc_product->bLength - 2) / 2);
  }
  // The HID descriptor (type 0x21) gives the report descriptor length
  const uint8_t *raw = (const uint8_t*)cfg;
  for (size_t i = 0; i + 2 <= cfg->wTotalLength && raw[i]; i += raw[i]) {
    if (0x21 == raw[i + 1] && raw[i] >= 9 && i + 9 <= cfg->wTotalLength) {
      uint16_t n = raw[i + 7] | (raw[i + 8] << 8);
      if (n <= sizeof(ups_rdesc)) ups_rdesc_want = n;
      break;
    }
  }
  uint16_t mps = 0;
  ups_ep = 0;
  int offset = 0;
  const usb_intf_desc_t *intf = usb_parse_interface_descriptor(cfg, 0, 0, &offset);
  for (int i = 0; intf && i < intf->bNumEndpoints; i++) {
    int ep_offset = offset;
    const usb_ep_desc_t *ep = usb_parse_endpoint_descriptor_by_index(intf, i, cfg->wTotalLength, &ep_offset);
    if (ep && (ep->bEndpointAddress & 0x80) && (ep->bmAttributes & 0x03) == 0x03) {
      ups_ep = ep->bEndpointAddress;
      mps = ep->wMaxPacketSize;
    }
  }
  if (!ups_ep || usb_host_transfer_alloc(mps, 0, &ups_intr) != ESP_OK ||
      usb_host_transfer_alloc(sizeof(usb_setup_packet_t) + sizeof(ups_rdesc), 0, &ups_ctrl) != ESP_OK) {
    UpsClose();
    return;
  }
  ups_intr->device_handle = ups_dev;
  ups_intr->bEndpointAddress = ups_ep;
  ups_intr->callback = UpsIntrCb;
  ups_intr->num_bytes = mps;
  ups_intr_busy = (usb_host_transfer_submit(ups_intr) == ESP_OK);
}

static void UpsEvent(const usb_host_client_event_msg_t *msg, void *arg) {
  if (USB_HOST_CLIENT_EVENT_NEW_DEV == msg->event) ups_new_addr = msg->new_dev.address;
  if (USB_HOST_CLIENT_EVENT_DEV_GONE == msg->event && msg->dev_gone.dev_hdl == ups_dev) ups_gone = true;
}

static void UpsLibTask(void *arg) {
  for (;;) {
    uint32_t flags;
    usb_host_lib_handle_events(portMAX_DELAY, &flags);
    if (flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) usb_host_device_free_all();
  }
}

static void UpsClientTask(void *arg) {
  uint32_t last = 0;
  uint8_t step = 0;
  for (;;) {
    usb_host_client_handle_events(ups_client, pdMS_TO_TICKS(100));
    if (ups_gone) {
      if (!ups_intr_busy && !ups_ctrl_busy) UpsClose();   // wait for callbacks
      continue;
    }
    if (ups_new_addr && !ups_dev) {
      uint8_t addr = ups_new_addr;
      ups_new_addr = 0;
      UpsOpen(addr);
    }
    if (ups_dev && !ups_ctrl_busy && millis() - last >= UPS_POLL_MS / 4) {
      last = millis();
      if (ups_rdesc_want && !ups_rdesc_len && ups_rdesc_tries < 3) {
        UpsGetReportDescriptor();
        continue;
      }
      switch (step++ % 4) {
        case 0: UpsGetReport(1, 0x16); break;
        case 1: UpsGetReport(1, 0x0C); break;
        case 2: UpsGetReport(3, 0x31); break;
        case 3: UpsGetReport(3, 0x50); break;
      }
    }
  }
}

static void UpsInit(void) {
  usb_host_config_t host = {};
  host.intr_flags = ESP_INTR_FLAG_LEVEL1;
  if (usb_host_install(&host) != ESP_OK) {
    AddLog(LOG_LEVEL_ERROR, PSTR("UPS: USB host unavailable"));
    return;
  }
  usb_host_client_config_t cli = {};
  cli.max_num_event_msg = 8;
  cli.async.client_event_callback = UpsEvent;
  if (usb_host_client_register(&cli, &ups_client) != ESP_OK) return;
  xTaskCreate(UpsLibTask, "ups_lib", 4096, nullptr, 5, nullptr);
  xTaskCreate(UpsClientTask, "ups_usb", 4096, nullptr, 5, nullptr);
}

/* ---------- NUT server ---------- */

static const char *const kUpsVars[] = { "ups.status", "battery.charge", "battery.runtime",
                                        "input.voltage", "ups.load", "battery.charge.low",
                                        "battery.runtime.low", "device.mfr", "device.model" };

static bool UpsVar(const UpsData &s, const char *name, char *out, size_t size) {
  if (!strcmp(name, "ups.status"))      return UpsStatus(s, out, size);
  if (!strcmp(name, "battery.charge"))  { snprintf(out, size, "%u", s.charge); return UpsFresh(s.t_batt); }
  if (!strcmp(name, "battery.runtime")) { snprintf(out, size, "%u", s.runtime); return UpsFresh(s.t_batt) && s.runtime; }
  if (!strcmp(name, "input.voltage"))   { snprintf(out, size, "%u", s.volts); return UpsFresh(s.t_volt) && s.volts; }
  if (!strcmp(name, "ups.load"))        { snprintf(out, size, "%u", s.load); return UpsFresh(s.t_load); }
  if (!strcmp(name, "battery.charge.low"))  { snprintf(out, size, "%u", ups_cfg.batterylevel); return true; }
  if (!strcmp(name, "battery.runtime.low")) { snprintf(out, size, "%u", ups_cfg.minutes * 60); return true; }
  if (!strcmp(name, "device.mfr"))      { strlcpy(out, "APC", size); return true; }
  if (!strcmp(name, "device.model"))    { strlcpy(out, ups_model, size); return true; }
  return false;
}

static void UpsNutCommand(WiFiClient &c, const char *cmd) {
  UpsData s = UpsSnapshot();
  char status[32], val[32];
  bool fresh = UpsStatus(s, status, sizeof(status));
  if (!strcmp(cmd, "LIST UPS")) {
    c.print("BEGIN LIST UPS\nUPS ups \"APC Back-UPS\"\nEND LIST UPS\n");
  } else if (!strcmp(cmd, "LIST VAR ups")) {
    if (!fresh) { c.print("ERR DATA-STALE\n"); return; }
    c.print("BEGIN LIST VAR ups\n");
    for (const char *name : kUpsVars) {
      if (UpsVar(s, name, val, sizeof(val))) c.printf("VAR ups %s \"%s\"\n", name, val);
    }
    c.print("END LIST VAR ups\n");
  } else if (!strncmp(cmd, "GET VAR ups ", 12)) {
    if (!fresh) c.print("ERR DATA-STALE\n");
    else if (UpsVar(s, cmd + 12, val, sizeof(val))) c.printf("VAR ups %s \"%s\"\n", cmd + 12, val);
    else c.print("ERR VAR-NOT-SUPPORTED\n");
  } else if (!strncmp(cmd, "USERNAME ", 9) || !strncmp(cmd, "PASSWORD ", 9) || !strcmp(cmd, "LOGIN ups")) {
    c.print("OK\n");                       // no authentication: trusted LAN only
  } else if (!strcmp(cmd, "LOGOUT")) {
    c.print("OK Goodbye\n");
    c.stop();
  } else {
    c.print("ERR UNKNOWN-COMMAND\n");
  }
}

static void UpsNutLoop(void) {
  if (TasmotaGlobal.global_state.network_down) return;
  if (ups_server && ups_server_port != ups_cfg.nutserver) {     // port changed or server disabled
    {
      for (int i = 0; i < UPS_NUT_CLIENTS; i++) ups_clients[i].stop();
      ups_server->end();
      delete ups_server;
      ups_server = nullptr;
    }
  }
  if (!ups_cfg.nutserver) return;
  if (!ups_server) {
    ups_server_port = ups_cfg.nutserver;
    ups_server = new WiFiServer(ups_server_port);
    ups_server->begin();
  }
  WiFiClient incoming = ups_server->accept();
  if (incoming) {
    int i = 0;
    while (i < UPS_NUT_CLIENTS && ups_clients[i].connected()) i++;
    if (i < UPS_NUT_CLIENTS) { ups_clients[i] = incoming; ups_len[i] = 0; }
    else incoming.stop();
  }
  for (int i = 0; i < UPS_NUT_CLIENTS; i++) {
    WiFiClient &c = ups_clients[i];
    for (int n = 0; n < 96 && c.connected() && c.available(); n++) {
      char ch = c.read();
      if ('\r' == ch) continue;
      if ('\n' == ch) {
        ups_line[i][ups_len[i]] = 0;
        ups_len[i] = 0;
        UpsNutCommand(c, ups_line[i]);
      } else if (ups_len[i] < sizeof(ups_line[i]) - 1) {
        ups_line[i][ups_len[i]++] = ch;
      } else {
        c.stop();                          // line too long
      }
    }
  }
}

/* ---------- apcupsd server (NIS) ---------- */

static WiFiServer *ups_nis;
static uint16_t ups_nis_port;
static WiFiClient ups_nis_clients[UPS_NIS_CLIENTS];
static uint32_t ups_nis_since[UPS_NIS_CLIENTS];

// A record is a 2-byte big-endian length followed by the data; length 0 ends a reply
static void UpsNisRecord(WiFiClient &c, const char *data, size_t len) {
  uint8_t head[2] = { (uint8_t)(len >> 8), (uint8_t)len };
  c.write(head, 2);
  if (len) c.write((const uint8_t*)data, len);
}

static void UpsNisLine(WiFiClient &c, const char *key, const char *fmt, ...) {
  char line[96];
  int n = snprintf(line, sizeof(line), "%-9s: ", key);
  va_list args;
  va_start(args, fmt);
  n += vsnprintf(line + n, sizeof(line) - n - 1, fmt, args);
  va_end(args);
  if (n > (int)sizeof(line) - 2) n = sizeof(line) - 2;
  line[n++] = '\n';
  UpsNisRecord(c, line, n);
}

static void UpsNisStatus(WiFiClient &c) {
  UpsData s = UpsSnapshot();
  char status[32];
  // Stale: send nothing and close, the apcupsd client then reports a communication loss
  if (!UpsStatus(s, status, sizeof(status))) return;
  bool ob = !strncmp(status, "OB", 2);
  bool lb = strstr(status, "LB");
  uint32_t flag = 0x05000000 | (ob ? 0x10 : 0x08) | (lb ? 0x40 : 0) |
                  ((s.flags & 0x100) ? 0x80 : 0) | ((s.flags & 0x200) ? 0x20 : 0);
  String now = GetDateAndTime(DT_LOCAL);
  UpsNisLine(c, "APC", "001,020,0500");
  UpsNisLine(c, "DATE", "%s", now.c_str());
  UpsNisLine(c, "HOSTNAME", "%s", TasmotaGlobal.hostname);
  UpsNisLine(c, "VERSION", "3.14.14 (Tasmota)");
  UpsNisLine(c, "UPSNAME", "ups");
  UpsNisLine(c, "CABLE", "USB Cable");
  UpsNisLine(c, "DRIVER", "USB UPS Driver");
  UpsNisLine(c, "UPSMODE", "Stand Alone");
  UpsNisLine(c, "MODEL", "%s", ups_model);
  UpsNisLine(c, "STATUS", "%s%s%s%s ", ob ? "ONBATT" : "ONLINE", lb ? " LOWBATT" : "",
             (flag & 0x80) ? " REPLACEBATT" : "", (flag & 0x20) ? " OVERLOAD" : "");
  if (UpsFresh(s.t_volt) && s.volts) UpsNisLine(c, "LINEV", "%u.0 Volts", s.volts);
  if (UpsFresh(s.t_load)) UpsNisLine(c, "LOADPCT", "%u.0 Percent", s.load);
  UpsNisLine(c, "BCHARGE", "%u.0 Percent", s.charge);
  UpsNisLine(c, "TIMELEFT", "%u.%u Minutes", s.runtime / 60, (s.runtime % 60) / 6);
  UpsNisLine(c, "MBATTCHG", "%u Percent", ups_cfg.batterylevel);
  UpsNisLine(c, "MINTIMEL", "%u Minutes", ups_cfg.minutes);
  UpsNisLine(c, "MAXTIME", "%u Seconds", ups_cfg.timeout);
  UpsNisLine(c, "TONBATT", "%u Seconds",
             (unsigned)(s.t_onbatt ? ((millis() | 1) - s.t_onbatt) / 1000 : 0));
  UpsNisLine(c, "STATFLAG", "0x%08X", (unsigned)flag);
  UpsNisLine(c, "END APC", "%s", now.c_str());
  UpsNisRecord(c, nullptr, 0);
}

static void UpsNisLoop(void) {
  if (TasmotaGlobal.global_state.network_down) return;
  if (ups_nis && ups_nis_port != ups_cfg.netserver) {     // port changed or server disabled
    {
      for (int i = 0; i < UPS_NIS_CLIENTS; i++) ups_nis_clients[i].stop();
      ups_nis->end();
      delete ups_nis;
      ups_nis = nullptr;
    }
  }
  if (!ups_cfg.netserver) return;
  if (!ups_nis) {
    ups_nis_port = ups_cfg.netserver;
    ups_nis = new WiFiServer(ups_nis_port);
    ups_nis->begin();
  }
  WiFiClient incoming = ups_nis->accept();
  if (incoming) {
    int i = 0;
    while (i < UPS_NIS_CLIENTS && ups_nis_clients[i].connected()) i++;
    if (i < UPS_NIS_CLIENTS) { ups_nis_clients[i] = incoming; ups_nis_since[i] = millis(); }
    else incoming.stop();
  }
  for (int i = 0; i < UPS_NIS_CLIENTS; i++) {
    WiFiClient &c = ups_nis_clients[i];
    if (!c.connected()) continue;
    int avail = c.available();
    if (avail >= 8 || (avail >= 2 && millis() - ups_nis_since[i] > 200)) {
      uint8_t req[10] = { 0 };
      c.read(req, avail > 8 ? 8 : avail);
      if (!req[0] && 6 == req[1] && !memcmp(req + 2, "status", 6)) UpsNisStatus(c);
      else UpsNisRecord(c, nullptr, 0);       // "events" and others: empty reply
      c.stop();
    } else if (millis() - ups_nis_since[i] > 5000) {
      c.stop();
    }
  }
}

/* ---------- Console commands ---------- */

static void UpsLoadConfig(void) {
#ifdef USE_UFILESYS
  UpsConfig stored;
  if (TfsLoadFile(UPS_CFG_FILE, (uint8_t*)&stored, sizeof(stored))) {
    if (0x55505331 == stored.magic) {      // previous format: servers were 0/1
      if (1 == stored.netserver) stored.netserver = UPS_NIS_PORT;
      if (1 == stored.nutserver) stored.nutserver = UPS_NUT_PORT;
      stored.magic = ups_cfg.magic;
    }
    if (stored.netserver && stored.netserver < 1024) stored.netserver = UPS_NIS_PORT;
    if (stored.nutserver && stored.nutserver < 1024) stored.nutserver = UPS_NUT_PORT;
    if (stored.magic == ups_cfg.magic) ups_cfg = stored;
  }
#endif
}

static void UpsSetting(uint16_t &value, int32_t max) {
  if (XdrvMailbox.data_len && XdrvMailbox.payload >= 0 && XdrvMailbox.payload <= max) {
    value = XdrvMailbox.payload;
#ifdef USE_UFILESYS
    if (!TfsSaveFile(UPS_CFG_FILE, (const uint8_t*)&ups_cfg, sizeof(ups_cfg))) {
      AddLog(LOG_LEVEL_ERROR, PSTR("UPS: settings not saved"));
    }
#endif
  }
  ResponseCmndNumber(value);
}

// 0 = off, 1 or ON = default port, otherwise a port from 1024 to 65535
static void UpsServerSetting(uint16_t &value, uint16_t other, uint16_t default_port) {
  if (XdrvMailbox.data_len) {
    int32_t port = (1 == XdrvMailbox.payload) ? default_port : XdrvMailbox.payload;
    if (port && (port < 1024 || port > 65535 || port == other)) {
      ResponseCmndError();                 // below 1024, out of range or used by the other server
      return;
    }
    XdrvMailbox.payload = port;
  }
  UpsSetting(value, 65535);
}

static void CmndUpsBatteryLevel(void)   { UpsSetting(ups_cfg.batterylevel, 100); }
static void CmndUpsMinutes(void)        { UpsSetting(ups_cfg.minutes, 600); }
static void CmndUpsTimeout(void)        { UpsSetting(ups_cfg.timeout, 36000); }
static void CmndUpsOnBatteryDelay(void) { UpsSetting(ups_cfg.onbatterydelay, 600); }
static void CmndUpsNetServer(void)      { UpsServerSetting(ups_cfg.netserver, ups_cfg.nutserver, UPS_NIS_PORT); }
static void CmndUpsNutServer(void)      { UpsServerSetting(ups_cfg.nutserver, ups_cfg.netserver, UPS_NUT_PORT); }

// Everything needed to add support for a model (no serial number)
static void CmndUpsDump(void) {
  AddLog(LOG_LEVEL_INFO, PSTR("UPS: %04X:%04X '%s' descriptor %u/%u bytes, flags %03X batt %u volts %u load %u"),
         ups_vid, ups_pid, ups_model, ups_rdesc_len, ups_rdesc_want,
         ups_layout.flag_mask, ups_layout.batt, ups_layout.volts, ups_layout.load);
  for (uint16_t i = 0; i < ups_rdesc_len; i += 32) {
    char hex[65];
    uint16_t n = ups_rdesc_len - i < 32 ? ups_rdesc_len - i : 32;
    for (uint16_t k = 0; k < n; k++) snprintf(hex + 2 * k, 3, "%02X", ups_rdesc[i + k]);
    AddLog(LOG_LEVEL_INFO, PSTR("UPS: %04u %s"), i, hex);
  }
  ResponseCmndDone();
}

static const char kUpsCommands[] PROGMEM = "Ups|"
  "BatteryLevel|Minutes|Timeout|OnBatteryDelay|NetServer|NutServer|Dump";

static void (* const UpsCommand[])(void) PROGMEM = {
  &CmndUpsBatteryLevel, &CmndUpsMinutes, &CmndUpsTimeout,
  &CmndUpsOnBatteryDelay, &CmndUpsNetServer, &CmndUpsNutServer, &CmndUpsDump };

/* ---------- Tasmota ---------- */

static void UpsShow(bool json) {
  UpsData s = UpsSnapshot();
  char status[32];
  bool ok = UpsStatus(s, status, sizeof(status));
  if (!ok) strlcpy(status, UpsUnsupported() ? "UNSUPPORTED" : "STALE", sizeof(status));
  if (json) {
    ResponseAppend_P(PSTR(",\"UPS\":{\"Status\":\"%s\""), status);
    if (ups_pid) ResponseAppend_P(PSTR(",\"Model\":\"%s\",\"ID\":\"%04X:%04X\""), ups_model, ups_vid, ups_pid);
    if (ok) ResponseAppend_P(PSTR(",\"Charge\":%u,\"Runtime\":%u"), s.charge, s.runtime);
    if (UpsFresh(s.t_volt) && s.volts) ResponseAppend_P(PSTR(",\"Voltage\":%u"), s.volts);
    if (UpsFresh(s.t_load)) ResponseAppend_P(PSTR(",\"Load\":%u"), s.load);
    ResponseJsonEnd();
#ifdef USE_WEBSERVER
  } else {
    if (ups_pid) WSContentSend_PD(PSTR("{s}UPS model{m}%s{e}"), ups_model);
    WSContentSend_PD(PSTR("{s}UPS status{m}%s{e}"), status);
    if (ok) {                              // minutes, then seconds when running low
      bool low = s.runtime <= ups_cfg.minutes * 60;
      WSContentSend_PD(PSTR("{s}UPS battery{m}%u %%{e}{s}UPS runtime{m}%u %s{e}"),
                       s.charge, low ? s.runtime : s.runtime / 60, low ? "s" : "min");
    }
    if (UpsFresh(s.t_volt) && s.volts) WSContentSend_PD(PSTR("{s}UPS voltage{m}%u V{e}"), s.volts);
    if (UpsFresh(s.t_load)) WSContentSend_PD(PSTR("{s}UPS load{m}%u %%{e}"), s.load);
#endif
  }
}

static void UpsEverySecond(void) {         // publish a status change immediately
  char status[32];
  if (!UpsStatus(UpsSnapshot(), status, sizeof(status))) strlcpy(status, "STALE", sizeof(status));
  UpsData d = UpsSnapshot();
  if (!strncmp(status, "OB", 2) && !strstr(status, "LB") && d.t_onbatt &&
      ((millis() | 1) - d.t_onbatt) < ups_cfg.onbatterydelay * 1000UL) return;
  if (strcmp(status, ups_last_status)) {
    strlcpy(ups_last_status, status, sizeof(ups_last_status));
    MqttPublishSensor();
  }
}

