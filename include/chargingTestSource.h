#pragma once
#if !defined(SMART_DROP_CHARGING_TEST_BUILD) || !defined(SMART_DROP_HOST_TEST) || defined(ARDUINO)
#error "Charging TEST source is restricted to explicit host test builds"
#endif
#include "chargingMonitor.h"
namespace charging {
// Explicit timestamped steps make transitions deterministic; no sleeps or GPIO.
class TestSource {
public:
  static Config config(uint32_t stableMs) {
    Config c;
    c.source = Source::TEST;
    c.stableMs = stableMs;
    return c;
  }
  explicit TestSource(uint32_t stableMs = 50) : monitor_(config(stableMs)) {}
  Reading step(Signals signals, uint32_t nowMs) { return monitor_.inject(signals, nowMs); }
private:
  Monitor monitor_;
};
}
