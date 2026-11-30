#include <Arduino.h>
#include <Wire.h>
#include <SPI.h>
#include <Adafruit_SHT31.h>
#include <LoRa.h>
#include <cmath>
#include "esp_system.h"
#include "esp_sleep.h"
#include "bootloader_random.h"
#include "nodeProtocol.h"
#include "loraTx.h"
#include "chargingMonitor.h"
#include "chargingFlags.h"

// No hardware inputs installed: explicit UNKNOWN / NOT_INSTALLED telemetry.
charging::Monitor chargingMonitor;

#define BATTERY_ADC_PIN 0
// #define BATTERY_CALIBRATION 0.9125f
#define BATTERY_R1 10000.0f
#define BATTERY_R2 10000.0f
#define BATTERY_DIVIDER_RATIO ((BATTERY_R1 + BATTERY_R2) / BATTERY_R2)

#define NETWORK_ID "SD-TEST-0001"
#define NODE_ID 1

// ===== ACK RETRIES =====
#define ACK_TIMEOUT_MS         2500
#define MAX_SEND_ATTEMPTS      3
#define RETRY_DELAY_MS         700

// ===== I2C PINS =====
#define I2C_SDA_PIN 3
#define I2C_SCL_PIN 2

// ===== SOIL SENSOR =====
#define SOIL_SENSOR_PIN 4

#define SOIL_DRY_RAW 3030
#define SOIL_WET_RAW 1140

// ===== LORA SX1278 =====
#define LORA_SCK   6
#define LORA_MISO  10
#define LORA_MOSI  7

#define LORA_SS    20
#define LORA_RST   21
#define LORA_DIO0  1

Adafruit_SHT31 sht31 = Adafruit_SHT31();

uint16_t readBatteryMillivolts() {
  constexpr int SAMPLES = 20;

  uint32_t sumMv = 0;

  for (int i = 0; i < SAMPLES; ++i) {
    sumMv += analogReadMilliVolts(
      BATTERY_ADC_PIN
    );

    delay(5);
  }

  const float adcMv =
    static_cast<float>(sumMv) / SAMPLES;

  const float batteryMv =
    adcMv * BATTERY_DIVIDER_RATIO;

  Serial.printf(
    "Battery ADC: %.1f mV | Battery calculated: %.1f mV\n",
    adcMv,
    batteryMv
  );

  return static_cast<uint16_t>(
    batteryMv
  );
}

uint8_t batteryPercentFromVoltage(uint16_t mv) {
  if (mv >= 4200) return 100;
  if (mv <= 3300) return 0;

  return (uint8_t)map(mv, 3300, 4200, 0, 100);
}

constexpr unsigned SHT_MAX_ATTEMPTS = 3;
constexpr uint32_t SHT_RETRY_DELAY_MS = 50;
uint32_t startupAtMs = 0;

bool shtOk = false;
bool loraOk = false;

// Сохраняется между пробуждениями из deep sleep
RTC_DATA_ATTR SessionState sessionState;

int readSoilPercent(int rawValue) {
  int percent = map(rawValue, SOIL_DRY_RAW, SOIL_WET_RAW, 0, 100);
  return constrain(percent, 0, 100);
}

void printWakeupReason() {
  esp_sleep_wakeup_cause_t reason = esp_sleep_get_wakeup_cause();

  Serial.printf("Reset reason: %d\n", static_cast<int>(esp_reset_reason()));
  Serial.print("Wakeup reason: ");

  switch (reason) {
    case ESP_SLEEP_WAKEUP_TIMER:
      Serial.println("TIMER");
      break;

    case ESP_SLEEP_WAKEUP_UNDEFINED:
      Serial.println("POWER ON / RESET");
      break;

    default:
      Serial.println((int)reason);
      break;
  }
}

void initSensors() {
  shtOk = false;
  Serial.println("SHT31: I2C initialization");
  if (!Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN)) {
    Serial.println("SHT31: I2C initialization failed");
    return;
  }
  Serial.println("SHT31: I2C initialization OK (controller started)");

  for (unsigned attempt = 1; attempt <= SHT_MAX_ATTEMPTS; ++attempt) {
    Serial.printf("SHT31: begin attempt %u/%u\n", attempt, SHT_MAX_ATTEMPTS);
    shtOk = sht31.begin(0x44);
    if (shtOk) {
      Serial.println("SHT31: initialization OK");
      return;
    }
    Serial.println("SHT31: initialization failed");
    if (attempt < SHT_MAX_ATTEMPTS) {
      Serial.println("SHT31: retrying...");
      delay(SHT_RETRY_DELAY_MS);
    }
  }
}

bool readAirMeasurement(float& temperature, float& humidity) {
  temperature = NAN;
  humidity = NAN;
  if (!shtOk) {
    Serial.println("SHT31: measurement skipped (not initialized)");
    return false;
  }
  Serial.printf("SHT31: first measurement at +%lu ms from setup start\n",
                static_cast<unsigned long>(millis() - startupAtMs));
  for (unsigned attempt = 1; attempt <= SHT_MAX_ATTEMPTS; ++attempt) {
    // Never reuse outputs from a failed or partially filled attempt.
    float candidateTemperature = NAN;
    float candidateHumidity = NAN;
    Serial.printf("SHT31: measurement attempt %u/%u\n", attempt, SHT_MAX_ATTEMPTS);
    const bool success = sht31.readBoth(&candidateTemperature, &candidateHumidity);
    Serial.printf("SHT31: raw TEMP=%.3f HUM=%.3f\n", candidateTemperature, candidateHumidity);
    const char* error = nullptr;
    if (!success) error = "readBoth returned false";
    else if (!std::isfinite(candidateTemperature) || !std::isfinite(candidateHumidity))
      error = "non-finite value";
    else if (candidateTemperature < -40.0f || candidateTemperature > 125.0f)
      error = "temperature outside -40..125";
    else if (candidateHumidity < 0.0f || candidateHumidity > 100.0f)
      error = "humidity outside 0..100";
    if (!error) {
      temperature = candidateTemperature;
      humidity = candidateHumidity;
      Serial.printf("SHT31: TEMP=%.1f HUM=%.1f\n", temperature, humidity);
      Serial.println("SHT31: measurement OK");
      return true;
    }
    Serial.printf("SHT31: measurement failed (%s)\n", error);
    if (attempt < SHT_MAX_ATTEMPTS) {
      Serial.println("SHT31: retrying...");
      delay(SHT_RETRY_DELAY_MS);
    }
  }
  return false;
}

void initLoRa() {
  SPI.begin(
    LORA_SCK,
    LORA_MISO,
    LORA_MOSI,
    LORA_SS
  );

  LoRa.setPins(
    LORA_SS,
    LORA_RST,
    LORA_DIO0
  );

  loraOk = LoRa.begin(433E6);

  if (!loraOk) {
    Serial.println("ERROR: LORA INIT FAILED");
    return;
  }

  LoRa.setSyncWord(0x12);
  LoRa.setSpreadingFactor(7);
  LoRa.setSignalBandwidth(125E3);
  LoRa.setCodingRate4(5);
  LoRa.setPreambleLength(8);
  LoRa.enableCrc();
  LoRa.setTxPower(17);

  Serial.println("LORA INIT SUCCESS");
}

bool buildPacket(char *packet, size_t size, uint32_t counter) {
  const uint16_t batteryMv = readBatteryMillivolts();
  const int soilRaw = analogRead(SOIL_SENSOR_PIN);
  float temperature = NAN, humidity = NAN;
  if (!readAirMeasurement(temperature, humidity)) {
    temperature = humidity = NAN;
    Serial.println("SHT31 unavailable; omitting T/H");
  }
  // Build once before runLoRaAttempts; all retries reuse this exact snapshot.
  const charging::Reading chargingSnapshot = chargingMonitor.poll(millis());
  uint32_t flags = 0;
  if (!charging::encodeFlags(chargingSnapshot, flags)) return false;
  return buildSdcpPacket(packet, size, NETWORK_ID, NODE_ID, sessionState.sessionId,
                         counter, readSoilPercent(soilRaw), soilRaw, batteryMv, temperature, humidity, flags);
}

uint32_t nextSleepSeconds = FALLBACK_SLEEP_SECONDS;
const char *fallbackReason = "no valid ACK after all attempts";

bool waitForAck(uint32_t expectedCounter) {
  unsigned long startTime = millis();

  while (millis() - startTime < ACK_TIMEOUT_MS) {
    int packetSize = LoRa.parsePacket();

    if (packetSize == 0) {
      delay(10);
      continue;
    }

    String response = "";

    while (LoRa.available()) {
      response += (char)LoRa.read();
    }

    Serial.print("LoRa response: ");
    Serial.println(response);

    const AckResult ack = parseSdcpAck(std::string(response.c_str(), response.length()), NETWORK_ID, NODE_ID, sessionState.sessionId, expectedCounter);
    if (ack.confirmed) {
      nextSleepSeconds = ack.sleepSeconds;
      fallbackReason = ack.reason;
      Serial.println("ACK RECEIVED");
      return true;
    }
    fallbackReason = ack.reason;

    Serial.println("ACK IGNORED");
  }

  Serial.println("ACK TIMEOUT");
  return false;
}

volatile bool loraTxDone = false;

void onLoRaTxDone() {
  loraTxDone = true;
}

struct NodeTxRadio {
  void prepare() {
    LoRa.onTxDone(nullptr);
    LoRa.idle();
    // parsePacket clears latched IRQ flags, including stale TX_DONE.
    // It may enter RX_SINGLE; immediately return to standby before TX.
    LoRa.parsePacket();
    LoRa.idle();
    loraTxDone = false;
  }
  int beginPacket() { return LoRa.beginPacket(); }
  size_t write(const uint8_t* data, size_t size) { return LoRa.write(data, size); }
  int start() {
    LoRa.onTxDone(onLoRaTxDone);
    return LoRa.endPacket(true);
  }
  bool done() const { return loraTxDone; }
  void finish() {
    LoRa.idle();
    // The library ISR clears IRQ flags. Detach it before polling ACK RX.
    LoRa.onTxDone(nullptr);
  }
};

struct NodeTxClock {
  uint32_t now() const { return millis(); }
  void pause() const { delay(1); }
};

bool sendPacketWithAck() {
  char packet[160];
  const uint32_t currentCounter = reserveCounter(sessionState);
  const bool packetBuilt = buildPacket(packet, sizeof(packet), currentCounter);
  Serial.printf("LoRa CNT=%lu\n", static_cast<unsigned long>(currentCounter));
  if (!packetBuilt) {
    fallbackReason = "packet formatting failed; 0 attempts";
    return false;
  }
  Serial.println("========== SEND PACKET ==========");
  Serial.println(packet);
  if (!loraOk) {
    fallbackReason = "LoRa initialization failed; 0 attempts";
    Serial.println(fallbackReason);
    return false;
  }

  NodeTxRadio radio;
  NodeTxClock clock;
  const bool confirmed = runLoRaAttempts(MAX_SEND_ATTEMPTS, [&](unsigned attempt) {
    Serial.print("Send attempt: ");
    Serial.println(attempt);

    const LoraTxResult result = transmitLoRa(radio, clock,
      reinterpret_cast<const uint8_t*>(packet), strlen(packet));
    const char* status = "TX complete (TX_DONE)";
    switch (result) {
      case LoraTxResult::Complete: break;
      case LoraTxResult::BeginFailed: status = "TX beginPacket failed"; break;
      case LoraTxResult::ShortWrite: status = "TX incomplete packet write"; break;
      case LoraTxResult::StartFailed: status = "TX async start failed"; break;
      case LoraTxResult::Timeout: status = "TX timeout (no TX_DONE)"; break;
    }
    Serial.println(status);
    return result;
  }, [&]() { return waitForAck(currentCounter); },
     []() { delay(RETRY_DELAY_MS); });
  if (confirmed) return true;

  Serial.println("PACKET NOT CONFIRMED");
  return false;
}

void goToSleep(uint32_t sleepSeconds) {
  if (sleepSeconds < MIN_SLEEP_SECONDS || sleepSeconds > MAX_SLEEP_SECONDS) {
    sleepSeconds = FALLBACK_SLEEP_SECONDS;
    fallbackReason = "sleep interval outside limits";
  }
  if (fallbackReason) Serial.printf("Fallback sleep: 300 seconds (%s)\n", fallbackReason);

  Serial.print("Going to deep sleep for seconds: ");
  Serial.println(sleepSeconds);

  Serial.flush();

  if (loraOk) {
    LoRa.sleep();
  }

  esp_sleep_enable_timer_wakeup(
    (uint64_t)sleepSeconds * 1000000ULL
  );

  esp_deep_sleep_start();
}

void setup() {
  startupAtMs = millis();
  Serial.begin(115200);
  delay(2000);

  Serial.println();
  Serial.println("SMART DROP ESP32-C3 FIELD NODE");
  Serial.println("Firmware: gateway scheduled sleep + ACK");

  printWakeupReason();

  // Enable the internal entropy source before esp_random; disable before ADC/radio use.
  bootloader_random_enable();
  initializeSession(sessionState, esp_reset_reason() == ESP_RST_DEEPSLEEP, []() { return esp_random(); });
  bootloader_random_disable();
  Serial.printf("Session Q=%lu, next C=%lu\n", (unsigned long)sessionState.sessionId,
                (unsigned long)sessionState.packetCounter);
  initSensors();
  initLoRa();
  sendPacketWithAck();
  goToSleep(nextSleepSeconds);
}

void loop() {}
