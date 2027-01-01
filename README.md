# gemini-calculator-with-solar-panel-display

Casio fx-991EX ke andar ESP32-C3. Solar panel ki jagah ek 0.91" OLED (128x32) lagaya hai, aur calculator ka apna keypad ek PCF8575 ke through ESP32 se juda hai.

- **BOOK mode:** microSD card pe rakhi `qa.txt` se sawal-jawab (offline). ON karte hi seedha sawal ki list khulti hai.
- **CALC mode:** offline calculator.
- **AI mode (optional):** WiFi se Gemini se sawal poochho (`USE_GEMINI 1`).
- **Power:** 3.7V LiPo + TP4056 charger. Push button ya TTP223 touch module se ON/OFF (deep sleep).

## Folder

| Folder | Kya hai |
|---|---|
| [`gemini_calculator/`](gemini_calculator/) | Arduino sketch (`gemini_calculator.ino`), wiring pictures, `qa.txt`, aur **poori guide: [`gemini_calculator/README.md`](gemini_calculator/README.md)** |
| [`examples/esp32s3_deep_sleep/`](examples/esp32s3_deep_sleep/) | ESP32-S3 deep sleep ka chhota example (timer ya button se jaagta hai) |

## Jaldi shuru

1. Arduino IDE me `gemini_calculator/gemini_calculator.ino` kholo.
2. Board: **ESP32C3 Dev Module**, USB CDC On Boot: **Enabled**. Gemini wala code (`USE_GEMINI 1`) ho to Partition Scheme: **Huge APP**.
3. Libraries: **Adafruit SSD1306** (Install All) aur **ArduinoJson 7.x**.
4. Code ke top pe **USER SETTINGS** dekho. Sirf SD card wala mode (`USE_GEMINI 0`) me WiFi ya API key ki zaroorat nahi.
5. `qa.txt` ko microSD card ke **root** me rakho (FAT32).

Wiring aur har step ki detail: [`gemini_calculator/README.md`](gemini_calculator/README.md).

> Apni WiFi password ya Gemini API key is repository me commit mat karna: ye public hai.
