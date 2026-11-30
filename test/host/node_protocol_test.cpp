#include "nodeProtocol.h"
#include <cassert>
#include <iostream>

int main() {
  const std::string base = "ACK;NET:SD-TEST-0001;NODE:1;CNT:15";
  auto parse = [](const std::string &s) { return parseAck(s, "SD-TEST-0001", 1, 15); };
  auto good = parse(base + ";SLEEP:2400");
  assert(good.confirmed && good.sleepSeconds == 2400 && !good.reason);
  assert(!parse("").confirmed);
  auto missing = parse(base);
  assert(missing.confirmed && missing.sleepSeconds == 300 && missing.reason);
  for (const char *value : {"0", "-1", "abc", "2400x", "", "59", "86401", "4294967296", "99999999999999999999999", "+300", " 300", "300.0"}) {
    auto result = parse(base + ";SLEEP:" + value);
    assert(result.confirmed && result.sleepSeconds == 300 && result.reason);
  }
  for (const char *value : {"60", "300", "86400"}) {
    auto result = parse(base + ";SLEEP:" + value);
    assert(result.confirmed && !result.reason);
  }
  for (const char *bad : {
    "ACK;NET:OTHER;NODE:1;CNT:15;SLEEP:2400",
    "ACK;NET:SD-TEST-0001;NODE:2;CNT:15;SLEEP:2400",
    "ACK;NET:SD-TEST-0001;NODE:1;CNT:16;SLEEP:2400",
    "ACK;NET:SD-TEST-0001;NODE:1x;CNT:15;SLEEP:2400",
    "ACK;NET:SD-TEST-0001;NODE:1;CNT:15x;SLEEP:2400",
    "ACKjunk;NET:SD-TEST-0001;NODE:1;CNT:15;SLEEP:2400"}) {
    auto result = parse(bad);
    assert(!result.confirmed && result.sleepSeconds == 300);
  }
  assert(!parse(base + ";SLEEP:2400;SLEEP:300").confirmed);
  assert(parse(base + ";MODE:WORK;SLEEP:2400").sleepSeconds == 2400);
  assert(parseAck("ACK;NET:SD-TEST-0001;NODE:1;CNT:4294967295;SLEEP:2400", "SD-TEST-0001", 1, UINT32_MAX).confirmed);
  assert(parseAck("ACK;NET:SD-TEST-0001;NODE:1;CNT:0;SLEEP:2400", "SD-TEST-0001", 1, 0).confirmed);
  assert(uint64_t(MAX_SLEEP_SECONDS) * 1000000ULL == 86400000000ULL);
  std::cout << "All node protocol tests passed\n";
}
