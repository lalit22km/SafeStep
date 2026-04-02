/*
 * ============================================================
 *  Fall Detection Device — ESP32 + MPU6050
 * ============================================================
 *  Algorithm (two-phase):
 *    Phase 1 – IMPACT   : total acceleration exceeds IMPACT_THRESHOLD
 *                         for at least IMPACT_DURATION_MS ms
 *    Phase 2 – STILLNESS: after impact, if the device stays still
 *                         (accel magnitude ≈ 1 g) for STILLNESS_DURATION_MS
 *                         a fall is confirmed.
 *
 *  Hardware:
 *    ESP32 Dev Board
 *    MPU6050 (I²C)  SDA → GPIO 21 | SCL → GPIO 22
 *    Buzzer         → GPIO 25  (active-low or PWM)
 *    LED            → GPIO 2   (onboard)
 *    Optional button (cancel alert) → GPIO 0 (BOOT button)
 *
 *  Libraries required (install via Library Manager):
 *    • Adafruit MPU6050
 *    • Adafruit Unified Sensor
 *    • Adafruit BusIO
 * ============================================================
 */

#include <Wire.h>
#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>

// ── Pin definitions ─────────────────────────────────────────
#define PIN_SDA          21
#define PIN_SCL          22
#define PIN_BUZZER       25
#define PIN_LED          2
#define PIN_CANCEL_BTN   0    // BOOT button; active LOW

// ── Tunable thresholds ───────────────────────────────────────
// All acceleration magnitudes in m/s²  (1 g ≈ 9.81 m/s²)
#define IMPACT_THRESHOLD     20.0f   // |a| above this → possible impact
#define IMPACT_DURATION_MS   80      // must exceed threshold for this long
#define STILLNESS_THRESHOLD   3.0f   // |a - g| below this → person is still
#define STILLNESS_DURATION_MS 1500   // must be still for this long
#define ALERT_DURATION_MS    30000   // buzz/LED on for 30 s if unacknowledged
#define SAMPLE_INTERVAL_MS   10      // polling interval (100 Hz)

// ── State machine ────────────────────────────────────────────
enum State {
  STATE_MONITORING,
  STATE_IMPACT_DETECTED,
  STATE_FALL_CONFIRMED,
  STATE_ALERTING
};

// ── Globals ──────────────────────────────────────────────────
Adafruit_MPU6050 mpu;

State    deviceState      = STATE_MONITORING;
uint32_t phaseStartMs     = 0;
uint32_t alertStartMs     = 0;
float    accelMag         = 0.0f;

// ── Forward declarations ─────────────────────────────────────
float    readAccelMag();
void     triggerAlert();
void     cancelAlert(const char* reason);
void     buzzerBeep(uint16_t freq, uint16_t durationMs);
void     printStatus(const char* msg, float mag);

// ============================================================
void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\n=== ESP32 Fall Detector ===");

  // GPIO setup
  pinMode(PIN_LED,         OUTPUT);
  pinMode(PIN_BUZZER,      OUTPUT);
  pinMode(PIN_CANCEL_BTN,  INPUT_PULLUP);
  digitalWrite(PIN_LED,    LOW);
  digitalWrite(PIN_BUZZER, LOW);

  // I²C + MPU6050
  Wire.begin(PIN_SDA, PIN_SCL);

  if (!mpu.begin()) {
    Serial.println("[ERROR] MPU6050 not found. Check wiring.");
    while (true) {
      digitalWrite(PIN_LED, !digitalRead(PIN_LED));
      delay(200);
    }
  }

  // Configure sensor ranges
  mpu.setAccelerometerRange(MPU6050_RANGE_8_G);   // ±8 g — good for falls
  mpu.setGyroRange(MPU6050_RANGE_500_DEG);
  mpu.setFilterBandwidth(MPU6050_BAND_21_HZ);

  Serial.println("[OK] MPU6050 initialised.");
  Serial.printf("     Accel range : ±8 g\n");
  Serial.printf("     Impact thr  : %.1f m/s²\n", IMPACT_THRESHOLD);
  Serial.printf("     Stillness   : %.1f m/s²  for %d ms\n",
                STILLNESS_THRESHOLD, STILLNESS_DURATION_MS);

  buzzerBeep(1000, 150);   // startup beep
  delay(100);
  buzzerBeep(1500, 150);
  Serial.println("[READY] Monitoring for falls...\n");
}

// ============================================================
void loop() {
  uint32_t now = millis();
  accelMag = readAccelMag();

  // ── Cancel button (any state) ──────────────────────────────
  if (digitalRead(PIN_CANCEL_BTN) == LOW) {
    delay(50);   // debounce
    if (digitalRead(PIN_CANCEL_BTN) == LOW) {
      cancelAlert("Button pressed");
      while (digitalRead(PIN_CANCEL_BTN) == LOW) delay(10);
    }
  }

  // ── State machine ──────────────────────────────────────────
  switch (deviceState) {

    // ── Phase 0: normal monitoring ───────────────────────────
    case STATE_MONITORING:
      if (accelMag > IMPACT_THRESHOLD) {
        phaseStartMs = now;
        deviceState  = STATE_IMPACT_DETECTED;
        printStatus("IMPACT START", accelMag);
      }
      break;

    // ── Phase 1: sustained high-G impact ─────────────────────
    case STATE_IMPACT_DETECTED:
      if (accelMag > IMPACT_THRESHOLD) {
        // Still in high-G zone
        if ((now - phaseStartMs) >= IMPACT_DURATION_MS) {
          // Impact confirmed; wait for stillness
          phaseStartMs = now;
          deviceState  = STATE_FALL_CONFIRMED;
          printStatus("IMPACT CONFIRMED — checking stillness", accelMag);
          digitalWrite(PIN_LED, HIGH);   // visual warning
        }
      } else {
        // Spike was too brief — likely a bump, not a fall
        Serial.println("[INFO] Impact too brief, resuming monitoring.");
        deviceState = STATE_MONITORING;
      }
      break;

    // ── Phase 2: post-fall stillness check ───────────────────
    case STATE_FALL_CONFIRMED: {
      // Deviation from 1 g (person lying still after fall)
      float deviation = fabsf(accelMag - 9.81f);
      if (deviation < STILLNESS_THRESHOLD) {
        if ((now - phaseStartMs) >= STILLNESS_DURATION_MS) {
          // Fall confirmed!
          Serial.println("!!! FALL DETECTED — ALERTING !!!");
          triggerAlert();
        }
        // else: still accumulating stillness time, keep waiting
      } else {
        // Person is moving → probably recovered; reset
        Serial.println("[INFO] Motion detected post-impact — person likely OK.");
        printStatus("Cancelling fall check", accelMag);
        digitalWrite(PIN_LED, LOW);
        deviceState = STATE_MONITORING;
      }
      break;
    }

    // ── Alerting ─────────────────────────────────────────────
    case STATE_ALERTING:
      // Pulse buzzer every second
      if ((now / 1000) % 2 == 0) {
        tone(PIN_BUZZER, 2000);
      } else {
        noTone(PIN_BUZZER);
      }
      // Blink LED fast
      digitalWrite(PIN_LED, (now / 250) % 2);

      if ((now - alertStartMs) >= ALERT_DURATION_MS) {
        cancelAlert("Alert timeout");
      }
      break;
  }

  delay(SAMPLE_INTERVAL_MS);
}

// ============================================================
//  Helpers
// ============================================================

/** Read total acceleration magnitude (m/s²). */
float readAccelMag() {
  sensors_event_t a, g, temp;
  mpu.getEvent(&a, &g, &temp);
  float ax = a.acceleration.x;
  float ay = a.acceleration.y;
  float az = a.acceleration.z;
  return sqrtf(ax * ax + ay * ay + az * az);
}

/** Start the alert sequence. */
void triggerAlert() {
  deviceState  = STATE_ALERTING;
  alertStartMs = millis();
  // Three urgent beeps
  for (int i = 0; i < 3; i++) {
    tone(PIN_BUZZER, 2500, 300);
    delay(400);
  }
}

/** Cancel / silence the alert. */
void cancelAlert(const char* reason) {
  noTone(PIN_BUZZER);
  digitalWrite(PIN_LED,    LOW);
  digitalWrite(PIN_BUZZER, LOW);
  deviceState = STATE_MONITORING;
  Serial.printf("[CANCEL] %s\n", reason);
  buzzerBeep(800, 200);   // confirmation beep
}

/** Single tone beep (blocking). */
void buzzerBeep(uint16_t freq, uint16_t durationMs) {
  tone(PIN_BUZZER, freq, durationMs);
  delay(durationMs + 10);
  noTone(PIN_BUZZER);
}

/** Serial status helper. */
void printStatus(const char* msg, float mag) {
  Serial.printf("[%8lu ms] %-40s | |a| = %.2f m/s²\n",
                millis(), msg, mag);
}
