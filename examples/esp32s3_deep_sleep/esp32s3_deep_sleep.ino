/*
 * ESP32-S3 DEEP SLEEP example
 * - 30 second baad khud jaagta hai (timer)
 * - ya button dabane pe jaagta hai (GPIO4 <-> GND)
 * - bootCount RTC memory me hai: deep sleep ke baad bhi yaad rehta hai
 *
 * Board: Tools > Board > esp32 > "ESP32S3 Dev Module"
 * USB CDC On Boot: Enabled (agar board ke USB port se Serial dekhna hai)
 */
#include <Arduino.h>
#include <esp_sleep.h>
#include <esp_idf_version.h>
#include <driver/rtc_io.h>

#define BTN_PIN      GPIO_NUM_4          // S3 pe RTC GPIO 0-21 me se koi bhi (0, 3, 45, 46 strapping: mat lo)
#define SLEEP_SEC    30                  // itne second baad timer se jaago

RTC_DATA_ATTR int bootCount = 0;         // RTC memory: deep sleep me bhi bacha rehta hai
int normalVar = 0;                       // normal variable: har jaagne pe 0 ho jaata hai

static const char* wakeReason() {
#if ESP_IDF_VERSION_MAJOR >= 6
  uint32_t c = esp_sleep_get_wakeup_causes();
  if (c & (1u << ESP_SLEEP_WAKEUP_EXT0))  return "button (EXT0)";
  if (c & (1u << ESP_SLEEP_WAKEUP_TIMER)) return "timer";
  return "power ON / reset";
#else
  switch (esp_sleep_get_wakeup_cause()) {
    case ESP_SLEEP_WAKEUP_EXT0:  return "button (EXT0)";
    case ESP_SLEEP_WAKEUP_TIMER: return "timer";
    default:                     return "power ON / reset";
  }
#endif
}

void setup() {
  Serial.begin(115200);
  delay(1500);                           // USB Serial ko judne ka time
  rtc_gpio_deinit(BTN_PIN);              // pichhli sleep ki RTC setting hatao, pin normal GPIO bane

  bootCount++;
  normalVar++;
  Serial.printf("\nBoot #%d  (jaagne ki wajah: %s)\n", bootCount, wakeReason());
  Serial.printf("normalVar = %d (hamesha 1: deep sleep me bhool jaata hai)\n", normalVar);

  // ---- yahan apna kaam karo (sensor padho, data bhejo, ...) ----
  delay(2000);

  // ---- sone ki taiyari ----
  esp_sleep_enable_timer_wakeup((uint64_t)SLEEP_SEC * 1000000ULL);
  esp_sleep_enable_ext0_wakeup(BTN_PIN, 0);     // 0 = LOW pe jaago (button pin ko GND se jodta hai)
  rtc_gpio_pullup_en(BTN_PIN);                  // sleep me bhi pin HIGH rahe
  rtc_gpio_pulldown_dis(BTN_PIN);

  Serial.printf("Deep sleep: %d sec ya button dabao...\n", SLEEP_SEC);
  Serial.flush();
  esp_deep_sleep_start();                       // yahan se aage kuch nahi chalta; jaagne pe setup() dobara
}

void loop() {}
