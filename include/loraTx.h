#pragma once
#include <stddef.h>
#include <stdint.h>

// SF7/BW125/CR4/5, explicit header, CRC, preamble 8, 159 bytes:
// Tsym=1.024ms; payload=238 symbols; total=(12.25+238)*1.024=256.256ms.
constexpr uint32_t LORA_TX_TIMEOUT_MS = 1000;
enum class LoraTxResult { Complete, BeginFailed, ShortWrite, StartFailed, Timeout };

// Radio supplies a TX_DONE event, not merely an observation of standby mode.
// Every exit stops TX and detaches the TX interrupt before ACK reception.
template <typename Radio, typename Clock>
LoraTxResult transmitLoRa(Radio& radio, Clock& clock,
                          const uint8_t* packet, size_t length) {
  radio.prepare();
  LoraTxResult result;
  if (radio.beginPacket() != 1) result = LoraTxResult::BeginFailed;
  else if (radio.write(packet, length) != length) result = LoraTxResult::ShortWrite;
  else if (radio.start() != 1) result = LoraTxResult::StartFailed;
  else {
    const uint32_t started = clock.now();
    result = LoraTxResult::Timeout;
    while (static_cast<uint32_t>(clock.now() - started) < LORA_TX_TIMEOUT_MS) {
      if (radio.done()) {
        result = LoraTxResult::Complete;
        break;
      }
      clock.pause();
    }
  }
  radio.finish();
  return result;
}

template <typename Transmit, typename Ack, typename Pause>
bool runLoRaAttempts(unsigned attempts, Transmit transmit, Ack ack, Pause pause) {
  for (unsigned attempt = 1; attempt <= attempts; ++attempt) {
    if (transmit(attempt) == LoraTxResult::Complete && ack()) return true;
    if (attempt < attempts) pause();
  }
  return false;
}
