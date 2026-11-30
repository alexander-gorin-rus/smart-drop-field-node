#pragma once
#include <stdint.h>
#include <string>
#include <cmath>
#include <cstdio>

constexpr uint32_t FALLBACK_SLEEP_SECONDS = 300;
// Preserve the previous 60-second minimum; cap remote scheduling at one day.
constexpr uint32_t MIN_SLEEP_SECONDS = 60;
constexpr uint32_t MAX_SLEEP_SECONDS = 86400;
inline bool parseUnsigned(const std::string &s, uint32_t &value) {
  if (s.empty()) return false;
  value = 0;
  for (char c : s) {
    if (c < '0' || c > '9') return false;
    const uint32_t digit = c - '0';
    if (value > (UINT32_MAX - digit) / 10) return false;
    value = value * 10 + digit;
  }
  return true;
}
struct AckResult {
  bool confirmed = false;
  uint32_t sleepSeconds = FALLBACK_SLEEP_SECONDS;
  const char *reason = "invalid ACK identifiers or format";
};
inline AckResult parseAck(const std::string &packet, const char *network,
                          uint32_t node, uint32_t counter) {
  AckResult result;
  if (packet.compare(0, 4, "ACK;") != 0) return result;
  std::string values[4];
  const char *keys[] = {"NET", "NODE", "CNT", "SLEEP"};
  unsigned seen = 0;
  for (size_t start = 4; start < packet.size();) {
    size_t end = packet.find(';', start);
    if (end == std::string::npos) end = packet.size();
    const size_t colon = packet.find(':', start);
    if (colon == std::string::npos || colon >= end || colon == start) return result;
    const std::string key = packet.substr(start, colon - start);
    unsigned i = 0;
    while (i < 4 && key != keys[i]) ++i;
    if (i < 4) {
      if (seen & (1u << i)) return result;
      seen |= 1u << i;
      values[i] = packet.substr(colon + 1, end - colon - 1);
    }
    if (end == packet.size()) break;
    if (end + 1 == packet.size()) return result;
    start = end + 1;
  }
  uint32_t parsedNode, parsedCounter;
  if ((seen & 7) != 7 || values[0] != network ||
      !parseUnsigned(values[1], parsedNode) || parsedNode != node ||
      !parseUnsigned(values[2], parsedCounter) || parsedCounter != counter) return result;
  result.confirmed = true;
  uint32_t seconds;
  if (!(seen & 8)) result.reason = "ACK missing SLEEP";
  else if (!parseUnsigned(values[3], seconds) || seconds < MIN_SLEEP_SECONDS || seconds > MAX_SLEEP_SECONDS)
    result.reason = "invalid SLEEP (allowed 60..86400 seconds)";
  else {
    result.sleepSeconds = seconds;
    result.reason = nullptr;
  }
  return result;
}

// RTC integrity detects uninitialized state and single-bit corruption.
struct SessionState {
  uint32_t sessionId = 0, packetCounter = 0, checksum = 0;
  void seal() { checksum = 0x53444350u ^ sessionId ^ packetCounter; }
  bool valid() const { return sessionId && checksum == (0x53444350u ^ sessionId ^ packetCounter); }
};
template<class Random> void initializeSession(SessionState& state, bool deepSleep, Random random) {
  if (deepSleep && state.valid()) return;
  do { state.sessionId = random(); } while (!state.sessionId);
  state.packetCounter = 1;
  state.seal();
}
inline uint32_t reserveCounter(SessionState& state) {
  const uint32_t result = state.packetCounter++;
  state.seal();
  return result;
}
inline AckResult parseSdcpAck(const std::string& text, const char* network,
                             uint32_t node, uint32_t session, uint32_t counter) {
  AckResult result;
  const std::string keys = "VMNIQC";
  std::string values[6];
  unsigned seen = 0;
  for (size_t start = 0; start < text.size();) {
    size_t end = text.find(';', start);
    if (end == std::string::npos) end = text.size();
    if (end - start < 2) return result;
    size_t i = keys.find(text[start]);
    if (i == std::string::npos || (seen & (1u << i))) return result;
    seen |= 1u << i;
    values[i] = text.substr(start + 1, end - start - 1);
    if (end == text.size()) break;
    start = end + 1;
    if (start == text.size()) return result;
  }
  uint32_t n, q, c;
  if (seen != 63 || values[0] != "2" || values[1] != "4" || values[2] != network ||
      !parseUnsigned(values[3], n) || n != node || !parseUnsigned(values[4], q) || q != session ||
      !parseUnsigned(values[5], c) || c != counter) return result;
  result.confirmed = true;
  result.reason = "SDCP ACK has no sleep interval";
  return result;
}
inline bool buildSdcpPacket(char* output, size_t size, const char* network,
    uint32_t node, uint32_t session, uint32_t counter, int soil, int raw,
    uint16_t battery, float temperature, float humidity, uint32_t flags = 0) {
  char air[32] = {};
  if (std::isfinite(temperature) && std::isfinite(humidity)) {
    snprintf(air, sizeof(air), ";T%ld;H%ld", std::lround(temperature * 10.0), std::lround(humidity * 10.0));
  }
  const int n = snprintf(output, size, "V2;M0;N%s;I%lu;Q%lu;C%lu;S%d%s;B%u;F%lu;R%d",
    network, (unsigned long)node, (unsigned long)session, (unsigned long)counter, soil, air, battery, (unsigned long)flags, raw);
  return n >= 0 && static_cast<size_t>(n) < size && n <= 159;
}
