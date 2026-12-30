#pragma once
// Once a minute, prints the least free memory seen and what the network worker was doing
// at that moment. Serial only. See "Memory report" in README.md.
namespace memory_report {
void begin();
void update();
// Names the network worker's current step. Pass string literals only; the pointer is kept.
void step(const char* name);

// Declare before the connection objects, so closing them still counts as this step.
struct Step {
  explicit Step(const char* name) { step(name); }
  ~Step() { step("idle"); }
  Step(const Step&) = delete;
  Step& operator=(const Step&) = delete;
};
}
