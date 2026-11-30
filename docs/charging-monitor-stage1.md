# Charging monitor: stage 1

> Historical stage documentation: charging wire integration is now defined in
> [charging-flags-v1.md](charging-flags-v1.md). Production sends F257; the old
> charging stub and SEND_CHARGING_FIELD have been removed.


`include/chargingMonitor.h` is an Arduino-independent service. Its enums are
internal values, not SDCP encodings. No packet formatter, ACK, sleep interval,
RTC state or retry logic was changed. The old nodeProtocol.h charging stub is
retained for compatibility; the new API is in namespace `charging`.

## API

- State: UNKNOWN, USB_DISCONNECTED, CHARGING, CHARGE_COMPLETE, FAULT.
- Diagnostic: NONE, NOT_INSTALLED, UNSTABLE, INDETERMINATE,
  CONTRADICTORY, CONFIG_ERROR.
- Source: UNAVAILABLE, GPIO, TEST.
- Signal: known + active. Unknown values never imply USB disconnected.
- normalize(known, electricalLevel, activeHigh): per-channel polarity.
- determine(Signals): pure state decoder; source defaults to UNAVAILABLE until
  Monitor supplies provenance. Both status channels must be known to claim a
  normal state. Confirmed active contradictions can be detected independently.
- Monitor::poll(nowMs), latest(): nonblocking sampling and filtered snapshot.
- Config / Channel / ReadPin: future GPIO adapter seam. All pins default to -1.
  USB pin -1 means absent. Both status pins are required in GPIO mode. Duplicate
  pins, missing reader and invalid intervals give UNKNOWN + CONFIG_ERROR without
  reads. The future adapter must validate physical pins and configure safe inputs;
  numeric configuration checks do not validate board wiring or electrical safety.
  Reader false means unknown, never an assumed electrical level.

Default construction is UNAVAILABLE: UNKNOWN + NOT_INSTALLED, no reader calls.
main.cpp creates this default monitor and polls once after wakeup diagnostics.
No GPIO numbers or Arduino GPIO calls have been introduced.

The filter requires identical sampled combinations for stableMs (default 50 ms).
During settling it reports UNKNOWN + UNSTABLE, without retaining an old state as
current. Unsigned elapsed arithmetic handles millis rollover; stableMs must be
less than 2^31. Call poll repeatedly during the future awake observation window;
a single GPIO poll cannot settle a nonzero interval. There is no delay, busy wait,
or automatic GPIO wakeup. Sampling cannot prove absence of pulses between polls.
No filter history is retained across Deep Sleep in stage 1.

With no USB channel, active CHRG / inactive STDBY means CHARGING and its inverse
means CHARGE_COMPLETE. Both inactive means UNKNOWN + INDETERMINATE. Both active
means FAULT + CONTRADICTORY. Known absent USB with both inactive means
USB_DISCONNECTED; any confirmed active status contradicts absent USB.

## TEST isolation

chargingTestSource.h requires BOTH SMART_DROP_HOST_TEST and
SMART_DROP_CHARGING_TEST_BUILD and rejects ARDUINO builds. Device compilation
also rejects SMART_DROP_CHARGING_TEST_BUILD directly in the monitor header.
The production API has no injection method. Selecting Source::TEST without the
host injection path returns CONFIG_ERROR. TestSource accepts timestamped raw
normalized steps; it uses the production filter and decoder. No production
PlatformIO test profile or radio test telemetry is enabled.

## Verification

Run `python3 test/host/run_tests.py` for all existing host tests, new monitor
checks and compile-negative TEST guards. Requires g++ and Python 3; artifacts
are temporary. Run `pio run -e esp32c3` for the normal firmware build.
Hardware is not required; no upload command is part of validation.

## Next stage

Define versioned meaning within F, preserve F0 as no charging assertions,
serialize a single filtered snapshot per new packet, and keep retry payloads
identical. Coordinate Gateway decoding before enabling transmission. The legacy
charging stub and SEND_CHARGING_FIELD can then be migrated deliberately.
GPIO assignment, electrical adaptation, repeated awake sampling and wakeup
policy require a separate hardware integration stage.
