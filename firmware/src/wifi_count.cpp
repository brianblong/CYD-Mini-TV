// Test build only: counts what incoming Wi-Fi data is, to find what the bursts are made of.
// Keeps only kinds, sizes and well-known port numbers. Never contents or addresses.
#ifdef MINI_TV_WIFI_COUNT
#include <Arduino.h>
#include "wifi_count.h"

namespace {
constexpr size_t kReceiveBuffer = 2308;  // The driver takes this much for every incoming frame.
constexpr uint32_t kBurstGapUs = 5000, kReportMs = 60000;
enum Who { ForTv, ForGroup, ForAll, kWho };
enum Kind { Tcp, Udp, Igmp, OtherIp, Arp, Ipv6, Other, kKind };
const char* const whoNames[] = {"this TV", "a group", "every device"};
const char* const kindNames[] = {"TCP", "UDP", "IGMP", "other IPv4", "ARP", "IPv6", "other"};
struct Port { uint16_t number; uint32_t frames; };
struct Counts {
  uint32_t frames[kWho][kKind], bytes[kWho], requests, refused;
  uint32_t burst, burstGroup, burstRequests, burstRefused;  // The largest burst.
  uint32_t burstsOver5, burstsOver10;
  uint8_t oddProtocol;  // The last "other IPv4" protocol number.
  Port ports[8];  // UDP destination ports of frames sent to a group or every device.
};
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
Counts now = {};
uint32_t lastRequest = 0, frames = 0, groupFrames = 0, requests = 0, refused = 0;

void count(const uint8_t* d, uint16_t length) {
  if (!d || length < 14) return;
  const Who who = !(d[0] & 1) ? ForTv : (d[0] == 0xff && d[1] == 0xff && d[5] == 0xff) ? ForAll : ForGroup;
  const uint16_t type = d[12] << 8 | d[13];
  Kind kind = type == 0x0806 ? Arp : type == 0x86dd ? Ipv6 : Other;
  uint16_t port = 0;
  if (type == 0x0800 && length >= 34) {
    const uint8_t protocol = d[23];
    kind = protocol == 6 ? Tcp : protocol == 17 ? Udp : protocol == 2 ? Igmp : OtherIp;
    if (kind == OtherIp) now.oddProtocol = protocol;
    const size_t udp = 14 + (d[14] & 15) * 4;
    if (kind == Udp && length >= udp + 4) port = d[udp + 2] << 8 | d[udp + 3];
  } else if (type == 0x86dd && length >= 58 && d[20] == 17) port = d[56] << 8 | d[57];
  portENTER_CRITICAL(&lock);
  ++now.frames[who][kind];
  now.bytes[who] += length;
  ++frames;
  if (who != ForTv) {
    ++groupFrames;
    if (port)
      for (auto& p : now.ports) {
        if (p.frames && p.number != port) continue;
        p.number = port;
        ++p.frames;
        break;
      }
  }
  portEXIT_CRITICAL(&lock);
}

}  // namespace

extern "C" {
void* __real_malloc(size_t);
void* IRAM_ATTR __wrap_malloc(size_t size) {
  void* p = __real_malloc(size);
  if (size != kReceiveBuffer || xPortInIsrContext()) return p;
  const uint32_t t = micros();
  portENTER_CRITICAL(&lock);
  if (t - lastRequest > kBurstGapUs) {  // The last burst is over; keep it if it was the largest.
    if (requests > 5) ++now.burstsOver5;
    if (requests > 10) ++now.burstsOver10;
    if (requests > now.burstRequests) {
      now.burstRequests = requests;
      now.burstRefused = refused;
      now.burst = frames;
      now.burstGroup = groupFrames;
    }
    frames = groupFrames = requests = refused = 0;
  }
  lastRequest = t;
  ++requests;
  ++now.requests;
  if (!p) { ++refused; ++now.refused; }
  portEXIT_CRITICAL(&lock);
  return p;
}
}

namespace wifi_count {
void arrived(const uint8_t* data, uint16_t length) { count(data, length); }

void update() {
  static uint32_t last = 0;
  if (millis() - last < kReportMs) return;
  last = millis();
  static Counts seen;
  portENTER_CRITICAL(&lock);
  seen = now;
  now = Counts{};
  portEXIT_CRITICAL(&lock);
  Serial.printf("[Count] buffers asked for %u, refused %u; bursts over 5: %u, over 10: %u\n",
                seen.requests, seen.refused, seen.burstsOver5, seen.burstsOver10);
  Serial.printf("[Count] largest burst: %u buffers, %u refused; %u frames arrived, %u not for this TV alone\n",
                seen.burstRequests, seen.burstRefused, seen.burst, seen.burstGroup);
  for (int who = 0; who < kWho; ++who) {
    Serial.printf("[Count] for %s: %u bytes", whoNames[who], seen.bytes[who]);
    for (int kind = 0; kind < kKind; ++kind)
      if (seen.frames[who][kind]) Serial.printf(", %s %u", kindNames[kind], seen.frames[who][kind]);
    Serial.println();
  }
  Serial.print("[Count] shared UDP ports:");
  for (const auto& p : seen.ports) if (p.frames) Serial.printf(" %u x%u", p.number, p.frames);
  Serial.printf("; last other IPv4 protocol %u\n", seen.oddProtocol);
}
}  // namespace wifi_count
#endif
