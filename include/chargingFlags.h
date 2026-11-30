#pragma once
#include "chargingMonitor.h"

namespace charging {
// Schema v1 has an out-of-band version. No version bits are carried in F.
constexpr uint8_t FLAGS_SCHEMA_VERSION = 1;
constexpr uint32_t FLAGS_EXTENSION = 1u;
constexpr uint32_t FLAGS_KNOWN_MASK = 0x0fffu;
enum class DecodeStatus : uint8_t { ABSENT = 0, VALID = 1, INVALID = 2 };
struct DecodedFlags {
  DecodeStatus status = DecodeStatus::ABSENT;
  // Safe default, meaningful only when status == VALID.
  Reading reading;
};
inline bool validForFlags(const Reading& r) {
  if (static_cast<uint8_t>(r.state) > 4 || static_cast<uint8_t>(r.source) > 2 ||
      static_cast<uint8_t>(r.diagnostic) > 5 || (r.usbPresent && !r.usbKnown)) return false;
  if (r.state == State::USB_DISCONNECTED && (!r.usbKnown || r.usbPresent)) return false;
  if ((r.state == State::CHARGING || r.state == State::CHARGE_COMPLETE) &&
      r.usbKnown && !r.usbPresent) return false;
  // FAULT is allowed with absent USB: that contradiction is a valid diagnosis.
  if (r.source == Source::UNAVAILABLE &&
      (r.state != State::UNKNOWN || r.usbKnown || r.usbPresent ||
       (r.diagnostic != Diagnostic::NOT_INSTALLED && r.diagnostic != Diagnostic::CONFIG_ERROR))) return false;
  return true;
}
// Atomic output: failure leaves flags unchanged, never silently falls back to F0.
inline bool encodeFlags(const Reading& r, uint32_t& flags) {
  if (!validForFlags(r)) return false;
  flags = FLAGS_EXTENSION | (static_cast<uint32_t>(r.state) << 1) |
    (static_cast<uint32_t>(r.source) << 4) | (r.usbKnown ? 0x40u : 0u) |
    (r.usbPresent ? 0x80u : 0u) | (static_cast<uint32_t>(r.diagnostic) << 8);
  return true;
}
inline DecodedFlags decodeFlags(uint32_t flags, bool fieldPresent = true) {
  DecodedFlags result;
  if (!fieldPresent) return result;
  if (flags == 0) return result;
  result.status = DecodeStatus::INVALID;
  if (!(flags & FLAGS_EXTENSION) || (flags & ~FLAGS_KNOWN_MASK)) return result;
  Reading candidate;
  candidate.state = static_cast<State>((flags >> 1) & 7u);
  candidate.source = static_cast<Source>((flags >> 4) & 3u);
  candidate.usbKnown = (flags & 0x40u) != 0;
  candidate.usbPresent = (flags & 0x80u) != 0;
  candidate.diagnostic = static_cast<Diagnostic>((flags >> 8) & 15u);
  if (!validForFlags(candidate)) return result;
  result.reading = candidate;
  result.status = DecodeStatus::VALID;
  return result;
}
} // namespace charging
