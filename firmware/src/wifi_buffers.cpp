// Test build only: limits the memory that bursts of incoming Wi-Fi data can take. The Arduino Wi-Fi setup
// allows 32 receive buffers of about 2.3 KB, which is about all the TV has free. It offers no
// setting for this, so the linker sends its esp_wifi_init() call here (--wrap in platformio.ini).
#ifdef MINI_TV_WIFI_RECEIVE_BUFFERS
#include <Arduino.h>
#include <esp_wifi.h>

// ESP-IDF 4.4 wants at least the static buffer count (4) and the Block Ack window (6).
static_assert(MINI_TV_WIFI_RECEIVE_BUFFERS >= 6, "Too few Wi-Fi receive buffers");

extern "C" esp_err_t __real_esp_wifi_init(const wifi_init_config_t* config);

extern "C" esp_err_t __wrap_esp_wifi_init(const wifi_init_config_t* config) {
  if (config == nullptr) return __real_esp_wifi_init(config);
  wifi_init_config_t limited = *config;
  limited.dynamic_rx_buf_num = MINI_TV_WIFI_RECEIVE_BUFFERS;
  const esp_err_t result = __real_esp_wifi_init(&limited);
  Serial.printf("[WiFi] Receive buffers: %d instead of %d; fixed %d, window %d; start result %d.\n",
                limited.dynamic_rx_buf_num, config->dynamic_rx_buf_num,
                limited.static_rx_buf_num, limited.rx_ba_win, static_cast<int>(result));
  return result;
}
#endif
