// ESP32-only demo: adaptive vs fixed-rate sampling WITHOUT a BME280.
// The sensor readings are SIMULATED in software so you can test the whole
// logic (interval update, deep sleep, RTC memory, CSV output) on the bare board.
// Wiring: nothing — just plug USB into the laptop.
// Libraries: none beyond the standard ESP32 Arduino core.

#include <Arduino.h>
#include <math.h>
#include "esp_sleep.h"

#ifndef ADAPTIVE
#define ADAPTIVE 1                 // 1 = adaptive mode, 0 = fixed-rate mode
#endif

// ---- parameters (same as Table 3.6 of Chapter 3) ----
constexpr uint32_t TS_S   = 10;    // fixed-rate interval (s)
constexpr uint32_t TMIN_S = 10;    // adaptive: minimum interval (s)
constexpr uint32_t TMAX_S = 120;   // adaptive: maximum interval (s)
constexpr uint32_t DT_S   = 10;    // adaptive: step (s)
constexpr float TH_T = 0.3f;       // temperature threshold (deg C)
constexpr float TH_H = 2.0f;       // humidity threshold (%RH)

// ---- state kept in RTC memory while the ESP32 is in deep sleep ----
RTC_DATA_ATTR uint32_t elapsed_s  = 0;     // running time counter (s)
RTC_DATA_ATTR uint32_t interval_s = 0;     // interval used for the current sleep (s)
RTC_DATA_ATTR float    simT = 25.0f;       // simulated temperature (deg C)
RTC_DATA_ATTR float    simH = 60.0f;       // simulated humidity (%RH)
RTC_DATA_ATTR uint32_t sample_n = 0;       // sample counter (drives the scenario)

static void goToSleep() {
  Serial.flush();
  esp_sleep_enable_timer_wakeup((uint64_t)interval_s * 1000000ULL);
  esp_deep_sleep_start();
}

// Interval update (Section 2.2.3 / Figure 3.6): both changes small -> longer, otherwise Tmin.
static uint32_t nextInterval(float t, float h, float prevT, float prevH, bool havePrev) {
#if ADAPTIVE
  if (!havePrev) return TMIN_S;
  bool stable = fabsf(t - prevT) < TH_T && fabsf(h - prevH) < TH_H;
  uint32_t n = stable ? interval_s + DT_S : TMIN_S;
  return n > TMAX_S ? TMAX_S : n;
#else
  (void)t; (void)h; (void)prevT; (void)prevH; (void)havePrev;
  return TS_S;
#endif
}

// Simulated sensor: a slow drift plus a scripted "event" to exercise both branches.
// Scenario: samples 1-10 nearly stable (interval grows), samples 11-12 sudden
// change (interval resets to Tmin), then stable again (interval grows toward Tmax).
static void simulateReading(float& t, float& h) {
  float base = 25.0f + 0.05f * sinf(0.1f * sample_n);          // very slow drift
  float humBase = 60.0f + 0.1f * cosf(0.1f * sample_n);
  if (sample_n >= 11 && sample_n <= 12) {                      // injected disturbance
    base += 1.5f;                                              // > TH_T jump
    humBase += 3.0f;                                           // > TH_H jump
  }
  // tiny pseudo-noise so readings are not identical (deterministic per sample)
  float noise = 0.01f * sinf(7.3f * sample_n);
  t = base + noise;
  h = humBase + noise * 10.0f;
}

void setup() {
  Serial.begin(115200);
  delay(200);
#if ADAPTIVE
  const char *mode = "adaptive";
  const uint32_t firstInterval = TMIN_S;
#else
  const char *mode = "fixed";
  const uint32_t firstInterval = TS_S;
#endif

  bool timerWake = (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER);
  if (timerWake) {
    elapsed_s += interval_s;                 // we just slept for interval_s
  } else {                                   // power-up or reset button: start a new log
    elapsed_s = 0; interval_s = firstInterval; sample_n = 0;
    simT = 25.0f; simH = 60.0f;
    Serial.println("time_s,temp_c,hum_rh,press_hpa,mode,interval_s,source");
  }

  float prevT = simT, prevH = simH;
  bool havePrev = (sample_n > 0);

  simulateReading(simT, simH);              // "read the sensor" (simulated)
  float t = simT, h = simH;
  float p = 1013.25f - 0.02f * sample_n;    // fake pressure, slowly decreasing
  sample_n++;

  interval_s = nextInterval(t, h, prevT, prevH, havePrev);

  Serial.printf("%lu,%.2f,%.2f,%.2f,%s,%lu,SIM\n",
                (unsigned long)elapsed_s, t, h, p, mode,
                (unsigned long)interval_s);  // interval_s = time until the next sample
  goToSleep();
}

void loop() {}   // never reached: the board sleeps in setup()
