// Throws away Wi-Fi messages meant for every device that this TV has no use for, such as
// device discovery. The driver holds a 2.3 KB buffer for each until the network code reads it,
// so a burst could take all free memory. The linker sends the driver's hook-up here (--wrap in
// platformio.ini). Runs in the Wi-Fi task, so it must stay quick.
//
// So IPv6 and .local names can't work here; nothing uses them. A router that changes its
// hardware address without dropping Wi-Fi may also go unnoticed for a few minutes.
#include <Arduino.h>
#include <esp_netif.h>
#include <esp_private/wifi.h>
#ifdef MINI_TV_WIFI_COUNT
#include "wifi_count.h"
#endif

namespace {
wifi_rxcb_t deliver = nullptr;

// Keeps everything sent to this TV, address lookups for it, and DHCP answers.
bool wanted(const uint8_t* d, uint16_t length) {
  if (!d || length < 14) return true;
  const uint16_t type = d[12] << 8 | d[13];
  // Some routers send group messages to each device by name, so check the IP address too.
  if (type == 0x0800 && length >= 34 && (d[30] & 0xf0) == 0xe0) return false;
  if (!(d[0] & 1)) return true;
  if (d[0] != 0xff) return false;  // Sent to a group. The TV joins none.
  if (type == 0x0806) {  // ARP: "who has this address?"
    if (length < 42) return false;
    static esp_netif_t* station = nullptr;
    if (!station) station = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t ip = {};
    if (!station || esp_netif_get_ip_info(station, &ip) != ESP_OK || !ip.ip.addr) return true;
    return memcmp(d + 38, &ip.ip.addr, 4) == 0;
  }
  if (type != 0x0800 || length < 34 || d[23] != 17) return false;
  const size_t udp = 14 + (d[14] & 15) * 4;
  return length >= udp + 4 && d[udp + 2] == 0 && d[udp + 3] == 68;  // DHCP client port.
}

esp_err_t received(void* buffer, uint16_t length, void* frame) {
#ifdef MINI_TV_WIFI_COUNT
  wifi_count::arrived(static_cast<const uint8_t*>(buffer), length);
#endif
#ifndef MINI_TV_WIFI_UNFILTERED
  if (!wanted(static_cast<const uint8_t*>(buffer), length)) {
    esp_wifi_internal_free_rx_buffer(frame);
    return ESP_OK;
  }
#endif
  return deliver(buffer, length, frame);
}
}  // namespace

extern "C" esp_err_t __real_esp_wifi_internal_reg_rxcb(wifi_interface_t, wifi_rxcb_t);
extern "C" esp_err_t __wrap_esp_wifi_internal_reg_rxcb(wifi_interface_t interface, wifi_rxcb_t callback) {
  if (interface != WIFI_IF_STA || !callback)
    return __real_esp_wifi_internal_reg_rxcb(interface, callback);
  deliver = callback;
  return __real_esp_wifi_internal_reg_rxcb(interface, received);
}
