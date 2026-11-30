#pragma once
#include <stdint.h>
#if defined(ARDUINO) && defined(SMART_DROP_CHARGING_TEST_BUILD)
#error "Charging TEST mode is forbidden in device builds"
#endif

// Explicit stable codes shared with charging flags schema v1; never renumber.
namespace charging {
enum class State : uint8_t { UNKNOWN = 0, USB_DISCONNECTED = 1, CHARGING = 2, CHARGE_COMPLETE = 3, FAULT = 4 };
enum class Diagnostic : uint8_t { NONE = 0, NOT_INSTALLED = 1, UNSTABLE = 2, INDETERMINATE = 3, CONTRADICTORY = 4, CONFIG_ERROR = 5 };
enum class Source : uint8_t { UNAVAILABLE = 0, GPIO = 1, TEST = 2 };
struct Signal {
  bool known;
  bool active;
  Signal(bool isKnown = false, bool isActive = false) : known(isKnown), active(isActive) {}
};
inline Signal normalize(bool known, bool level, bool activeHigh) {
  return {known, known && level == activeHigh};
}
struct Signals { Signal usb, chrg, stdby; };
struct Reading {
  State state = State::UNKNOWN;
  Diagnostic diagnostic = Diagnostic::NOT_INSTALLED;
  Source source = Source::UNAVAILABLE;
  bool usbKnown = false;
  bool usbPresent = false;
};
inline Reading determine(const Signals& s) {
  Reading r;
  r.diagnostic = Diagnostic::INDETERMINATE;
  r.usbKnown = s.usb.known;
  r.usbPresent = s.usb.known && s.usb.active;
  const bool c = s.chrg.known && s.chrg.active;
  const bool b = s.stdby.known && s.stdby.active;
  if ((c && b) || (s.usb.known && !s.usb.active && (c || b))) {
    r.state = State::FAULT;
    r.diagnostic = Diagnostic::CONTRADICTORY;
  } else if (s.chrg.known && s.stdby.known) {
    if (s.usb.known && !s.usb.active) r.state = State::USB_DISCONNECTED;
    else if (c) r.state = State::CHARGING;
    else if (b) r.state = State::CHARGE_COMPLETE;
    if (r.state != State::UNKNOWN) r.diagnostic = Diagnostic::NONE;
  }
  return r;
}
struct Channel {
  int pin; // No physical assignment at this stage.
  bool activeHigh;
  Channel(int number = -1, bool polarity = false) : pin(number), activeHigh(polarity) {}
};
// Return false for an unreadable input. The adapter owns safe pin setup.
using ReadPin = bool (*)(void* context, int pin, bool& level);
struct Config {
  Source source = Source::UNAVAILABLE;
  Channel usb, chrg, stdby;
  uint32_t stableMs = 50;
};
inline bool same(Signal a, Signal b) {
  return a.known == b.known && (!a.known || a.active == b.active);
}
inline bool same(const Signals& a, const Signals& b) {
  return same(a.usb,b.usb) && same(a.chrg,b.chrg) && same(a.stdby,b.stdby);
}
class Monitor {
public:
  explicit Monitor(Config config = Config{}, ReadPin reader = nullptr, void* context = nullptr)
    : config_(config), reader_(reader), context_(context) {}
  Reading poll(uint32_t nowMs) {
    if (config_.source == Source::UNAVAILABLE) return resetUnavailable();
    if (config_.source != Source::GPIO || !validGpioConfig()) return error();
    return filter({read(config_.usb), read(config_.chrg), read(config_.stdby)}, nowMs);
  }
  const Reading& latest() const { return latest_; }
#if defined(SMART_DROP_CHARGING_TEST_BUILD) && defined(SMART_DROP_HOST_TEST)
  Reading inject(const Signals& signals, uint32_t nowMs) {
    if (config_.source != Source::TEST || config_.stableMs >= 0x80000000u) return error();
    return filter(signals, nowMs);
  }
#endif
private:
  Config config_;
  ReadPin reader_;
  void* context_;
  Reading latest_;
  Signals candidate_;
  bool candidateValid_ = false;
  uint32_t candidateSince_ = 0;
  Reading resetUnavailable() {
    candidateValid_ = false;
    latest_ = Reading{};
    return latest_;
  }
  Reading error() {
    candidateValid_ = false;
    latest_ = Reading{};
    latest_.source = config_.source;
    latest_.diagnostic = Diagnostic::CONFIG_ERROR;
    return latest_;
  }
  bool validGpioConfig() const {
    const auto& c = config_;
    return reader_ && c.stableMs < 0x80000000u && c.usb.pin >= -1 &&
      c.chrg.pin >= 0 && c.stdby.pin >= 0 && c.chrg.pin != c.stdby.pin &&
      (c.usb.pin == -1 || (c.usb.pin != c.chrg.pin && c.usb.pin != c.stdby.pin));
  }
  Signal read(Channel channel) {
    if (channel.pin < 0) return {};
    bool level = false;
    const bool known = reader_(context_, channel.pin, level);
    return normalize(known, level, channel.activeHigh);
  }
  Reading filter(const Signals& signals, uint32_t nowMs) {
    if (!candidateValid_ || !same(candidate_, signals)) {
      candidate_ = signals;
      candidateSince_ = nowMs;
      candidateValid_ = true;
    }
    if (static_cast<uint32_t>(nowMs - candidateSince_) < config_.stableMs) {
      latest_ = Reading{};
      latest_.diagnostic = Diagnostic::UNSTABLE;
    } else latest_ = determine(candidate_);
    latest_.source = config_.source;
    return latest_;
  }
};
} // namespace charging
