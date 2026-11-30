#include "loraTx.h"
#include <cassert>
#include <iostream>
#include <limits>

struct Clock {
  uint32_t time = 0;
  unsigned ticks = 0;
  uint32_t now() const { return time; }
  void pause() { ++time; ++ticks; }
};
struct Radio {
  Clock& clock;
  int beginResult = 1, startResult = 1;
  bool shortWrite = false, event = true, prepared = false, finished = false;
  unsigned starts = 0;
  explicit Radio(Clock& c) : clock(c) {}
  void prepare() { prepared = true; finished = false; }
  int beginPacket() { assert(prepared); return beginResult; }
  size_t write(const uint8_t*, size_t size) { return shortWrite ? size - 1 : size; }
  int start() { ++starts; return startResult; }
  bool done() { return event && clock.ticks >= 257; }
  void finish() { finished = true; }
};
int main() {
  const uint8_t packet[] = {1,2,3};
  for (int failure = 0; failure < 5; ++failure) {
    Clock clock;
    Radio radio(clock);
    if (failure == 1) radio.beginResult = 0;
    if (failure == 2) radio.shortWrite = true;
    if (failure == 3) radio.startResult = 0;
    if (failure == 4) radio.event = false;
    const LoraTxResult expected[] = {LoraTxResult::Complete, LoraTxResult::BeginFailed,
      LoraTxResult::ShortWrite, LoraTxResult::StartFailed, LoraTxResult::Timeout};
    assert(transmitLoRa(radio,clock,packet,sizeof(packet)) == expected[failure]);
    assert(radio.finished);
    if (failure == 1 || failure == 2) assert(radio.starts == 0);
    if (failure == 4) assert(clock.ticks == LORA_TX_TIMEOUT_MS);
  }
  // Timer rollover must not terminate the wait early or make it unbounded.
  Clock clock;
  clock.time = std::numeric_limits<uint32_t>::max() - 100;
  Radio radio(clock);
  radio.event = false;
  assert(transmitLoRa(radio,clock,packet,sizeof(packet)) == LoraTxResult::Timeout);
  assert(clock.ticks == LORA_TX_TIMEOUT_MS);

  for (int scenario = 0; scenario < 4; ++scenario) {
    unsigned sends = 0, acks = 0, pauses = 0;
    const bool confirmed = runLoRaAttempts(3, [&](unsigned attempt) {
      assert(attempt == ++sends);
      return scenario == 2 || (scenario == 3 && attempt == 1)
        ? LoraTxResult::Timeout : LoraTxResult::Complete;
    }, [&]() { ++acks; return scenario == 0 || scenario == 3; },
       [&]() { ++pauses; });
    if (scenario == 0) assert(confirmed && sends == 1 && acks == 1 && pauses == 0);
    if (scenario == 1) assert(!confirmed && sends == 3 && acks == 3 && pauses == 2);
    if (scenario == 2) assert(!confirmed && sends == 3 && acks == 0 && pauses == 2);
    if (scenario == 3) assert(confirmed && sends == 2 && acks == 1 && pauses == 1);
  }
  std::cout << "All LoRa TX tests passed\n";
}
