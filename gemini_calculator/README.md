# Gemini Calculator: fx-991EX keypad + ESP32-C3

Casio fx-991EX ki body aur keypad, solar panel ki jagah 0.91" OLED, aur andar ESP32-C3. Keypad se sawal type karo, `=` dabao, Gemini ka jawab OLED pe aayega. Saath me ek offline CALC mode hai jo normal calculation karta hai, aur ek offline BOOK mode jo andar lage microSD card ki `qa.txt` se sawal-jawab dikhata hai. Power ke liye slide switch ki jagah ek push button hai: ek click = OFF, dusra click = ON.

Files:
- `gemini_calculator.ino`: poora code (Arduino IDE)
- **`pcf_c3_oled_wiring.png`: abhi ka step.** OLED lag chuka hai, ab PCF8575 ke sirf 5 naye wire (battery ke bina)
- **`power_display_wiring.png`: battery + ESP32-C3 + OLED + PCF8575 ki wiring.** Har wire ka number aur table. Boards aapki photo jaise bane hain
- `wiring_diagram.png`: purani overview picture (pin ki asli jagah ke liye upar wali image dekho)
- `pcf8575_pin_map.png`: PCF8575 ka har pin, aur uspe kaunsa wire (L1 → P00 ...)
- **`button_sd_wiring.png`: power push button + SD card.** ESP32-C3 ke har pad pe kaunse wire jaayenge
- **`touch_button_wiring.png`: push button ki jagah TTP223 touch module** (VCC, I/O, GND aur pad A/B)
- **`sd_module_wiring.png`: aapke blue SD card module ki photo pe har pin ka wire, aur regulator ki kaunsi taang jodni hai**
- `regulator_bridge.png`: module ke regulator ki taang 2 + 3 kaise jodein aur taang 1 kahan kaatein (bada karke, step by step)
- `sd_adapter_wiring.png`: agar module ki jagah patla microSD → SD adapter ho (contact 9, 1, 2 … 8)
- `sd_card_pins.png`: bina adapter, seedha microSD card ke contacts pe solder karne ki numbering (1-8)
- `qa.txt`: SD card ki sawal-jawab file (8085 question bank, 60 sawal). SD card ke root me rakho
- `c7_fix.png`: neeche wali row (0 . ×10ˣ Ans =) na chale to: V52 / V54 aur multimeter check
- **`wire_points.png`: sabse kaam ki file.** Chip wali side ki photo me 16 via, har ek pe likha hai ki PCF8575 ke kis pin pe wire jaayega
- **`keypad_matrix.png`**: key wali side ki photo. Har key kis Row (R1–R8) aur Column (C1–C8) line pe hai
- `via_map.png`: chip wali side ke saare via ke number (V1–V56) aur test pads (P150–P157)
- `via_sheet.png`: multimeter se khud lines dhundhne ki table (ab zaroorat nahi, `wire_points.png` use karo)
- `keypad_lines_sheet.png`: purana tarika (ab zaroorat nahi)

---

## 1. Saman

**Aapke paas hai:** ESP32-C3 SuperMini, PCF8575 board (blue), 0.91" OLED 128x32 (I2C), 3.7V 1000mAh LiPo, SanDisk 8GB microSD, blue microSD card module (CS SCK MOSI MISO VCC GND), fx-991EX.

**Aur chahiye:**
| Cheez | Kyun |
|---|---|
| **TP4056 Type-C charger module** (protection wala, 6 pad: IN+ IN- B+ B- OUT+ OUT-) | **Zaroori.** ESP32-C3 SuperMini me battery charger nahi hota. Iske bina LiPo charge nahi hogi. |
| **1N5819 / SS14 Schottky diode** | **Zaroori.** Ab koi power switch nahi hai, battery hamesha judi rehti hai. Diode USB lagane pe 5V ko battery me jaane se rokta hai. |
| **Chhota push button** (normal tactile, 2 ya 4 pin) | Power ON/OFF |
| **10k resistor × 1** | Power button ke liye (SD module pe resistors pehle se hain) |
| 30 AWG wire / enamel (magnet) wire 0.1–0.2 mm | Keypad ki lines ke liye (patla wire chahiye) |
| Multimeter (continuity/beep mode), soldering iron, flux, hobby knife, Kapton tape | |

---

## 2. Wiring

Picture: **`power_display_wiring.png`**. Neeche wahi 15 wire hain, same number ke saath. Pin ka naam board pe likhe naam se milao.

Aapke boards pe pins (photo se dekh ke):
- **ESP32-C3 SuperMini** (USB-C left side pe rakho): upar wali line `5V  G  3.3  4  3  2  1  0`, neeche wali line `5  6  7  8  9  10  20  21`
- **OLED**: right side pe upar se neeche `GND  VCC  SCL  SDA`
- **PCF8575**: left side pe `GND  VCC  SDA  SCL  INT`. Upar wali line `GND  VDD  P17…P10`, neeche wali line `GND  VDD  P00…P07`

### Power (battery → ESP32)
| Wire | Kahan se | Kahan tak |
|---|---|---|
| 1 | LiPo **red (+)** | TP4056 **B+** |
| 2 | LiPo **black (−)** | TP4056 **B−** |
| 3 | TP4056 **OUT+** | Diode ki **bina-band** wali side |
| 4 | *(slide switch tha, ab nahi)* | |
| 5 | Diode ki **band** (silver line) wali side | ESP32 **5V** |
| 6 | TP4056 **OUT−** | ESP32 **G** |

- **Charging:** TP4056 ke USB-C se (case me iske liye chhota slot kaat lo).
- **Code upload:** ESP32 ke USB-C se.
- ⚠️ **Diode zaroor lagao.** Switch nahi hai, isliye bina diode ke ESP32 ka USB lagate hi USB ka 5V seedha LiPo me jaayega, jo khatarnaak hai.
- ON/OFF ab push button se hota hai (neeche "Power button" dekho). OFF me ESP32 deep sleep me rehta hai, battery judi rehti hai.
- Battery ko kabhi seedha **3.3** pin pe mat lagana. Battery sirf diode ke through **5V** pin pe.

### ESP32 → PCF8575
| Wire | Kahan se | Kahan tak |
|---|---|---|
| 7 | ESP32 **3.3** | PCF8575 **VCC** (left side) |
| 8 | ESP32 **G** | PCF8575 **GND** (left side) |
| 9 | PCF8575 **VCC** | PCF8575 **VDD** (upar wali line), board ke upar chhota jumper wire |
| 10 | ESP32 **8** (GPIO8) | PCF8575 **SDA** |
| 11 | ESP32 **9** (GPIO9) | PCF8575 **SCL** |

- **Wire 9 zaroori hai.** PCF board pe ek regulator laga hai jo VCC se VDD banata hai, aur wo 3.3V input pe theek se nahi chalta. Isliye VDD ko seedha 3.3V dete hain.
- PCF8575 ka **INT** khaali chhodo.
- PCF8575 ke address pads (A0/A1/A2) mat chhedo (default 0x20). Code 0x20–0x27 khud dhundh leta hai.

### OLED
> OLED ko seedha ESP32 **3.3 / G / 8 / 9** pe lagaya hai? Wo bhi bilkul theek hai, use mat badlo. Tab PCF8575 ke wire `pcf_c3_oled_wiring.png` jaise lagao (ESP32 ke G, 3.3, 8, 9 pad me 2-2 wire). Neeche wala tarika (OLED ki power PCF ke upar wale GND/VDD se) sirf ESP32 ke pad pe wire kam rakhne ke liye hai.

| Wire | Kahan se | Kahan tak |
|---|---|---|
| 12 | PCF8575 **GND** (upar wali line) | OLED **GND** |
| 13 | PCF8575 **VDD** (upar wali line) | OLED **VCC** |
| 14 | ESP32 **8** (GPIO8) | OLED **SDA** |
| 15 | ESP32 **9** (GPIO9) | OLED **SCL** |

- Kuch pads me 2 wire aayenge: ESP32 **G** (6 + 8), ESP32 **8** (10 + 14), ESP32 **9** (11 + 15), PCF **VDD upar wala** (9 + 13). Dono wire ek saath pad me daal ke solder karo.
- OLED aur PCF8575 dono ko **3.3V** hi milta hai (wire 7, 9, 13). 5V kabhi nahi.
- GPIO8 pe board ka blue LED bhi laga hai, isliye I2C chalte waqt wo halka timtimayega. Ye normal hai.

### Battery % (optional)
2 × 100k resistor ho to: TP4056 **OUT+** → 100k → ESP32 **pin 3**, aur ESP32 pin 3 → 100k → ESP32 **G**. Phir code me `#define PIN_BATTERY 3` likho. Status bar me battery % dikhega.

### Power button
Picture: **`button_sd_wiring.png`** (box "GPIO 1" aur panel B).

| Kahan se | Kahan tak |
|---|---|
| Button ki ek taang | ESP32 **1** (GPIO1, upar wali line) |
| Button ki doosri taang | ESP32 **G** |
| 10k resistor (achha hai) | ESP32 **1** ↔ ESP32 **3.3** |

- 4 pin wale button me **tirchhe (diagonal) 2 pin** lo. Multimeter se check: sirf dabane pe beep aaye.
- **Ek click = OFF** (screen pe "Power OFF", phir ESP32 deep sleep). **Dusra click = ON** (calculator fresh boot hota hai, WiFi 2-4 second me judta hai).
- 10 minute tak koi key na dabao to bhi khud OFF ho jaata hai (`AUTO_SLEEP_MS`, 0 = kabhi nahi).
- Button abhi nahi laga to code me `#define PIN_POWER_BTN -1` likho.
- Code me `POWER_BTN_ACTIVE_HIGH`: **0** = ye normal push button, **1** = TTP223 touch module (neeche). v1.6 me default **1** hai, push button lagaya ho to 0 likho.

**Push button ki jagah touch module (TTP223)** — picture `touch_button_wiring.png`:

| Module pin | Kahan tak |
|---|---|
| VCC | ESP32 **3.3** |
| I/O | ESP32 **1** (GPIO1) |
| GND | ESP32 **G** |

- Push button aur uska 10k resistor hata do. Code me `#define POWER_BTN_ACTIVE_HIGH 1`.
- Module ke pad **A aur B khule** rakho. A jodne se LED hamesha jalega (battery khatam), B jodne se toggle mode ho jaata hai aur ye nahi chalega.
- Touch wali side (gola "TOUCH") case ki andar wali deewar se bina gap chipkao: plastic ke paar se chhoone pe chalta hai. Aisi jagah lagao jahan pakadte waqt ungli na rahe.
- Battery jodte waqt pad ko mat chhuo: ON hote hi module khud ko calibrate karta hai.
- OFF (deep sleep) me module sirf kuch µA leta hai.
- OFF me bhi thodi battery lagti hai: SuperMini ka red power LED (~1-2 mA), SD card aur regulator. Lagbhag 2-3 hafte me battery khatam (andaaza). Red LED desolder kar do to kaafi zyada chalega.

### SD card (blue microSD module: CS SCK MOSI MISO VCC GND)
Picture: **`sd_module_wiring.png`** (aapke module ki photo pe pins + regulator) + **`button_sd_wiring.png`** (ESP32 ke pads).

| Module pin | Kahan tak |
|---|---|
| CS | ESP32 **7** |
| SCK | ESP32 **4** |
| MOSI | ESP32 **6** |
| MISO | ESP32 **5** |
| VCC | ESP32 **3.3** (5V nahi) |
| GND | ESP32 **G** |

- Extra 10k resistor / 10µF capacitor **nahi** chahiye: module pe pehle se lage hain.
- Header pins mat lagao, wire seedhe module ke chhedon me solder karo (case me jagah bachegi).

**Regulator wala kaam (zaroori).** Module pe ek AMS1117 regulator hai (3 taang + upar chaudi plate). Ye 5V ko 3.3V banata hai. Hum use 3.3V de rahe hain, to aage sirf ~2.3V jaata hai, aur itne me SD card bharose se nahi chalta. Isliye:
1. Multimeter (beep mode) se taang pehchano: **GND pin** se jo taang beep kare = **1 (GND)**. **VCC pin** se jo beep kare = **3 (IN)**. Beech wali = **2 (OUT)**, upar wali chaudi plate bhi yahi hai. (Photo me ye left se right 1, 2, 3 hain.)
2. **Taang 2 aur 3** ko wire ke chhote tukde se jodo (picture: `regulator_bridge.png`). Ya ESP 3.3 se ek aur wire seedha upar wali chaudi plate pe solder karo: wo bhi same kaam karta hai.
3. **Taang 1** ko cutter/knife se body ke paas kaat do. Ye na karo to bhi card chalega, par OFF (deep sleep) me ye regulator ~5 mA khaata rahega aur battery kuch hi din chalegi.
4. Check: VCC pin ↔ upar wali plate = beep. VCC pin ↔ GND pin = lagatar beep **nahi**.

- Ye kaam kiye bina VCC ko ESP **5V** pe lagana bhi theek nahi: battery pe 5V pad pe ~3.4-3.9V hi hota hai, regulator ke baad ~2.4-2.9V.
- Card FAT32 me format ho aur `qa.txt` root me ho. Card nikalne/daalne se pehle calculator **OFF** karo.
- Code me koi badlav nahi: pins wahi hain (CS 7, SCK 4, MOSI 6, MISO 5).
- Module ki jagah patla microSD → SD adapter (bina chip wala) use karna ho to: `sd_adapter_wiring.png` (us me 4 × 10k + 10µF lagte hain). Seedha microSD card pe: `sd_card_pins.png`.
- SD card nahi lagana to code me `#define PIN_SD_CS -1` likho.

### Keypad → PCF8575
Keypad ki har matrix line ko PCF8575 ke kisi bhi ek pin pe lagao: **P00…P07, P10…P17**. **Order matter nahi karta.** Pehli baar chalane pe KEY SETUP khud seekh leta hai ki kaunsi key kahan hai.

**Aapke PCB (PWB-CY230-CL) ke liye lines photo se nikal li gayi hain.** Keypad ek **8 row × 7 column** matrix hai (49 keys, ON alag). Neeche wale 16 via pe wire lagao (chip wali side, `wire_points.png` me dikhaye hain):

| Line | Via (chip side) | PCF8575 pin | Is line pe keys |
|---|---|---|---|
| R1 | V2 | P00 | SHIFT, ALPHA, ▲, ►, MENU |
| R2 | V3 | P01 | OPTN, CALC, ◄, ▼, ∫, x |
| R3 | V8 | P02 | ■/■, √, x², x■, log, ln |
| R4 | V20 | P03 | (−), °'", x⁻¹, sin, cos, tan |
| R5 | V24 | P04 | STO, ENG, (, ), S⇔D, M+ |
| R6 | V29 | P05 | 7, 8, 9, DEL, AC |
| R7 | V38 | P06 | 4, 5, 6, ×, ÷ |
| R8 | V44 | P07 | 1, 2, 3, +, −, = |
| C1 | V10 | P10 | SHIFT, OPTN, ■/■, (−), STO, 7, 4, 1 |
| C2 | V5 | P11 | ALPHA, CALC, √, °'", ENG (+ shayad 8, 5, 2) |
| C3 | V28 | P12 | ▲, ◄, x², x⁻¹, (, 9 (+ shayad 6, 3) |
| C4 | V14 | P13 | ►, ▼, x■, sin, ) (+ shayad DEL, ×, +) |
| C5 | V11 | P14 | MENU, ∫, log, cos, S⇔D |
| C6 | V17 | P15 | x, ln, tan, M+ |
| C7 | V52 | P16 | 0, ., ×10ˣ, Ans, = |
| C8? | V34 | P17 | AC, ÷, − wali right edge patti (shayad C5 hi hai) |

- "Shayad" wali keys ke chhote carbon tukde PCB ke andar se jude hain, photo me wo jod nahi dikhta. `0 . ×10ˣ Ans` ka row wala hissa bhi andar se R1–R7 me se kisi ek se juda hai. Inke liye alag wire nahi chahiye.
- **C8? (V34)** shayad C5 wali line hi hai. Phir bhi wire laga do. Agar wo same line nikli to firmware boot pe `Same-line wires: P14=P17` dikha ke us extra wire ko khud ignore kar dega.
- **ON** key matrix me nahi hai. Firmware me AC wahi kaam karta hai, isliye ON chhod do (KEY SETUP me 10 second ruko, skip ho jaayegi).
- Ye sab photo se nikala hai, multimeter se nahi. **Confirm karne ka sabse aasan tarika:** wiring ke baad KEY SETUP karo. Saari keys aa gayi to sab sahi hai. Koi key na aaye to neeche "Koi key detect nahi hoti" dekho.

---

## 3. Calculator PCB taiyaar karna

1. **Kholo:** peeche ke screws nikalo, PCB bahar nikalo. Casio ki **LR44 battery nikaal do**.
2. **4 factory wire hatao:** PCB pe `BT+` (P173, red), `BT−` (P172, black), `SP+` (P171, blue), `SP−` (P170, yellow). Ye Casio ki battery aur solar panel ke wire hain. Inhe desolder karke hata do, taaki Casio chip ko power na mile.
3. **Solar panel hatao:** front cover ke andar solar cell chipka hota hai. Dhire se nikaalo. Yahan OLED lagega (neeche "Fitting" dekho).
4. **Keypad ki lines (nets) pehchano.** Aapke PCB ke liye ye kaam ho chuka hai (upar wali table aur `wire_points.png`), seedha step 6 pe jaao. Doosre PCB ke liye: rubber keypad hatao, PCB ki key wali side pe har key ke **2 contact hisse** dikhenge. Multimeter ko continuity (beep) mode pe rakho:
   - Key **7** ke ek hisse pe probe rakho, dusre probe se baaki sab keys ke hisse chhuo. Jahan-jahan beep aaye, wo sab **Line 1** hai. Marker se nishaan lagao ya kagaz pe note karo.
   - Key **7** ke dusre hisse se yahi karo: **Line 2**.
   - Koi bhi bina-nishaan wala hissa lo aur repeat karo, jab tak har key ke dono hisse kisi line me na aa jaayein.
   - Lagbhag **14 lines** milni chahiye (shayad 7 + 7). **16 se zyada mili to ruk jaao.** PCF8575 me sirf 16 pin hain.
   - Tip: ek row ki keys (jaise 7 8 9 DEL AC) ka aksar ek hissa common hota hai, aur ek column ki keys ka dusra.
   - ON key alag ho sakti hai. Uski lines extra hon aur pin bache hon to laga do, warna chhod do.
5. **Solder point dhundho:** har line ke liye PCB ki chip wali side pe ek point lo: key ke paas ka via (chhota chhed), golden test pad (P150–P157), ya trace pe solder mask halka khurach ke copper. Multimeter se confirm karo ki point usi line ka hai.
6. **Wire lagao:** har line se ek patla wire PCF8575 ke ek free pin tak. Ek line = ek pin.
7. **Short check:** bina key dabaye kisi bhi do PCF8575 pins ke beech beep nahi aana chahiye. (Sirf P14 aur P17 ke beech beep aaye to theek hai: C8? shayad C5 hi hai.)

### Casio chip (U101, kala gol blob) ka issue
Casio ki apni chip abhi bhi keypad ki lines se judi hai. Battery hata dene ke baad aksar ye problem nahi karti, isliye **pehle test karo:**

- Code upload karo → `SHIFT + MENU` → `1` (Key test).
- **Sab theek hai agar:** bina dabaye koi key detect nahi hoti, har key ek alag aur stable code deti hai, aur boot pe "Stuck-low lines" message nahi aata.
- **Agar problem hai** (ghost keys, stuck lines, ya keys random aayein): chip ko isolate karna padega. Har line ki jo trace chip ke white circle ke andar jaa rahi hai, use **circle ke bilkul paas** hobby knife se kaat do, aur multimeter se check karo ki sach me kat gayi. Ye irreversible hai: Casio ka original calculator function hamesha ke liye khatam ho jaayega.

---

## 4. Software (Arduino IDE)

1. **Board package:** File → Preferences → *Additional Boards Manager URLs* me ye daalo:
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
   Phir Tools → Board → Boards Manager → **"esp32" by Espressif** install karo.
2. **Libraries** (Tools → Manage Libraries):
   - **Adafruit SSD1306** ("Install All" dabao, GFX + BusIO bhi aa jaayenge)
   - **ArduinoJson** by Benoit Blanchon (7.x)
3. **Tools menu settings:**
   - Board: **ESP32C3 Dev Module**
   - USB CDC On Boot: **Enabled**
   - Partition Scheme: **Huge APP (3MB No OTA/1MB SPIFFS)**. Gemini wala code (`USE_GEMINI 1`) ~1.34 MB ka hai, default partition me fit nahi hoga. Sirf SD wala (`USE_GEMINI 0`) ~0.57 MB, kisi bhi partition me chalega.
4. **Gemini API key:** https://aistudio.google.com/apikey pe free key banao.
5. Code ke top pe **USER SETTINGS** bharo: WiFi naam/password (2 network: ghar + hotspot), aur `GEMINI_API_KEY`.
   - **Sirf SD card (bina Gemini):** `#define USE_GEMINI 0` (abhi yahi default hai). Tab WiFi aur Gemini bilkul band rehte hain, WiFi/API key bharne ki zaroorat nahi, aur battery kaafi zyada chalti hai. MENU sirf BOOK ↔ CALC badalta hai. Code ~0.57 MB ka ho jaata hai.
   - **ON karte hi seedha sawal ki list:** `#define START_IN_BOOK 1` (default). Gemini wapas chahiye to `USE_GEMINI 1` likho aur WiFi/API key bharo.
6. Upload karo. Upload na ho to **BOOT** button daba ke rakho, **RESET** dabao-chhodo, phir BOOT chhodo.
   - Calculator OFF (deep sleep) me ho to USB port dikhta hi nahi. Pehle power button dabao, ya BOOT + RESET wala tarika.

> Mera test: code ESP32 core 4.0.0 + ArduinoJson 7.4.3 + Adafruit SSD1306 2.5.18 ke saath bina warning compile hota hai. Calculator engine, keypad scanner aur SD card ka search (asli qa.txt ke saath) computer pe test kiya hai. Asli hardware pe main test nahi kar saka (power button / deep sleep bhi nahi). Core 3.x ke liye bhi code likha hai, par compile sirf 4.0.0 pe kiya hai.

### Keypad ke bina pehla test
Sirf ESP32 + OLED jod ke Serial Monitor kholo (115200, "Newline"). Koi sawal likho aur Enter dabao. Jawab Serial aur OLED dono pe aayega. Isse WiFi aur API key pehle hi check ho jaati hai.

---

## 5. Pehli baar: KEY SETUP
Pehli baar chalane pe (ya power ON karte waqt koi key daba ke rakho) screen pe ek-ek key ka naam aayega, jaise `Press: SHIFT`. Wahi key dabao.
- Shuru ki screen (`Any key = start`) pe 15 second tak koi key na dabao to poora KEY SETUP skip ho jaata hai. Keypad ke wire abhi nahi lage hon tab ye kaam aata hai. Agli baar power ON pe phir se aayega.
- Koi key 10 second na dabao to wo **skip** ho jaati hai.
- Galat key dab gayi? **Pichhli wali key dobara dabao** to ek step peeche chale jaoge.
- Baad me dobara karna ho: `SHIFT + MENU` → `2`.

---

## 6. Kaise use karein

| Key | Kaam |
|---|---|
| `MENU` | AI mode (Gemini) → CALC mode (offline calculator) → BOOK mode (SD card ki qa.txt) → AI ... |
| `ALPHA` | 123 → abc → ABC (typing mode badlo) |
| Number keys (abc mode me) | Phone jaisa multi-tap: 2=abc, 3=def, 4=ghi, 5=jkl, 6=mno, 7=pqrs, 8=tuv, 9=wxyz, **0=space**, 1=`.,?!'-:` |
| `SHIFT` + number (abc mode me) | Seedha digit |
| `=` | AI mode: Gemini se poochho. CALC mode: answer nikalo. BOOK mode: qa.txt me dhoondho |
| `DEL` | Backspace (jawab dikh raha ho to sawal wapas edit karo) |
| `AC` / `ON` | Sab clear |
| `◄ ►` | Cursor move karo |
| `▲ ▼` | Jawab scroll karo. Input ki pehli line pe `▲` dabao to pichhla jawab dikhega |
| `►` (jawab screen pe) | Page down |
| `OPTN` | Naya chat (follow-up memory clear) |
| `SHIFT + OPTN` | Pichhla jawab dobara dekho |
| `SHIFT + MENU` | Setup: 1 Key test, 2 Remap keys, 3 WiFi info, 4 DEG/RAD, 5 New chat, 6 SD card dobara load |
| `SHIFT + AC` | Sirf screen off (koi bhi key dabao to wapas on) |
| **Power button** | Ek click = poora OFF (deep sleep). Dusra click = ON |

**BOOK mode (offline, SD card):**
- `MENU` dabate raho jab tak status bar me `BOOK` na aaye. Right side me `60Q` = qa.txt me 60 sawal mile. `noSD` = card ya file nahi mili.
- **Number se:** `1.3` type karo, `=` dabao. Seedha Unit 1 ka 3rd sawal khulega.
- **Shabd se:** `ALPHA` dabao, `8255 mode` ya `interrupt priority` jaise 1-2 shabd likho, `=` dabao. Milte-julte sawal ki list aayegi, sabse achha upar.
- **List:** `▲ ▼` chuno, `◄ ►` 3-3 aage/peeche, `=` kholo, `DEL` wapas.
- **Kuch na likh ke `=`**: saare sawal ki list.
- **Jawab:** `▲ ▼` scroll, `►` page down. `DEL` ya `◄` = wapas list pe.
- AI mode me WiFi na mile to calculator khud qa.txt me dhoondh ke jawab dikhata hai (upar likha aata hai `No WiFi: qa.txt se`).
- `qa.txt` badli? Calculator OFF karo, card module se nikaal ke phone/computer me file badlo, card wapas daalo, ON karo. Card ON me daala ho to `SHIFT+MENU → 6` card ko dobara padhta hai.
- Serial Monitor se test: BOOK mode me `1.3` ya `delay` bhejo. List aaye to number bhejo (jaise `2`) us sawal ko kholne ke liye.

**Follow-up:** jawab ke baad seedha agla sawal type karo ("explain step 2"). Pichhle 3 sawal-jawab Gemini ko yaad rehte hain. Status bar me `c2` jaisa dikhega.

**Math keys kya type karti hain** (normal / SHIFT ke baad):
`sin(`/`asin(`, `cos(`/`acos(`, `tan(`/`atan(`, `log(`/`10^`, `ln(`/`e^`, `√`=`sqrt(`/`cbrt(`, `x²`=`^2`/`^3`, `x^n`=`^`/`^(1/`, `x⁻¹`=`^-1`/`!`, `×10ˣ`=`E`/`pi`, `Ans`=`Ans`/`e`, `x`=`x`/`y`, `CALC`=`=`/`solve `, `∫`=`integral `/`d/dx `, `(`/`%`, `)`/`,`, `S⇔D`=`<`/`>`, `M+`=`abs(`/`|`, `STO`=`?`/`:`, `ENG`=`,`/`;`, `°'"`=` deg`/` rad`

**CALC mode** me `+ − × ÷ ^ ! %`, brackets, `sin cos tan asin acos atan sqrt cbrt log ln abs`, `log(2,8)`, `pi`, `e`, `Ans` chalte hain. Default DEG hai. Result ke baad operator dabao to `Ans` se aage chalega (Casio jaisa).

---

## 7. Fitting tips
- **OLED:** 0.91" module ka glass ~30 mm ka hai, solar panel ki window me fit ho jaana chahiye. Header pins nikaal ke 4 patle wire seedhe solder karo, peeche Kapton tape lagao, aur glass ko window ke peeche double-sided tape ya thode hot glue se chipkao.
- **Battery** 34×50×4 mm ki hai. Pehle check karo ki case band hota hai ya nahi. Jagah kam pade to patli LiPo (jaise 302030 ya 402030) lo.
- Casio ka LCD chahe to wahi rehne do (blank dikhega), ya nikaal ke wahan battery aur boards ke liye jagah bana lo.
- Sab boards ke peeche Kapton tape lagao, taaki kuch short na ho.
- SuperMini ka red power LED hamesha jalta hai (~1–2 mA), OFF (deep sleep) me bhi. Battery bachani ho to use desolder kar do.
- Power button ko case me aisi jagah lagao jahan galti se na dabe.

---

## 8. Troubleshooting

| Problem | Hal |
|---|---|
| OLED pe kuch nahi | SDA/SCL ulta to nahi? VCC 3V3 pe hai? Serial Monitor me `[oled] NOT FOUND` aa raha hai? |
| OLED kaala rehta hai, BOOT dabane pe ulta text + random dots | OLED reset ho gaya tha (power ki dip ya dheela joint). Naya code har 2 sec me OLED ko khud theek kar deta hai. BOOT button running me mat dabao: wo GPIO9 = SCL hai. Power wale wire (battery, diode, 5V, G, 3.3) mote wire se lagao, patle enamel wire se nahi. OLED ke GND/VCC joint check karo |
| "PCF8575 not found" | SDA=GPIO8, SCL=GPIO9, VCC/VDD = 3V3, GND check karo |
| "Stuck-low lines: P03..." | Wo line GND se ya Casio chip se lagi hai. Wiring check karo, ya chip isolate karo (section 3) |
| "Same-line wires: P14=P17" | Do wire ek hi line pe lage hain. Dusra wire ignore ho gaya, sab chalega. (C8?/V34 ke saath aisa hona normal hai) |
| Koi key detect nahi hoti (baaki chalti hain) | `keypad_matrix.png` me us key ki R aur C line dekho. Multimeter beep mode: ek probe us line ke via pe (chip side), dusra us key ke pad ke dono hisson pe (key side, carbon bhi conduct karta hai). Jis hisse pe beep na aaye, us hisse ke paas wale via pe P17 wala wire shift karke dekho |
| Neeche wali row (0 . ×10ˣ Ans =) ki koi key nahi chalti | Ye saari C7 line (P16) pe hain. `c7_fix.png` dekho: V52 ka joint check karo, ya P16 wala wire V54 pe lagao |
| Boot pe hamesha ek line ignore hoti hai | Power ON karte waqt koi key dabi to nahi thi? Boot ke time keypad ko mat chhuo |
| Key dabane pe kuch nahi / galat key | `SHIFT+MENU → 1` (Key test) chalao, phir `SHIFT+MENU → 2` se remap karo |
| WiFi connect nahi hota | SSID/password check karo. **2.4 GHz** WiFi chahiye (5 GHz nahi chalega). `WIFI_LOW_TX_POWER 1` hi rakho |
| `HTTP 400/403` | API key galat hai |
| `HTTP 404` | Model naam badlo (`GEMINI_MODEL`). AI Studio me current naam dekho |
| `HTTP 429` | Free limit khatam. 1 minute baad try karo |
| Upload fail | BOOT daba ke RESET dabao. USB cable data wali honi chahiye |
| Battery jaldi khatam | ON rehne pe (WiFi ke saath) ~1000 mAh kai ghante chalti hai. Kaam na ho to power button se OFF karo. OFF me bhi khatam ho rahi ho to red power LED desolder karo |
| `[sd] card NOT found` / status bar me `noSD` | Serial me `Test (CMD0) reply` dekho: **0x01** = card jawab deta hai, wiring theek, bas card ko computer pe FAT32 me format karo. **0xFF** = card chup: neeche wali cheezein check karo. **0x00** = MISO wire G se chhoo raha hai. SD wiring (CS=7, SCK=4, MOSI=6, MISO=5, VCC=3.3, GND=G) check karo. Module ki regulator taang 2 + 3 judi hain? Regulator ki upar wali chaudi plate pe ~3.3V aana chahiye (~2.3V aaye to taang 2 + 3 theek se nahi judi). Card FAT32 me format hona chahiye. |
| `SD ok, qa.txt nahi` | File SD card ke **root** me honi chahiye (Download jaise folder me nahi), naam bilkul `qa.txt` (`qa.txt.txt` nahi). v1.4 se Serial me card ki list aati hai (`[sd] Card ke root me ye hai:`), aur `qa...txt` naam ki file root me ya kisi folder me ho to code use khud dhoondh leta hai. List me file na dikhe = file is card pe nahi, phone ki internal memory me hai |
| BOOK me jawab adhoora | `qa.txt` me jawab ke beech khaali line hai. Khaali line = jawab khatam. Beech ki khaali line hata do |
| Button dabane pe OFF nahi hota | Serial dekho (v1.3+). Boot pe `[power] button GPIO1 = HIGH` aana chahiye, aur dabane pe `[power] button DABA`. **Kuch nahi aata** = button GPIO1/G tak nahi pahuncha: galat pad (0 ya 2 pe to nahi?), dheela joint, ya 4-pin button me galat 2 pin. **`hamesha LOW`** = GPIO1 G se juda hai: 4-pin me tirchhe (diagonal) pin lo, 10k GPIO1 se **3.3** pe ho (G pe nahi). Multimeter: GPIO1 pad pe 3.3V, dabane pe 0V |
| OFF ke baad ON nahi hota | Button dabao aur 1 second rakho. Phir bhi nahi to SuperMini ka RST button dabao. Battery khatam to nahi? (TP4056 se charge karo) |
| Apne aap ON/OFF hota hai | Button ke wire lambe hain to GPIO1 → 10k → 3.3 wala resistor zaroor lagao |
