// Test build only: remembers recent memory requests and prints them when memory runs out,
// to show which code took it. Linker wrapping routes every request through here.
#ifdef MINI_TV_MEMORY_TRACE
#include <Arduino.h>
#include <esp_debug_helpers.h>
#include <esp_heap_caps.h>
#include "memory_trace.h"

namespace {
constexpr size_t kEntries = 100, kSmallest = 100, kDepth = 5;
constexpr uint32_t kLowBytes = 2048, kRearmMs = 15000;
struct Entry {
  void* pointer;  // Null when the request failed.
  uint32_t size, time;
  char task[8];
  uint32_t callers[kDepth];
  bool freed;
};
DRAM_ATTR Entry entries[kEntries];
DRAM_ATTR uint32_t written = 0, lowAt = 0, lowFree = 0, smallCount = 0, smallBytes = 0;
DRAM_ATTR volatile bool recording = false, frozen = false;
DRAM_ATTR portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;

void IRAM_ATTR __attribute__((noinline)) allocated(void* pointer, size_t size) {
  if (!recording || xPortInIsrContext()) return;
  Entry entry = {};
  if (size >= kSmallest || !pointer) {
    entry.pointer = pointer;
    entry.size = size;
    entry.time = millis();
    const char* name = pcTaskGetName(nullptr);
    for (size_t i = 0; i < sizeof(entry.task) - 1 && name[i]; ++i) entry.task[i] = name[i];
    esp_backtrace_frame_t frame = {};
    esp_backtrace_get_start(&frame.pc, &frame.sp, &frame.next_pc);
    for (size_t i = 0; i < kDepth && frame.next_pc; ++i) {
      if (!esp_backtrace_get_next_frame(&frame)) break;
      entry.callers[i] = esp_cpu_process_stack_pc(frame.pc);
    }
  }
  const uint32_t left = heap_caps_get_free_size(MALLOC_CAP_8BIT);
  portENTER_CRITICAL(&lock);
  if (recording) {
    if (entry.size) entries[written++ % kEntries] = entry;
    else { ++smallCount; smallBytes += size; }
    if (left < kLowBytes || !pointer) {
      lowAt = millis();
      lowFree = left;
      recording = false;
      frozen = true;
    }
  }
  portEXIT_CRITICAL(&lock);
}

void IRAM_ATTR released(void* pointer) {
  if (!recording || !pointer || xPortInIsrContext()) return;
  portENTER_CRITICAL(&lock);
  if (recording)
    for (auto& entry : entries)
      if (entry.pointer == pointer && !entry.freed) entry.freed = true;
  portEXIT_CRITICAL(&lock);
}
}  // namespace

extern "C" {
void* __real_malloc(size_t);
void* __real_calloc(size_t, size_t);
void* __real_realloc(void*, size_t);
void* __real_heap_caps_malloc(size_t, uint32_t);
void* __real_heap_caps_calloc(size_t, size_t, uint32_t);
void* __real_heap_caps_realloc(void*, size_t, uint32_t);
void __real_heap_caps_free(void*);

void* IRAM_ATTR __wrap_malloc(size_t size) {
  void* p = __real_malloc(size);
  if (size) allocated(p, size);
  return p;
}
void* IRAM_ATTR __wrap_calloc(size_t count, size_t size) {
  void* p = __real_calloc(count, size);
  if (count * size) allocated(p, count * size);
  return p;
}
void* IRAM_ATTR __wrap_realloc(void* old, size_t size) {
  void* p = __real_realloc(old, size);
  if (p || !size) released(old);
  if (size) allocated(p, size);
  return p;
}
void* IRAM_ATTR __wrap_heap_caps_malloc(size_t size, uint32_t caps) {
  void* p = __real_heap_caps_malloc(size, caps);
  if (size) allocated(p, size);
  return p;
}
void* IRAM_ATTR __wrap_heap_caps_calloc(size_t count, size_t size, uint32_t caps) {
  void* p = __real_heap_caps_calloc(count, size, caps);
  if (count * size) allocated(p, count * size);
  return p;
}
void* IRAM_ATTR __wrap_heap_caps_realloc(void* old, size_t size, uint32_t caps) {
  void* p = __real_heap_caps_realloc(old, size, caps);
  if (p || !size) released(old);
  if (size) allocated(p, size);
  return p;
}
void IRAM_ATTR __wrap_heap_caps_free(void* p) {
  released(p);  // Before the real free, so another task can't be handed this address first.
  __real_heap_caps_free(p);
}
}

namespace memory_trace {
void begin() { recording = true; }

void update() {
  if (!frozen || millis() - lowAt < 500) return;
  static bool printed = false;
  if (!printed) {
    printed = true;
    char line[128];
    auto send = [&](int length) {
      Serial.write(reinterpret_cast<const uint8_t*>(line), min<size_t>(length, sizeof(line) - 1));
    };
    send(snprintf(line, sizeof(line), "[Trace] low at %lu ms, free %lu, small requests %lu, %lu bytes\n",
                  (unsigned long)lowAt, (unsigned long)lowFree, (unsigned long)smallCount,
                  (unsigned long)smallBytes));
    const uint32_t count = min<uint32_t>(written, kEntries);
    for (uint32_t i = written - count; i < written; ++i) {
      const Entry& e = entries[i % kEntries];
      send(snprintf(line, sizeof(line), "[Trace] %c %lu -%lu %s %08lx %08lx %08lx %08lx %08lx\n",
                    !e.pointer ? 'X' : e.freed ? 'f' : 'H', (unsigned long)e.size,
                    (unsigned long)(lowAt - e.time), e.task, (unsigned long)e.callers[0],
                    (unsigned long)e.callers[1], (unsigned long)e.callers[2],
                    (unsigned long)e.callers[3], (unsigned long)e.callers[4]));
    }
    Serial.write("[Trace] end\n");
  }
  if (millis() - lowAt < kRearmMs) return;
  printed = false;
  portENTER_CRITICAL(&lock);
  memset(entries, 0, sizeof(entries));
  written = smallCount = smallBytes = 0;
  frozen = false;
  recording = true;
  portEXIT_CRITICAL(&lock);
}
}  // namespace memory_trace
#endif
