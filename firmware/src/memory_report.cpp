#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include "memory_report.h"

namespace memory_report {
namespace {
constexpr uint64_t kSampleMicros = 1000;
constexpr uint32_t kReportMs = 60000;
struct Low {
  uint32_t bytes = UINT32_MAX, uptime = 0, intoStep = 0;
  const char* step = "none";
};
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
const char* currentStep = "startup";
uint32_t stepStarted = 0, lastReport = 0;
Low minuteLow, bootLow;  // Real totals, sampled every millisecond.
Low floorLow;            // Sum of each memory area's own lowest point, and when it last fell.

void record(Low& low, uint32_t bytes, uint32_t now) {
  if (bytes >= low.bytes) return;
  low.bytes = bytes;
  low.uptime = now;
  low.intoStep = now - stepStarted;
  low.step = currentStep;
}

void sample(void*) {
  const uint32_t total = heap_caps_get_free_size(MALLOC_CAP_8BIT);
  const uint32_t floor = heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT);
  portENTER_CRITICAL(&lock);
  const uint32_t now = millis();
  record(minuteLow, total, now);
  record(bootLow, total, now);
  record(floorLow, floor, now);
  portEXIT_CRITICAL(&lock);
}

void print(const char* label, const Low& low) {
  Serial.printf("[Memory] %s: %lu bytes at %lu s, %lu ms into %s.\n", label,
                static_cast<unsigned long>(low.bytes), static_cast<unsigned long>(low.uptime / 1000),
                static_cast<unsigned long>(low.intoStep), low.step);
}
}  // namespace

void begin() {
  // Runs in the existing timer task, which interrupts the network worker mid-handshake.
  esp_timer_create_args_t args = {};
  args.callback = sample;
  args.name = "memory";
  args.skip_unhandled_events = true;
  esp_timer_handle_t timer = nullptr;
  if (esp_timer_create(&args, &timer) != ESP_OK ||
      esp_timer_start_periodic(timer, kSampleMicros) != ESP_OK)
    Serial.println("[Memory] Could not start the memory report.");
}

void update() {
  if (millis() - lastReport < kReportMs) return;
  lastReport = millis();
  portENTER_CRITICAL(&lock);
  const Low minute = minuteLow, boot = bootLow, floor = floorLow;
  minuteLow = Low{};
  portEXIT_CRITICAL(&lock);
  print("Lowest this minute", minute);
  print("Lowest since start", boot);
  print("Sum of area lows, last fell", floor);
  const TaskHandle_t worker = xTaskGetHandle("tv-network");
  Serial.printf("[Memory] Least unused stack: main %u, network %u bytes.\n", uxTaskGetStackHighWaterMark(nullptr),
                worker ? uxTaskGetStackHighWaterMark(worker) : 0);
}

void step(const char* name) {
  portENTER_CRITICAL(&lock);
  currentStep = name;
  stepStarted = millis();
  portEXIT_CRITICAL(&lock);
}
}  // namespace memory_report
