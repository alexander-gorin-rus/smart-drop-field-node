# SDCP v2 M0 charging flags schema v1

Version: 1 (out-of-band specification). Transport remains SDCP V2, M0. There
is no embedded version field; bits 12..31 must be zero. A future incompatible
schema requires explicit protocol negotiation/versioning, not silent reuse.
F is the existing unsigned decimal uint32 field.

| Bits | Meaning / stable numeric values |
| --- | --- |
| 0 | 1: charging extension present |
| 1..3 | State: UNKNOWN=0, USB_DISCONNECTED=1, CHARGING=2, CHARGE_COMPLETE=3, FAULT=4; 5..7 invalid |
| 4..5 | Source: UNAVAILABLE=0, GPIO=1, TEST=2; 3 invalid |
| 6 | USB value known |
| 7 | USB present (requires bit 6) |
| 8..11 | Diagnostic: NONE=0, NOT_INSTALLED=1, UNSTABLE=2, INDETERMINATE=3, CONTRADICTORY=4, CONFIG_ERROR=5; 6..15 invalid |
| 12..31 | Reserved, must be zero |

F0 and an absent F mean ABSENT: no charging assertions, including no claim of
USB absence. Any nonzero F without bit 0 is INVALID. Unknown codes, reserved
bits and inconsistent USB claims are INVALID, never trusted state. Decoders
must check status before consuming reading. ABSENT/INVALID return safe UNKNOWN
with USB unknown. INVALID is not evidence of charger FAULT.

Additional consistency checks: USB_DISCONNECTED requires known absent USB;
CHARGING/CHARGE_COMPLETE cannot claim known absent USB. FAULT may carry known
absent USB because an active status contradicting USB is a genuine diagnostic.
UNAVAILABLE requires UNKNOWN, unknown USB and NOT_INSTALLED or CONFIG_ERROR.
State and diagnostic remain independent; known codes are not otherwise coupled.

encodeFlags(Reading, uint32_t&) validates before writing (failure preserves the
output). decodeFlags(uint32_t, bool fieldPresent=true) returns ABSENT, VALID or
INVALID. Encoding never silently substitutes F0 for invalid input.

Production default: UNKNOWN / UNAVAILABLE / NOT_INSTALLED, USB unknown:
F = 1 | (1 << 8) = 257 (0x101).
GPIO charging with known present USB: F213. GPIO complete: F215.
GPIO disconnected: F83. Historical F0 remains supported by the formatter's
optional flags argument defaulting to zero and by the decoder.

## Packet lifecycle

main.cpp calls Monitor::poll(millis()) once inside buildPacket, after sensor
reads, copies the filtered Reading, encodes it, then formats the M0. buildPacket
runs once after reserving C and before runLoRaAttempts. The same char buffer,
including F, Q, C and sensor fields, is reused for all attempts. A new observation
requires a new packet/C. No GPIO or TEST mode is enabled. Future GPIO polling
must establish stability during the awake period; no blocking wait was added.

Old ChargingState/readChargingState/SEND_CHARGING_FIELD declarations were used
only by two assertions in node_protocol_test.cpp in this repository; there were
no production callers. They and those obsolete assertions were removed. The
new monitor/codec tests exercise their replacement. External consumers outside
this repository were not audited.

## Validation

python3 test/host/run_tests.py
pio run -e esp32c3
git diff --check

Tests include golden vectors for every state/source/diagnostic, all 2048 marked
12-bit combinations, unknown codes, every reserved bit, malformed USB claims,
legacy/absent F, immutable retries, new-packet changes, exact 159/160 byte payload
boundaries and existing protocol/session/LoRa/TEST isolation regressions.

## Gateway follow-up

Existing Gateway parses uint32 F but treats it as opaque. It will accept F257
without interpreting or forwarding it. Add this decoder/spec to Gateway, preserve
ABSENT vs VALID vs INVALID, and propagate diagnostics independently of S/T/H
completeness. No unknown charge codes should produce CHARGING, COMPLETE or USB
absence. Preserve TEST provenance and suppress production notifications for it.
The current ESP-NOW field packet cannot transport charging; add a safely versioned
contract/new type and coordinate Master before exposing UI state. LoRa receipt
ACK still does not acknowledge Master delivery. Gateway and Master were not
modified in this stage.

Validation result: all five host test executables and TEST isolation checks passed;
esp32c3 firmware build passed (RAM 13740 bytes, flash 358094 bytes);
git diff --check passed. The clean dependency rebuild emitted an existing LoRa
B111 deprecation warning. No upload or hardware execution was performed.
