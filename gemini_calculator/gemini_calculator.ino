/*
 * =====================================================================
 *   GEMINI CALCULATOR  v1.6
 *   Casio fx-991EX keypad + ESP32-C3 SuperMini + PCF8575 + 0.91" OLED
 *   + microSD card (offline sawal-jawab, qa.txt) + power push button
 * =====================================================================
 *  Libraries (Arduino IDE > Tools > Manage Libraries):
 *     1. "Adafruit SSD1306"  (asks to install Adafruit GFX + BusIO -> Install All)
 *     2. "ArduinoJson" by Benoit Blanchon (version 7.x)
 *  Board package : "esp32" by Espressif (Boards Manager), version 3.x ya 4.x
 *  Board         : Tools > Board > esp32 > "ESP32C3 Dev Module"
 *  USB CDC On Boot: "Enabled"   (warna Serial Monitor me kuch nahi dikhega)
 *  Partition Scheme: "Huge APP (3MB No OTA/1MB SPIFFS)"  (code ~1.34 MB hai)
 *  Wiring: power_display_wiring.png + wire_points.png + button_sd_wiring.png
 *          + sd_module_wiring.png (README dekho)
 *
 *  Sirf neeche "USER SETTINGS" bharo, upload karo.
 *  Pehli baar chalane par KEY SETUP aayega: screen pe jo key ka naam
 *  aaye, wo key dabao. Isse wiring ka order matter nahi karta.
 * =====================================================================
 */

#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <SPI.h>
#include <SD.h>
#include <esp_sleep.h>
#include <esp_idf_version.h>
#include <driver/gpio.h>
#include <algorithm>
#include <numeric>
#include <string>
#include <vector>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <cctype>
#include <strings.h>

// ========================== USER SETTINGS ==========================
struct WifiNet { const char* ssid; const char* pass; };
static const WifiNet WIFI_NETS[] = {
  { "YOUR_WIFI_NAME",    "YOUR_WIFI_PASSWORD"    },   // ghar ka WiFi
  { "YOUR_HOTSPOT_NAME", "YOUR_HOTSPOT_PASSWORD" },   // phone hotspot (na ho to "" chhod do)
};

// Free key: https://aistudio.google.com/apikey
static const char* GEMINI_API_KEY = "PASTE_YOUR_GEMINI_API_KEY_HERE";
// "gemini-flash-latest" hamesha latest Flash model pe point karta hai.
// HTTP 404 aaye to AI Studio me jo model naam dikhe wo yahan likho.
static const char* GEMINI_MODEL   = "gemini-flash-latest";

// 1 = Gemini (WiFi) chalu.  0 = Gemini aur WiFi bilkul band: sirf SD card (BOOK) + CALC.
//     0 pe WiFi naam/password/API key bharne ki zaroorat nahi, aur battery kaafi zyada chalti hai.
#define USE_GEMINI         0
// 1 = ON karte hi seedha SD card ke saare sawal ki list khule (BOOK mode).
#define START_IN_BOOK      1
#define APP_TITLE          (USE_GEMINI ? " GEMINI CALCULATOR" : "   SD CALCULATOR")

#define PIN_SDA            8       // OLED SDA + PCF8575 SDA
#define PIN_SCL            9       // OLED SCL + PCF8575 SCL
#define PIN_BATTERY       -1       // -1 = off. 2x100k divider lagao to 3 likho (GPIO3)
#define WIFI_LOW_TX_POWER  1       // SuperMini boards pe WiFi connect issue ka fix (1 rakho)
#define SCREEN_OFF_MS      120000  // itni der koi key nahi -> screen off

// Power button: ek click/touch = OFF (deep sleep), dusra = ON.
// Button abhi nahi laga to -1 likho (warna AUTO_SLEEP ke baad sirf RST button se jaagega).
#define PIN_POWER_BTN      1
// 1 = TTP223 touch module (VCC->3.3, GND->G, I/O->GPIO1; touch pe I/O HIGH, pad A aur B khule).
// 0 = normal push button (GPIO1 <-> G, dabane pe LOW).
#define POWER_BTN_ACTIVE_HIGH 1
#define AUTO_SLEEP_MS      600000  // itni der (10 min) koi key nahi -> khud OFF. 0 = kabhi nahi

// microSD module (CS SCK MOSI MISO VCC GND): VCC -> 3.3, GND -> G.
// Module ke regulator ki taang 2+3 jodni hain (sd_module_wiring.png).
// SD nahi laga to PIN_SD_CS -1 likho.
#define PIN_SD_CS          7
#define PIN_SD_SCK         4
#define PIN_SD_MOSI        6
#define PIN_SD_MISO        5
static const char* QA_FILE = "/qa.txt";    // SD card ke root me (kisi folder ke andar nahi)
#define TAP_TIMEOUT_MS     900     // letter multi-tap ka time
#define MAX_CHAT_TURNS     3       // follow-up ke liye pichhle kitne sawal-jawab yaad rahein
// ===================================================================

static const char* SYSTEM_PROMPT =
  "You are the brain of a tiny pocket calculator. Its screen shows only 21 characters x 4 lines "
  "of plain ASCII text, and the user types on a calculator keypad, so questions can be short or "
  "have typos. Rules: "
  "1) Be brief: under 50 words unless the user asks for detail or steps. "
  "2) Plain text only: no markdown, no LaTeX, no emojis, no tables. "
  "3) Write math in calculator style, e.g. 3x^2+2x-1, sqrt(5), pi, (a+b)/c, 2.5E-3. "
  "4) For calculations show at most 3 short steps, then a final line 'Ans: <result>'. "
  "5) If the user writes Hindi or Hinglish, reply in Hinglish using English letters only, "
  "never Devanagari script.";

// ===================================================================
//  PART A: PURE LOGIC (no hardware) - text cleanup, word wrap, calc
// ===================================================================
// <<LOGIC_BEGIN>>
namespace logic {

static void replaceAll(std::string& s, const char* from, const char* to) {
  size_t fl = strlen(from), tl = strlen(to);
  if (!fl) return;
  size_t pos = 0;
  while ((pos = s.find(from, pos, fl)) != std::string::npos) {
    s.replace(pos, fl, to, tl);
    pos += tl;
  }
}

// Unicode -> ASCII for symbols Gemini likes to use. nullptr = drop it.
static const char* mapCodepoint(uint32_t cp) {
  switch (cp) {
    case 0x00A0: case 0x2002: case 0x2003: case 0x2009: case 0x202F: return " ";
    case 0x00D7: return "x";
    case 0x00F7: case 0x2215: return "/";
    case 0x2212: case 0x2010: case 0x2011: case 0x2013: case 0x2014: return "-";
    case 0x2018: case 0x2019: case 0x2032: return "'";
    case 0x201C: case 0x201D: case 0x2033: return "\"";
    case 0x2026: return "...";
    case 0x2022: case 0x25CF: case 0x25AA: return "-";
    case 0x00B7: case 0x22C5: case 0x2219: return "*";
    case 0x00B0: return " deg";
    case 0x221A: return "sqrt";
    case 0x221B: return "cbrt";
    case 0x03C0: return "pi";
    case 0x2248: return "~";
    case 0x2260: return "!=";
    case 0x2264: return "<=";
    case 0x2265: return ">=";
    case 0x00B1: return "+/-";
    case 0x221E: return "inf";
    case 0x2192: case 0x27F6: return "->";
    case 0x21D2: return "=>";
    case 0x2190: return "<-";
    case 0x2194: case 0x21D4: return "<=>";
    case 0x00BD: return "1/2";
    case 0x00BC: return "1/4";
    case 0x00BE: return "3/4";
    case 0x2153: return "1/3";
    case 0x2154: return "2/3";
    case 0x03B8: return "theta";
    case 0x03B1: return "alpha";
    case 0x03B2: return "beta";
    case 0x03B3: return "gamma";
    case 0x0394: case 0x03B4: return "delta";
    case 0x03BB: return "lambda";
    case 0x03BC: return "u";
    case 0x03C9: return "w";
    case 0x03A9: return "ohm";
    case 0x03C3: return "sigma";
    case 0x03A3: case 0x2211: return "sum";
    case 0x222B: return "integral";
    case 0x2202: return "d";
    case 0x2208: return " in ";
    case 0x2234: return "so";
    case 0x20B9: return "Rs";
    case 0x2713: case 0x2714: return "ok";
  }
  return nullptr;
}

static int superscriptChar(uint32_t cp) {
  switch (cp) {
    case 0x2070: return '0';
    case 0x00B9: return '1';
    case 0x00B2: return '2';
    case 0x00B3: return '3';
    case 0x207A: return '+';
    case 0x207B: return '-';
    case 0x207F: return 'n';
  }
  if (cp >= 0x2074 && cp <= 0x2079) return '0' + (int)(cp - 0x2070);
  return 0;
}

// Gemini ka UTF-8 / markdown jawab -> OLED ke liye saaf ASCII text.
// markdown = false (qa.txt): sirf Unicode -> ASCII + extra spaces hatao, baaki text waisa hi.
std::string cleanForScreen(const std::string& in, bool markdown = true) {
  std::string out;
  out.reserve(in.size());
  const unsigned char* s = (const unsigned char*)in.data();
  size_t n = in.size(), i = 0;
  bool prevSup = false;
  while (i < n) {
    uint32_t cp;
    unsigned char c = s[i];
    if (c < 0x80) { cp = c; i += 1; }
    else if ((c & 0xE0) == 0xC0 && i + 1 < n) { cp = ((c & 0x1Fu) << 6) | (s[i+1] & 0x3Fu); i += 2; }
    else if ((c & 0xF0) == 0xE0 && i + 2 < n) { cp = ((c & 0x0Fu) << 12) | ((s[i+1] & 0x3Fu) << 6) | (s[i+2] & 0x3Fu); i += 3; }
    else if ((c & 0xF8) == 0xF0 && i + 3 < n) { cp = ((c & 0x07u) << 18) | ((s[i+1] & 0x3Fu) << 12) | ((s[i+2] & 0x3Fu) << 6) | (s[i+3] & 0x3Fu); i += 4; }
    else { i += 1; continue; }

    int sup = superscriptChar(cp);
    if (sup) { if (!prevSup) out += '^'; out += (char)sup; prevSup = true; continue; }
    prevSup = false;
    if (cp >= 0x2080 && cp <= 0x2089) { out += (char)('0' + (cp - 0x2080)); continue; }   // subscripts
    if (cp == '\t') { out += ' '; continue; }
    if (cp == '\n' || (cp >= 32 && cp < 127)) { out += (char)cp; continue; }
    if (cp < 128) continue;                     // other control chars (\r etc.)
    const char* m = mapCodepoint(cp);
    if (m) out += m;                            // unknown (emoji, Devanagari...) -> dropped
  }

  static const char* const REPL[][2] = {
    {"^\\circ", " deg"}, {"\\circ", " deg"}, {"\\times", "x"}, {"\\cdot", "*"}, {"\\div", "/"},
    {"\\left", ""}, {"\\right", ""}, {"\\leq", "<="}, {"\\geq", ">="}, {"\\le", "<="}, {"\\ge", ">="},
    {"\\neq", "!="}, {"\\approx", "~"}, {"\\infty", "inf"}, {"\\pi", "pi"}, {"\\theta", "theta"},
    {"\\sqrt", "sqrt"}, {"\\frac", "frac"}, {"\\text", ""}, {"\\(", ""}, {"\\)", ""},
    {"\\[", ""}, {"\\]", ""}, {"**", ""}, {"__", ""}, {"`", ""}, {"$", ""}, {"\\", ""},
  };
  if (markdown) for (const auto& r : REPL) replaceAll(out, r[0], r[1]);
  while (out.find("  ") != std::string::npos) replaceAll(out, "  ", " ");

  // line by line: trim, drop markdown headers, "* item" -> "- item", drop blank lines
  std::string res;
  size_t start = 0;
  while (start <= out.size()) {
    size_t nl = out.find('\n', start);
    if (nl == std::string::npos) nl = out.size();
    std::string line = out.substr(start, nl - start);
    size_t h = 0;
    while (h < line.size() && (line[h] == ' ' || (markdown && line[h] == '#'))) h++;
    line = line.substr(h);
    while (!line.empty() && line.back() == ' ') line.pop_back();
    if (markdown && line.size() >= 2 && (line[0] == '*' || line[0] == '+') && line[1] == ' ') line[0] = '-';
    if (!line.empty()) {
      if (!res.empty()) res += '\n';
      res += line;
    }
    start = nl + 1;
  }
  return res;
}

// Word-wrap text into lines of max `width` chars (keeps '\n' as line breaks)
std::vector<std::string> wrapText(const std::string& text, size_t width) {
  std::vector<std::string> lines;
  size_t start = 0;
  while (true) {
    size_t nl = text.find('\n', start);
    std::string para = text.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
    while (!para.empty() && para.back() == ' ') para.pop_back();
    while (para.size() > width) {
      size_t cut = para.rfind(' ', width);
      if (cut == std::string::npos || cut == 0) {
        lines.push_back(para.substr(0, width));
        para = para.substr(width);
      } else {
        lines.push_back(para.substr(0, cut));
        para = para.substr(cut + 1);
      }
      size_t f = para.find_first_not_of(' ');
      para = (f == std::string::npos) ? std::string() : para.substr(f);
    }
    if (!para.empty()) lines.push_back(para);
    if (nl == std::string::npos) break;
    start = nl + 1;
  }
  if (lines.empty()) lines.push_back("");
  return lines;
}

// 1234.5 -> "1234.5", 1e20 -> "1E20", NaN -> "Math ERROR"
std::string formatNumber(double v) {
  if (std::isnan(v) || std::isinf(v)) return "Math ERROR";
  if (v == 0) return "0";
  char buf[40];
  snprintf(buf, sizeof buf, "%.10g", v);
  std::string s = buf;
  size_t e = s.find('e');
  if (e != std::string::npos) {
    int ex = atoi(s.c_str() + e + 1);
    s = s.substr(0, e) + "E" + std::to_string(ex);
  }
  return s;
}

// Small scientific-calculator engine (CALC mode, works offline)
//   + - * /  ^  !  %  ( )  implicit multiply (2pi, 3sin(30), 2(4))
//   sin cos tan asin acos atan sqrt cbrt log ln abs exp  log(base,x)
//   pi  e  Ans  2.5E-3
class Evaluator {
 public:
  bool degrees = true;
  double ans = 0;

  bool eval(const std::string& expr, double& out, std::string& err) {
    s_ = expr.c_str(); p_ = 0; err_ = false;
    skip();
    if (s_[p_] == '\0') { err = "Syntax ERROR"; return false; }
    double v = parseExpr();
    skip();
    if (s_[p_] != '\0') err_ = true;
    if (err_) { err = "Syntax ERROR"; return false; }
    if (std::isnan(v) || std::isinf(v)) { err = "Math ERROR"; return false; }
    out = v;
    return true;
  }

 private:
  const char* s_ = "";
  size_t p_ = 0;
  bool err_ = false;

  void skip() { while (s_[p_] == ' ') p_++; }
  bool eat(char c) { skip(); if (s_[p_] == c) { p_++; return true; } return false; }
  bool startsFactor() {
    skip();
    char c = s_[p_];
    return isdigit((unsigned char)c) || c == '.' || c == '(' || isalpha((unsigned char)c);
  }
  void closeParen() {            // missing ')' at the very end is allowed (auto-close)
    if (!eat(')')) { skip(); if (s_[p_] != '\0') err_ = true; }
  }

  double parseExpr() {
    double v = parseTerm();
    while (!err_) {
      if (eat('+')) v += parseTerm();
      else if (eat('-')) v -= parseTerm();
      else break;
    }
    return v;
  }
  double parseTerm() {
    double v = parseImplicit();
    while (!err_) {
      if (eat('*')) v *= parseImplicit();
      else if (eat('/')) v /= parseImplicit();
      else break;
    }
    return v;
  }
  // implicit multiplication binds tighter than * and /  (1/2pi = 1/(2*pi), like Casio)
  double parseImplicit() {
    double v = parseUnary();
    while (!err_ && startsFactor()) v *= parsePower();
    return v;
  }
  double parseUnary() {
    if (eat('-')) return -parseUnary();
    if (eat('+')) return parseUnary();
    return parsePower();
  }
  double parsePower() {
    double b = parsePostfix();
    if (eat('^')) return pow(b, parseUnary());      // right-assoc, allows 2^-1
    return b;
  }
  double parsePostfix() {
    double v = parsePrimary();
    while (!err_) {
      if (eat('!')) v = factorial(v);
      else if (eat('%')) v /= 100.0;
      else break;
    }
    return v;
  }
  double parsePrimary() {
    skip();
    char c = s_[p_];
    if (c == '(') { p_++; double v = parseExpr(); closeParen(); return v; }
    if (isdigit((unsigned char)c) || c == '.') return parseNumber();
    if (c == 'E') {                                  // "E3" = 1E3
      char d = s_[p_ + 1];
      if (isdigit((unsigned char)d) || ((d == '-' || d == '+') && isdigit((unsigned char)s_[p_ + 2])))
        return parseNumber();
    }
    if (isalpha((unsigned char)c)) return parseIdent();
    err_ = true;
    return NAN;
  }
  double parseNumber() {
    char buf[48];
    size_t n = 0;
    int dots = 0;
    while ((isdigit((unsigned char)s_[p_]) || s_[p_] == '.') && n < 40) {
      if (s_[p_] == '.') dots++;
      buf[n++] = s_[p_++];
    }
    if (s_[p_] == 'E') {
      size_t q = p_ + 1;
      if (s_[q] == '+' || s_[q] == '-') q++;
      if (isdigit((unsigned char)s_[q])) {
        if (n == 0) buf[n++] = '1';
        buf[n++] = 'E';
        p_++;
        if (s_[p_] == '+' || s_[p_] == '-') buf[n++] = s_[p_++];
        while (isdigit((unsigned char)s_[p_]) && n < 46) buf[n++] = s_[p_++];
      }
    }
    buf[n] = '\0';
    if (dots > 1 || n == 0 || (n == 1 && buf[0] == '.') || n >= 40) { err_ = true; return NAN; }
    return atof(buf);
  }
  double parseIdent() {
    // longest names first so "asin" wins over "sin", "exp" over "e"
    static const char* const NAMES[] = {"asin", "acos", "atan", "sqrt", "cbrt", "abs", "Ans", "exp",
                                        "sin", "cos", "tan", "log", "ln", "pi", "e"};
    for (const char* nm : NAMES) {
      size_t L = strlen(nm);
      if (strncasecmp(s_ + p_, nm, L) == 0) {
        p_ += L;
        if (!strcasecmp(nm, "pi")) return M_PI;
        if (!strcasecmp(nm, "e")) return M_E;
        if (!strcasecmp(nm, "Ans")) return ans;
        return applyFunc(nm);
      }
    }
    err_ = true;
    return NAN;
  }
  double applyFunc(const char* nm) {
    double a, b = NAN;
    bool two = false;
    if (eat('(')) {
      a = parseExpr();
      if (eat(',')) { b = parseExpr(); two = true; }
      closeParen();
    } else {
      a = parsePower();                              // "sin30" also works
    }
    if (err_) return NAN;
    if (two && strcasecmp(nm, "log") != 0) { err_ = true; return NAN; }
    const double k = degrees ? M_PI / 180.0 : 1.0;
    if (!strcasecmp(nm, "sin")) return cleanTrig(sin(a * k));
    if (!strcasecmp(nm, "cos")) return cleanTrig(cos(a * k));
    if (!strcasecmp(nm, "tan")) {
      if (degrees && fmod(fabs(a), 180.0) == 90.0) return NAN;
      return cleanTrig(tan(a * k));
    }
    if (!strcasecmp(nm, "asin")) return asin(a) / k;
    if (!strcasecmp(nm, "acos")) return acos(a) / k;
    if (!strcasecmp(nm, "atan")) return atan(a) / k;
    if (!strcasecmp(nm, "sqrt")) return sqrt(a);
    if (!strcasecmp(nm, "cbrt")) return cbrt(a);
    if (!strcasecmp(nm, "abs"))  return fabs(a);
    if (!strcasecmp(nm, "exp"))  return exp(a);
    if (!strcasecmp(nm, "ln"))   return a <= 0 ? NAN : log(a);
    if (!strcasecmp(nm, "log")) {
      if (two) return (a <= 0 || a == 1 || b <= 0) ? NAN : log(b) / log(a);
      return a <= 0 ? NAN : log10(a);
    }
    err_ = true;
    return NAN;
  }
  static double cleanTrig(double v) { return fabs(v) < 1e-12 ? 0.0 : v; }
  static double factorial(double v) {
    if (v < 0 || v != floor(v) || v > 170) return NAN;
    double r = 1;
    for (int i = 2; i <= (int)v; i++) r *= i;
    return r;
  }
};

}  // namespace logic
// <<LOGIC_END>>

// ===================================================================
//  PART B: KEYS (Casio fx-991EX layout, top-left to bottom-right)
// ===================================================================
enum KeyId : uint8_t {
  K_SHIFT, K_ALPHA, K_UP, K_DOWN, K_LEFT, K_RIGHT, K_MENU, K_ON,
  K_OPTN, K_CALC, K_INTEG, K_X,
  K_FRAC, K_SQRT, K_SQR, K_POW, K_LOG, K_LN,
  K_NEG, K_DMS, K_INV, K_SIN, K_COS, K_TAN,
  K_STO, K_ENG, K_LPAR, K_RPAR, K_SD, K_MPLUS,
  K_7, K_8, K_9, K_DEL, K_AC,
  K_4, K_5, K_6, K_MUL, K_DIV,
  K_1, K_2, K_3, K_ADD, K_SUB,
  K_0, K_DOT, K_EXP, K_ANS, K_EQ,
  NUM_KEYS
};

static const char* const KEY_NAMES[NUM_KEYS] = {
  "SHIFT", "ALPHA", "UP (REPLAY)", "DOWN (REPLAY)", "LEFT (REPLAY)", "RIGHT (REPLAY)", "MENU SETUP", "ON",
  "OPTN", "CALC", "Integral", "x (variable)",
  "Fraction", "Square root", "x^2", "x^n (power)", "log", "ln",
  "(-) negative", "deg min sec", "x^-1", "sin", "cos", "tan",
  "STO", "ENG", "( open", ") close", "S<>D", "M+",
  "7", "8", "9", "DEL", "AC",
  "4", "5", "6", "MULTIPLY", "DIVIDE",
  "1", "2", "3", "PLUS +", "MINUS -",
  "0", ". dot", "x10^x", "Ans", "= equals"
};

// letter mode (ALPHA): phone style multi-tap on number keys
static const char* const T9[10] = {" ", ".,?!'-:", "abc", "def", "ghi", "jkl", "mno", "pqrs", "tuv", "wxyz"};

static int digitOf(uint8_t k) {
  switch (k) {
    case K_0: return 0; case K_1: return 1; case K_2: return 2; case K_3: return 3; case K_4: return 4;
    case K_5: return 5; case K_6: return 6; case K_7: return 7; case K_8: return 8; case K_9: return 9;
  }
  return -1;
}

// Text that a key types (normal / after SHIFT)
static const char* keyText(uint8_t k, bool sh) {
  switch (k) {
    case K_0: return "0"; case K_1: return "1"; case K_2: return "2"; case K_3: return "3";
    case K_4: return "4"; case K_5: return "5"; case K_6: return "6"; case K_7: return "7";
    case K_8: return "8"; case K_9: return "9";
    case K_DOT:   return sh ? "," : ".";
    case K_ADD:   return "+";
    case K_SUB:   return "-";
    case K_MUL:   return "*";
    case K_DIV:   return "/";
    case K_LPAR:  return sh ? "%" : "(";
    case K_RPAR:  return sh ? "," : ")";
    case K_X:     return sh ? "y" : "x";
    case K_CALC:  return sh ? "solve " : "=";
    case K_INTEG: return sh ? "d/dx " : "integral ";
    case K_FRAC:  return "/";
    case K_SQRT:  return sh ? "cbrt(" : "sqrt(";
    case K_SQR:   return sh ? "^3" : "^2";
    case K_POW:   return sh ? "^(1/" : "^";
    case K_LOG:   return sh ? "10^" : "log(";
    case K_LN:    return sh ? "e^" : "ln(";
    case K_NEG:   return "-";
    case K_DMS:   return sh ? " rad" : " deg";
    case K_INV:   return sh ? "!" : "^-1";
    case K_SIN:   return sh ? "asin(" : "sin(";
    case K_COS:   return sh ? "acos(" : "cos(";
    case K_TAN:   return sh ? "atan(" : "tan(";
    case K_STO:   return sh ? ":" : "?";
    case K_ENG:   return sh ? ";" : ",";
    case K_SD:    return sh ? ">" : "<";
    case K_MPLUS: return sh ? "|" : "abs(";
    case K_EXP:   return sh ? "pi" : "E";
    case K_ANS:   return sh ? "e" : "Ans";
  }
  return "";
}

// After a CALC result, these keys continue from Ans (Casio style)
static bool isOperatorKey(uint8_t k) {
  return k == K_ADD || k == K_SUB || k == K_MUL || k == K_DIV || k == K_POW ||
         k == K_SQR || k == K_INV || k == K_FRAC;
}

// ===================================================================
//  PART C: HARDWARE - OLED + PCF8575 keypad matrix scanner
// ===================================================================
static const int COLS = 21;                       // 128px / 6px font
Adafruit_SSD1306 oled(128, 32, &Wire, -1, 400000UL, 400000UL);

static uint8_t pcfAddr = 0;                       // 0 = PCF8575 not found
static uint8_t oledAddr = 0x3C;
static uint16_t usableMask = 0xFFFF;              // lines that are not stuck low
static const uint8_t CODE_NONE = 0xFF, CODE_MULTI = 0xFE;
static uint8_t keymap[NUM_KEYS];                  // KeyId -> matrix code
static uint8_t codeToKey[256];                    // matrix code -> KeyId
static bool calibrating = false;

static uint8_t kbStable = CODE_NONE, kbCand = CODE_NONE, kbCandCount = 0;
static uint32_t kbPressMs = 0, kbRepeatMs = 0;

static bool i2cPresent(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

static bool pcfWrite(uint16_t v) {
  if (!pcfAddr) return false;
  Wire.beginTransmission(pcfAddr);
  Wire.write((uint8_t)(v & 0xFF));                 // P00..P07
  Wire.write((uint8_t)(v >> 8));                   // P10..P17
  return Wire.endTransmission() == 0;
}

static uint16_t pcfRead() {
  if (!pcfAddr) return 0xFFFF;
  if (Wire.requestFrom(pcfAddr, (uint8_t)2) != 2) return 0xFFFF;
  uint16_t lo = Wire.read();
  uint16_t hi = Wire.read();
  return lo | (hi << 8);
}

static std::string lineName(int i) {              // 0..15 -> "P00".."P17"
  char b[4] = {'P', (char)('0' + i / 8), (char)('0' + i % 8), 0};
  return b;
}

// Fast check: is ANY key pressed? (4 I2C round trips instead of 15)
// Every pair of lines differs in at least one bit of their index, so one of
// these 4 patterns drives one side low while the other side is an input.
static bool anyKeyQuick() {
  static const uint16_t PATTERNS[4] = {0x5555, 0x3333, 0x0F0F, 0x00FF};
  for (int b = 0; b < 4; b++) {
    uint16_t lowMask = PATTERNS[b] & usableMask;
    uint16_t highMask = usableMask & ~PATTERNS[b];
    if (!lowMask || !highMask) continue;
    pcfWrite((uint16_t)~lowMask);
    uint16_t in = pcfRead();
    if ((uint16_t)(~in) & highMask) { pcfWrite(0xFFFF); return true; }
  }
  pcfWrite(0xFFFF);
  return false;
}

// Full scan: drive one line low at a time, see which higher line follows.
// Returns code = (lowLine<<4)|highLine, CODE_NONE, or CODE_MULTI.
static uint8_t scanFull() {
  uint8_t found = CODE_NONE;
  for (int i = 0; i < 15; i++) {
    uint16_t bit = (uint16_t)(1u << i);
    if (!(usableMask & bit)) continue;
    uint16_t higher = usableMask & (uint16_t)~((bit << 1) - 1);
    if (!higher) break;
    pcfWrite((uint16_t)~bit);
    uint16_t low = (uint16_t)(~pcfRead()) & higher;
    if (low) {
      if (low & (low - 1)) { found = CODE_MULTI; break; }
      uint8_t code = (uint8_t)((i << 4) | __builtin_ctz(low));
      if (found != CODE_NONE && found != code) { found = CODE_MULTI; break; }
      found = code;
    }
  }
  pcfWrite(0xFFFF);
  return found;
}

static bool isRepeatKey(uint8_t code) {
  if (calibrating) return false;
  uint8_t k = codeToKey[code];
  return k == K_UP || k == K_DOWN || k == K_LEFT || k == K_RIGHT || k == K_DEL;
}

// Call every ~10 ms. Returns matrix code on a new press (or auto-repeat), else -1.
static int pollKeyboard() {
  uint8_t c = CODE_NONE;
  if (pcfAddr && anyKeyQuick()) c = scanFull();
  if (c == CODE_MULTI) c = kbStable;               // 2 keys together: ignore
  if (c == kbCand) { if (kbCandCount < 255) kbCandCount++; }
  else { kbCand = c; kbCandCount = 1; }
  uint32_t now = millis();
  if (kbCandCount >= 3 && kbCand != kbStable) {    // ~30 ms debounce
    kbStable = kbCand;
    if (kbStable != CODE_NONE) { kbPressMs = kbRepeatMs = now; return kbStable; }
    return -1;
  }
  if (kbStable != CODE_NONE && isRepeatKey(kbStable) && now - kbPressMs > 450 && now - kbRepeatMs > 110) {
    kbRepeatMs = now;
    return kbStable;
  }
  return -1;
}

static bool keyIsDown() { return kbStable != CODE_NONE; }

static void waitRelease(uint32_t maxMs = 5000) {
  uint32_t t0 = millis();
  do { pollKeyboard(); delay(10); } while (keyIsDown() && millis() - t0 < maxMs);
}

static void buildReverseMap() {
  memset(codeToKey, 0xFF, sizeof codeToKey);
  for (int k = 0; k < NUM_KEYS; k++)
    if (keymap[k] != CODE_NONE) codeToKey[keymap[k]] = (uint8_t)k;
}

// ===================================================================
//  PART C2: SD CARD - offline sawal-jawab file (qa.txt)
//    Q: sawal (ek line)
//    A: jawab (kai line ho sakti hain, agli khaali line tak)
//    # comment line
// ===================================================================
static bool sdMounted = false;
static int qaStatus = -1;                         // -1 no card, -2 no qa.txt, else number of questions
static std::vector<uint32_t> qaIndex;             // file offset of every "Q:" line
static const size_t QA_MAX = 4000;

// Reads a file line by line in 512-byte blocks
struct LineReader {
  File& f;
  uint8_t buf[512];
  int len = 0, pos = 0;
  uint32_t off;                                   // file offset of the next byte
  explicit LineReader(File& file, uint32_t start = 0) : f(file), off(start) {}
  int next() {
    if (pos >= len) {
      len = (int)f.read(buf, sizeof buf);
      pos = 0;
      if (len <= 0) { len = 0; return -1; }
    }
    off++;
    return buf[pos++];
  }
  bool line(std::string& s, size_t maxLen) {     // false = end of file, nothing read
    s.clear();
    bool any = false;
    int c;
    while ((c = next()) >= 0) {
      any = true;
      if (c == '\n') return true;
      if (c == '\r') continue;
      if (s.size() < maxLen) s += (char)c;
    }
    return any;
  }
};

// Position of "Q:" if this line is a question line, else npos (skips a UTF-8 BOM)
static size_t qStart(const std::string& s) {
  size_t p = s.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
  if (s.size() >= p + 2 && (s[p] == 'Q' || s[p] == 'q') && s[p + 1] == ':') return p;
  return std::string::npos;
}

static uint8_t sdProbeReply = 0xFF;                // last raw CMD0 reply (diagnosis)

#if PIN_SD_CS >= 0
// Raw "koi hai?" test (SD command CMD0), sirf jab SD.begin fail ho.
// 0x01 = card jawab de raha hai (wiring theek), 0xFF = card bilkul chup.
static uint8_t sdProbe() {
  SPI.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);   // no-op if already running
  pinMode(PIN_SD_CS, OUTPUT);
  digitalWrite(PIN_SD_CS, HIGH);
  SPI.beginTransaction(SPISettings(250000, MSBFIRST, SPI_MODE0));
  for (int i = 0; i < 10; i++) SPI.transfer(0xFF);                // 80 clocks with CS high
  static const uint8_t CMD0[6] = {0x40, 0, 0, 0, 0, 0x95};
  uint8_t r = 0xFF;
  for (int attempt = 0; attempt < 3 && r != 0x01; attempt++) {
    digitalWrite(PIN_SD_CS, LOW);
    SPI.transfer(0xFF);
    for (uint8_t c : CMD0) SPI.transfer(c);
    r = 0xFF;
    for (int i = 0; i < 10 && r == 0xFF; i++) r = SPI.transfer(0xFF);
    digitalWrite(PIN_SD_CS, HIGH);
    SPI.transfer(0xFF);
    delay(5);
  }
  SPI.endTransaction();
  return r;
}
#endif

static bool sdMount() {
#if PIN_SD_CS >= 0
  if (sdMounted) { SD.end(); sdMounted = false; }
  SPI.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
  static const uint32_t SPEEDS[] = {4000000, 1000000, 400000};   // slow retry for long wires
  for (uint32_t hz : SPEEDS) {
    if (SD.begin(PIN_SD_CS, SPI, hz)) {
      sdMounted = true;
      sdProbeReply = 0x01;
      Serial.printf("[sd] card OK: %llu MB, %lu kHz\n", (unsigned long long)(SD.cardSize() >> 20),
                    (unsigned long)(hz / 1000));
      return true;
    }
    SD.end();
  }
  sdProbeReply = sdProbe();
  Serial.printf("[sd] card NOT found. Test (CMD0) reply = 0x%02X\n", sdProbeReply);
  if (sdProbeReply == 0x01) {
    Serial.println("[sd]  -> Card JAWAB de raha hai, wiring theek hai. Problem format ki hai:");
    Serial.println("[sd]     card ko computer pe FAT32 me format karo (exFAT/NTFS nahi), phir qa.txt root me daalo.");
  } else if (sdProbeReply == 0xFF) {
    Serial.println("[sd]  -> Card bilkul CHUP hai (koi jawab nahi). Check karo:");
    Serial.println("[sd]     1. Module ke regulator ki taang 2+3 judi hain? Upar wali plate pe ~3.3V aana chahiye.");
    Serial.println("[sd]     2. Card poora andar (click) hai?");
    Serial.println("[sd]     3. MOSI (6) aur MISO (5) ulte to nahi lage?");
    Serial.println("[sd]     4. Multimeter beep: CS-7, SCK-4, MOSI-6, MISO-5, VCC-3.3, GND-G.");
  } else if (sdProbeReply == 0x00) {
    Serial.println("[sd]  -> MISO hamesha LOW: MISO (5) ka wire G se chhoo raha hai, ya galat pad pe hai.");
  } else {
    Serial.println("[sd]  -> Ulta-seedha jawab: voltage kam (regulator taang 2+3 jodo), koi wire dheela,");
    Serial.println("[sd]     ya MOSI/MISO ulte. Wire chhote rakho.");
  }
#endif
  return false;
}

static uint16_t rowCacheIdx[6];
static std::string rowCacheTxt[6];
static uint8_t rowCacheUsed = 0, rowCacheNext = 0;

// Mount the card and remember where every question starts. Returns qaStatus.
static std::string qaPath = QA_FILE;               // jo file sach me khuli (naam/folder alag ho sakta hai)

// qa.txt root me nahi mili: card pe kya hai wo Serial pe dikhao, aur "qa...txt" naam ki
// file root me ya kisi folder ke andar mile (jaise "qa.txt.txt", "qa (1).txt",
// "Download/qa.txt") to wahi use karo.
static bool qaFindAlt() {
  File root = SD.open("/");
  if (!root || !root.isDirectory()) return false;
  std::string best;
  int bestScore = 0;
  auto consider = [&](const std::string& path, const std::string& name, size_t size) {
    std::string n;
    for (char c : name) n += (char)tolower((unsigned char)c);
    bool txt = n.find(".txt") != std::string::npos;
    int score = n == "qa.txt" ? 3 : (n.rfind("qa", 0) == 0 && txt) ? 2 : (n.find("qa") != std::string::npos && txt) ? 1 : 0;
    if (score > bestScore && size > 0) { bestScore = score; best = path; }
  };
  Serial.println("[sd] Card ke root me ye hai:");
  int shown = 0;
  for (File e = root.openNextFile(); e; e = root.openNextFile()) {
    std::string name = e.name(), path = e.path();
    if (e.isDirectory()) {
      if (shown++ < 40) Serial.printf("[sd]   [folder] %s\n", name.c_str());
      File sub = SD.open(path.c_str());
      int n = 0;
      if (sub && sub.isDirectory()) {
        for (File c = sub.openNextFile(); c && n < 300; c = sub.openNextFile(), n++) {
          if (!c.isDirectory()) consider(c.path(), c.name(), c.size());
          c.close();
        }
      }
      sub.close();
    } else {
      if (shown++ < 40) Serial.printf("[sd]   %s  (%u bytes)\n", name.c_str(), (unsigned)e.size());
      consider(path, name, e.size());
    }
    e.close();
  }
  root.close();
  if (best.empty()) return false;
  qaPath = best;
  Serial.printf("[sd] /qa.txt nahi mili, par \"%s\" mili: wahi use kar raha hoon.\n", best.c_str());
  Serial.println("[sd] (Behtar: is file ko card ke root me rakho aur naam bilkul qa.txt karo.)");
  return true;
}

static int qaLoad() {
  qaIndex.clear();
  rowCacheUsed = rowCacheNext = 0;
  qaPath = QA_FILE;
  if (!sdMount()) return qaStatus = -1;
  File f = SD.open(qaPath.c_str(), FILE_READ);
  if (f && f.isDirectory()) f.close();
  if (!f && qaFindAlt()) f = SD.open(qaPath.c_str(), FILE_READ);
  if (!f) {
    Serial.printf("[sd] %s NOT found. File SD card ke root me rakho, naam bilkul qa.txt\n", QA_FILE);
    Serial.println("[sd] Upar ki list me qa.txt nahi dikhi = file is card pe hai hi nahi (phone ki internal memory me to nahi?).");
    return qaStatus = -2;
  }
  LineReader r(f);
  std::string s;
  while (true) {
    uint32_t start = r.off;
    if (!r.line(s, 8)) break;
    if (qStart(s) == std::string::npos) continue;
    if (qaIndex.size() >= QA_MAX) { Serial.printf("[sd] sirf pehle %u sawal liye\n", (unsigned)QA_MAX); break; }
    qaIndex.push_back(start);
  }
  f.close();
  Serial.printf("[sd] %s: %u sawal\n", qaPath.c_str(), (unsigned)qaIndex.size());
  return qaStatus = (int)qaIndex.size();
}

// lower-case words; keeps "1.3" and "8085" together, drops dots at the ends
static void qaTokens(const std::string& s, std::vector<std::string>& out) {
  out.clear();
  std::string cur;
  auto flush = [&]() {
    size_t a = cur.find_first_not_of('.'), b = cur.find_last_not_of('.');
    if (a != std::string::npos) out.push_back(cur.substr(a, b - a + 1));
    cur.clear();
  };
  for (char ch : s) {
    unsigned char c = (unsigned char)ch;
    if (c < 128 && (isalnum(c) || c == '.')) cur += (char)tolower(c);
    else if (!cur.empty()) flush();
  }
  if (!cur.empty()) flush();
}

static bool qaStopword(const std::string& w) {
  static const char* const SW[] = {"the", "is", "are", "of", "and", "or", "in", "to", "with", "for",
                                   "its", "it", "an", "what", "how", "do", "does", "by", "on"};
  for (const char* x : SW) if (w == x) return true;
  return w.size() == 1 && !isdigit((unsigned char)w[0]);
}

// Best matching questions first. Rare words count more than common ones.
// "1.3" finds the question that starts with [1.3] (idHit = true).
static std::vector<uint16_t> qaSearch(const std::string& query, size_t maxHits, bool* idHit) {
  std::vector<uint16_t> res;
  if (idHit) *idHit = false;
  if (!sdMounted || qaIndex.empty()) return res;
  std::vector<std::string> qw, tmp, qt;
  qaTokens(query, tmp);
  for (const auto& w : tmp) {
    if (qaStopword(w) || std::find(qw.begin(), qw.end(), w) != qw.end()) continue;
    qw.push_back(w);
    if (qw.size() >= 16) break;
  }
  if (qw.empty()) return res;

  size_t n = qaIndex.size();
  std::vector<uint16_t> whole(n, 0), part(n, 0);
  std::vector<uint8_t> idm(n, 0);
  File f = SD.open(qaPath.c_str(), FILE_READ);
  if (!f) return res;
  std::string s;
  for (size_t i = 0; i < n; i++) {
    if (!f.seek(qaIndex[i])) continue;
    LineReader r(f, qaIndex[i]);
    r.line(s, 400);
    size_t p = qStart(s);
    if (p == std::string::npos) continue;
    qaTokens(s.substr(p + 2), qt);
    for (size_t j = 0; j < qw.size(); j++) {
      const std::string& w = qw[j];
      if (!qt.empty() && qt[0] == w && w.find('.') != std::string::npos && isdigit((unsigned char)w[0]))
        idm[i] = 1;
      for (const auto& t : qt) {
        if (t == w) { whole[i] |= (uint16_t)(1u << j); break; }
        if (w.size() >= 3 && t.compare(0, w.size(), w) == 0) part[i] |= (uint16_t)(1u << j);   // "mode" -> "modes"
      }
    }
  }
  f.close();

  std::vector<float> wt(qw.size());
  for (size_t j = 0; j < qw.size(); j++) {
    size_t df = 0;
    for (size_t i = 0; i < n; i++) if ((whole[i] | part[i]) & (1u << j)) df++;
    wt[j] = logf((n + 1.0f) / (df + 0.5f));
  }
  std::vector<std::pair<float, uint16_t>> hits;
  for (size_t i = 0; i < n; i++) {
    if (!whole[i] && !part[i] && !idm[i]) continue;
    float sc = 0;
    int matched = 0;
    for (size_t j = 0; j < qw.size(); j++) {
      if (whole[i] & (1u << j)) { sc += wt[j]; matched++; }
      else if (part[i] & (1u << j)) { sc += 0.6f * wt[j]; matched++; }
    }
    sc *= 0.5f + 0.5f * matched / (float)qw.size();
    if (idm[i]) { sc += 1000; if (idHit) *idHit = true; }
    hits.push_back({sc, (uint16_t)i});
  }
  std::stable_sort(hits.begin(), hits.end(),
                   [](const std::pair<float, uint16_t>& a, const std::pair<float, uint16_t>& b) { return a.first > b.first; });
  for (size_t k = 0; k < hits.size() && k < maxHits; k++) res.push_back(hits[k].second);
  return res;
}

// Question text (without "Q:") of question number idx
static std::string qaQuestion(uint16_t idx) {
  if (!sdMounted || idx >= qaIndex.size()) return "";
  File f = SD.open(qaPath.c_str(), FILE_READ);
  if (!f) return "";
  std::string s;
  if (f.seek(qaIndex[idx])) { LineReader r(f, qaIndex[idx]); r.line(s, 200); }
  f.close();
  size_t p = qStart(s);
  if (p != std::string::npos) s = s.substr(p + 2);
  return logic::cleanForScreen(s, false);
}

static std::string qaQuestionCached(uint16_t idx) {   // for the list screen (redraws often)
  for (uint8_t i = 0; i < rowCacheUsed; i++) if (rowCacheIdx[i] == idx) return rowCacheTxt[i];
  std::string t = qaQuestion(idx);
  uint8_t slot = rowCacheNext;
  rowCacheNext = (uint8_t)((rowCacheNext + 1) % 6);
  if (rowCacheUsed < 6) rowCacheUsed++;
  rowCacheIdx[slot] = idx;
  rowCacheTxt[slot] = t;
  return t;
}

// Full entry: the Q line + every answer line up to the next blank line
static std::string qaEntry(uint16_t idx) {
  if (!sdMounted || idx >= qaIndex.size()) return "";
  File f = SD.open(qaPath.c_str(), FILE_READ);
  if (!f) return "";
  std::string out, s;
  if (f.seek(qaIndex[idx])) {
    LineReader r(f, qaIndex[idx]);
    r.line(s, 600);
    size_t p = qStart(s);
    if (p != std::string::npos) out = "Q:" + s.substr(p + 2) + "\n";
    while (r.line(s, 600)) {
      if (s.find_first_not_of(" \t") == std::string::npos) break;   // blank line = end
      if (qStart(s) != std::string::npos) break;                     // next question
      if (s[0] == '#') continue;
      out += s;
      out += '\n';
      if (out.size() > 9000) { out += "(jawab bahut lamba, yahan tak)"; break; }
    }
  }
  f.close();
  return logic::cleanForScreen(out, false);
}

// ===================================================================
//  PART D: UI STATE + DRAWING
// ===================================================================
enum Screen : uint8_t { SCR_INPUT, SCR_ANSWER, SCR_MENU, SCR_INFO, SCR_LIST };
enum Mode : uint8_t { MODE_AI, MODE_CALC, MODE_BOOK };   // MENU key cycles these
struct Turn { std::string q, a; };

static Screen screen = SCR_INPUT;
static uint8_t mode = (START_IN_BOOK || !USE_GEMINI) ? MODE_BOOK : MODE_AI;                    // AI = Gemini, CALC = offline calc, BOOK = qa.txt
static std::vector<uint16_t> listItems;           // BOOK search results (question numbers)
static int listSel = 0, listTop = 0;
static bool ansFromBook = false;                  // answer screen shows a qa.txt entry
static uint8_t textMode = 0;                      // 0 = 123, 1 = abc, 2 = ABC
static bool shiftOn = false;
static std::string input;
static size_t cursorPos = 0;
static int topRow = 0;
static int tapKey = -1, tapIdx = 0;
static uint32_t tapTime = 0;
static std::vector<std::string> ansLines, infoLines;
static int ansTop = 0;
static bool calcShown = false;
static std::string calcResult;
static bool angleDeg = true;
static std::vector<Turn> chat;
static logic::Evaluator evaluator;
static bool dirty = true, blinkOn = true, screenOff = false;
static bool keypadReady = false;                   // PCF found + keys mapped (else no auto screen-off)
static uint32_t lastActivity = 0, lastBlink = 0, lastScanMs = 0, lastBattMs = 0;

// Send the OLED's settings again before every frame. If the OLED resets (power dip,
// loose wire, noise on SDA/SCL) it forgets them: screen goes dark, or shows mirrored
// text + random dots. With this it recovers on the next frame (within ~0.5 s).
static void oledShow() {
  static const uint8_t cfg[] = {
    0x00,                     // control byte: commands follow
    0xD5, 0x80, 0xA8, 0x1F,   // clock, multiplex = 32 rows
    0xD3, 0x00, 0x40,         // no offset, start line 0
    0x8D, 0x14,               // charge pump on
    0x20, 0x00,               // horizontal addressing
    0xA1, 0xC8,               // not mirrored, not upside down
    0xDA, 0x02, 0x81, 0x8F,   // COM pins (128x32), contrast
    0xD9, 0xF1, 0xDB, 0x40,   // precharge, VCOMH
    0xA4, 0xA6, 0x2E};        // show RAM, normal colours, no scroll
  Wire.beginTransmission(oledAddr);
  Wire.write(cfg, sizeof cfg);
  Wire.write((uint8_t)(screenOff ? 0xAE : 0xAF));
  uint8_t err = Wire.endTransmission();
  static uint32_t lastErrLog = 0;
  if (err && millis() - lastErrLog > 5000) {
    lastErrLog = millis();
    Serial.printf("[oled] I2C error %u: OLED/PCF ke SDA, SCL, VCC, GND wire check karo\n", err);
  }
  oled.display();
}

static std::string toastMsg;
static uint32_t toastUntil = 0;
static int batteryPct = -1;
static Preferences prefs;
static std::string serialBuf;

static void showMsg(const std::string& a, const std::string& b = "", const std::string& c = "",
                    const std::string& d = "") {
  oled.clearDisplay();
  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);
  const std::string* L[4] = {&a, &b, &c, &d};
  for (int i = 0; i < 4; i++) { oled.setCursor(0, i * 8); oled.print(L[i]->substr(0, COLS).c_str()); }
  oledShow();
}

static void showToast(const std::string& msg) {
  toastMsg = msg;
  toastUntil = millis() + 1300;
  dirty = true;
}

static void drawBar(const std::string& left, const std::string& right) {
  oled.fillRect(0, 0, 128, 8, SSD1306_WHITE);
  oled.setTextColor(SSD1306_BLACK);
  oled.setCursor(1, 0);
  oled.print(left.substr(0, COLS).c_str());
  if (!right.empty()) {
    oled.setCursor(127 - (int)right.size() * 6, 0);
    oled.print(right.c_str());
  }
  oled.setTextColor(SSD1306_WHITE);
}

static void renderInput() {
  std::string left = mode == MODE_AI ? "AI " : (mode == MODE_CALC ? "CALC " : "BOOK ");
  left += textMode == 0 ? "123" : (textMode == 1 ? "abc" : "ABC");
  if (shiftOn) left += " S";
  if (mode == MODE_CALC) left += angleDeg ? " D" : " R";
  std::string right;
  if (mode == MODE_AI && !chat.empty()) right += "c" + std::to_string(chat.size()) + " ";
  if (mode == MODE_BOOK) right += qaIndex.empty() ? "noSD" : std::to_string(qaIndex.size()) + "Q";
  else if (USE_GEMINI) right += (WiFi.status() == WL_CONNECTED) ? "W" : "-";
  if (batteryPct >= 0) right += " " + std::to_string(batteryPct) + "%";
  drawBar(left, right);

  bool showResult = mode == MODE_CALC && calcShown;
  int rowsAvail = showResult ? 2 : 3;
  int curRow = (int)(cursorPos / COLS);
  if (curRow < topRow) topRow = curRow;
  if (curRow >= topRow + rowsAvail) topRow = curRow - rowsAvail + 1;
  bool pending = tapKey >= 0 && millis() - tapTime < TAP_TIMEOUT_MS;

  for (int r = 0; r < rowsAvail; r++) {
    int y = 8 + r * 8;
    for (int c = 0; c < COLS; c++) {
      size_t idx = (size_t)(topRow + r) * COLS + c;
      if (idx >= input.size()) break;
      bool inv = pending && idx + 1 == cursorPos;  // letter still cycling -> inverted
      oled.drawChar(c * 6, y, input[idx], inv ? SSD1306_BLACK : SSD1306_WHITE,
                    inv ? SSD1306_WHITE : SSD1306_BLACK, 1);
    }
  }
  if (showResult) {
    std::string r = calcResult.substr(0, COLS);
    oled.setCursor(126 - (int)r.size() * 6, 24);
    oled.print(r.c_str());
  } else {
    if (input.empty()) {
      if (mode == MODE_BOOK) { oled.setCursor(0, 16); oled.print("= : all questions"); }
      oled.setCursor(0, 24);
      oled.print(mode == MODE_AI ? "ALPHA=abc  = : ask" : (mode == MODE_CALC ? "type sum, then =" : "1.3 / word, then ="));
    }
    if (blinkOn && !pending) {
      int x = (int)(cursorPos % COLS) * 6;
      int y = 8 + (curRow - topRow) * 8;
      oled.drawFastVLine(x > 0 ? x - 1 : 0, y, 8, SSD1306_WHITE);
    }
  }
}

static void renderAnswer() {
  int n = (int)ansLines.size();
  for (int r = 0; r < 4 && ansTop + r < n; r++) {
    oled.setCursor(0, r * 8);
    oled.print(ansLines[ansTop + r].c_str());
  }
  if (n > 4) {                                     // scrollbar on the right edge
    int h = max(3, 32 * 4 / n);
    int y = (32 - h) * ansTop / (n - 4);
    oled.drawFastVLine(127, y, h, SSD1306_WHITE);
  }
}

static void renderMenu() {
  drawBar("SETUP", "AC=back");
  oled.setCursor(0, 8);  oled.print("1:Key test 2:Remap");
  oled.setCursor(0, 16); oled.print(angleDeg ? "3:WiFi     4:DEG" : "3:WiFi     4:RAD");
  oled.setCursor(0, 24); oled.print("5:New chat  6:SD load");
}

// BOOK search results: 3 questions per screen, selected one inverted
static void renderList() {
  int n = (int)listItems.size();
  if (listSel >= n) listSel = n - 1;
  if (listSel < 0) listSel = 0;
  if (listSel < listTop) listTop = listSel;
  if (listSel >= listTop + 3) listTop = listSel - 2;
  drawBar(std::to_string(listSel + 1) + "/" + std::to_string(n), "= open");
  for (int r = 0; r < 3 && listTop + r < n; r++) {
    int y = 8 + r * 8;
    bool sel = listTop + r == listSel;
    if (sel) oled.fillRect(0, y, 128, 8, SSD1306_WHITE);
    oled.setTextColor(sel ? SSD1306_BLACK : SSD1306_WHITE);
    oled.setCursor(0, y);
    oled.print(qaQuestionCached(listItems[listTop + r]).substr(0, COLS).c_str());
    oled.setTextColor(SSD1306_WHITE);
  }
}

static void render() {
  dirty = false;
  if (screenOff) return;
  oled.clearDisplay();
  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);
  switch (screen) {
    case SCR_INPUT:  renderInput(); break;
    case SCR_ANSWER: renderAnswer(); break;
    case SCR_MENU:   renderMenu(); break;
    case SCR_LIST:   renderList(); break;
    case SCR_INFO:
      for (int i = 0; i < 4 && i < (int)infoLines.size(); i++) {
        oled.setCursor(0, i * 8);
        oled.print(infoLines[i].substr(0, COLS).c_str());
      }
      break;
  }
  if (toastUntil) drawBar(toastMsg, "");
  oledShow();
}

static void setScreenPower(bool on) {
  if (screenOff == on) Serial.println(on ? "[screen] on" : "[screen] off (koi key dabao ya Serial me sawal bhejo = on)");
  screenOff = !on;
  oled.ssd1306_command(on ? SSD1306_DISPLAYON : SSD1306_DISPLAYOFF);
  if (on) dirty = true;
}

static void setAnswer(const std::string& text) {
  ansLines = logic::wrapText(text.empty() ? std::string("(empty answer)") : text, COLS);
  ansTop = 0;
  ansFromBook = false;
  screen = SCR_ANSWER;
  dirty = true;
  lastActivity = millis();
}

// ===================================================================
//  PART E: KEY SETUP (calibration) + KEY TEST
// ===================================================================
static bool loadKeymap() {
  memset(keymap, CODE_NONE, sizeof keymap);
  bool ok = prefs.getUChar("mapn", 0) == NUM_KEYS &&
            prefs.getBytes("map", keymap, sizeof keymap) == sizeof keymap;
  if (!ok) memset(keymap, CODE_NONE, sizeof keymap);
  buildReverseMap();
  int count = 0;
  for (int k = 0; k < NUM_KEYS; k++) if (keymap[k] != CODE_NONE) count++;
  return ok && count >= 5;
}

static void drawCalibPrompt(int k, int secsLeft) {
  oled.clearDisplay();
  oled.setTextColor(SSD1306_WHITE);
  oled.setTextSize(1);
  oled.setCursor(0, 0);
  oled.print(("KEY " + std::to_string(k + 1) + "/" + std::to_string(NUM_KEYS)).c_str());
  std::string s = "skip " + std::to_string(secsLeft) + "s";
  oled.setCursor(127 - (int)s.size() * 6, 0);
  oled.print(s.c_str());
  std::string name = KEY_NAMES[k];
  if (name.size() <= 10) {
    oled.setTextSize(2);
    oled.setCursor(0, 8);
    oled.print(name.c_str());
    oled.setTextSize(1);
  } else {
    oled.setCursor(0, 12);
    oled.print(name.c_str());
  }
  oled.setCursor(0, 24);
  oled.print("prev key = undo");
  oledShow();
}

static void runCalibration() {
  if (!pcfAddr) { showMsg("PCF8575 not found!", "Cannot map keys."); delay(2500); return; }
  calibrating = true;
  uint8_t newMap[NUM_KEYS];
  memset(newMap, CODE_NONE, sizeof newMap);

  showMsg("=== KEY SETUP ===", "Press the key shown", "No key 10s = skip it", "Any key = start");
  waitRelease();
  bool started = false;
  for (uint32_t t0 = millis(); millis() - t0 < 15000;) { if (pollKeyboard() >= 0) { started = true; break; } delay(10); }
  if (!started) {                                  // keypad not wired yet: don't sit through ~50 skips
    Serial.println("[map] no key pressed -> KEY SETUP skipped (restart to try again)");
    showMsg("No key pressed.", "KEY SETUP skipped.", "Restart = try again", "Serial test works.");
    delay(2500);
    calibrating = false;
    return;
  }

  for (int k = 0; k < NUM_KEYS; k++) {
    waitRelease();
    uint32_t t0 = millis();
    int shown = -1;
    while (true) {
      int left = 10 - (int)((millis() - t0) / 1000);
      if (left != shown) { shown = left; drawCalibPrompt(k, left); }
      int code = pollKeyboard();
      if (code >= 0) {
        int last = -1;                               // undo: press the previous key again
        for (int j = k - 1; j >= 0; j--) if (newMap[j] != CODE_NONE) { last = j; break; }
        if (last >= 0 && code == newMap[last]) {
          for (int j = last; j < k; j++) newMap[j] = CODE_NONE;
          showMsg("UNDO", std::string("back to: ") + KEY_NAMES[last]);
          delay(700);
          k = last - 1;
          break;
        }
        int dup = -1;
        for (int j = 0; j < k; j++) if (newMap[j] == code) { dup = j; break; }
        if (dup >= 0) {
          showMsg("Already used for:", KEY_NAMES[dup], "", "Press the right key");
          delay(1000);
          waitRelease();
          t0 = millis();
          shown = -1;
          continue;
        }
        newMap[k] = (uint8_t)code;
        Serial.printf("[map] %-16s = %s+%s (0x%02X)\n", KEY_NAMES[k], lineName(code >> 4).c_str(),
                      lineName(code & 15).c_str(), code);
        break;
      }
      if (millis() - t0 > 10000) {
        Serial.printf("[map] %-16s = skipped\n", KEY_NAMES[k]);
        break;
      }
      delay(10);
    }
  }
  memcpy(keymap, newMap, sizeof keymap);
  prefs.putBytes("map", keymap, sizeof keymap);
  prefs.putUChar("mapn", NUM_KEYS);
  buildReverseMap();
  int count = 0;
  for (int k = 0; k < NUM_KEYS; k++) if (keymap[k] != CODE_NONE) count++;
  showMsg("Saved!", std::to_string(count) + " keys mapped", "", "SHIFT+MENU > 2 = redo");
  delay(2000);
  waitRelease();
  calibrating = false;
}

static void keyTest() {
  if (!pcfAddr) { showMsg("PCF8575 not found!"); delay(2000); return; }
  calibrating = true;                              // no auto-repeat here
  std::string l1 = "Press any key...", l2, l3;
  uint32_t lastPress = millis();
  int acCount = 0;
  bool redraw = true;
  waitRelease();
  while (millis() - lastPress < 30000) {
    int code = pollKeyboard();
    if (code >= 0) {
      lastPress = millis();
      uint8_t k = codeToKey[code];
      char hex[8];
      snprintf(hex, sizeof hex, "0x%02X", code);
      l1 = "Lines " + lineName(code >> 4) + " + " + lineName(code & 15);
      l2 = std::string("Key: ") + (k == 0xFF ? "(not mapped)" : KEY_NAMES[k]);
      l3 = std::string("Code ") + hex;
      Serial.printf("[test] %s  %s  %s\n", l1.c_str(), l2.c_str(), l3.c_str());
      acCount = (k == K_AC) ? acCount + 1 : 0;
      if (acCount >= 2) break;
      redraw = true;
    }
    if (redraw) { showMsg("KEY TEST  AC,AC=exit", l1, l2, l3.empty() ? "idle 30s = exit" : l3); redraw = false; }
    delay(10);
  }
  waitRelease();
  calibrating = false;
}

static void detectStuckLines() {
  usableMask = 0xFFFF;
  if (!pcfAddr) return;
  pcfWrite(0xFFFF);
  delay(5);
  uint16_t a = pcfRead();
  delay(30);
  uint16_t b = pcfRead();
  uint16_t stuck = (uint16_t)~(a & b);             // low while nothing is driven = stuck
  if (!stuck) return;
  usableMask = (uint16_t)~stuck;
  std::string s;
  for (int i = 0; i < 16; i++) if (stuck & (1u << i)) s += lineName(i) + " ";
  Serial.printf("[kbd] Stuck-low lines (ignored): %s\n", s.c_str());
  showMsg("Stuck-low lines:", s.substr(0, 21), s.size() > 21 ? s.substr(21, 21) : "", "(check wiring/chip)");
  delay(3000);
}

// Two wires soldered to the SAME keypad line look like a key that is held
// forever. Find such pairs at power-on (nobody presses keys at that moment)
// and ignore the second wire of each pair, so a spare wire never hurts.
static void detectShortedLines() {
  if (!pcfAddr) return;
  uint16_t dup = 0;
  std::string s;
  for (int i = 0; i < 15; i++) {
    uint16_t bit = (uint16_t)(1u << i);
    if (!(usableMask & bit) || (dup & bit)) continue;
    uint16_t higher = usableMask & ~dup & (uint16_t)~((bit << 1) - 1);
    if (!higher) break;
    pcfWrite((uint16_t)~bit);
    delayMicroseconds(200);
    uint16_t low = (uint16_t)(~pcfRead()) & higher;
    pcfWrite((uint16_t)~bit);
    delay(2);
    low &= (uint16_t)(~pcfRead());                 // must be low twice
    for (int j = i + 1; j < 16; j++) {
      if (!(low & (1u << j))) continue;
      dup |= (uint16_t)(1u << j);
      Serial.printf("[kbd] %s and %s are the same line -> %s ignored\n",
                    lineName(i).c_str(), lineName(j).c_str(), lineName(j).c_str());
      if (s.size() < 40) s += lineName(i) + "=" + lineName(j) + " ";
    }
  }
  pcfWrite(0xFFFF);
  if (!dup) return;
  usableMask &= (uint16_t)~dup;
  showMsg("Same-line wires:", s.substr(0, 21), s.size() > 21 ? s.substr(21, 21) : "", "2nd one ignored");
  delay(3000);
}

// ===================================================================
//  PART E2: POWER BUTTON  (OFF = deep sleep, button dabao = ON)
// ===================================================================
[[maybe_unused]] static bool btnStable = true, btnLast = true;   // true = not pressed
[[maybe_unused]] static uint32_t btnChangeMs = 0;
[[maybe_unused]] static bool btnSeenUp = false;   // button kabhi "chhoda hua" dikha?
[[maybe_unused]] static bool btnStuck = false;    // hamesha daba hua = galat wiring / short -> button band

// true = button chhoda hua (touch module: LOW, push button: HIGH)
[[maybe_unused]] static bool btnIdle() {
#if PIN_POWER_BTN >= 0
  return digitalRead(PIN_POWER_BTN) == (POWER_BTN_ACTIVE_HIGH ? LOW : HIGH);
#else
  return true;
#endif
}

static void powerButtonInit() {
#if PIN_POWER_BTN >= 0
  gpio_hold_dis((gpio_num_t)PIN_POWER_BTN);         // sleep ne pin "hold" kiya tha, chhodo
  pinMode(PIN_POWER_BTN, POWER_BTN_ACTIVE_HIGH ? INPUT_PULLDOWN : INPUT_PULLUP);
  delay(5);
  btnStable = btnLast = btnIdle();
  btnSeenUp = btnStable;
  btnChangeMs = millis();
  Serial.printf("[power] %s GPIO%d = %s -> %s\n", POWER_BTN_ACTIVE_HIGH ? "touch module" : "push button",
                PIN_POWER_BTN, digitalRead(PIN_POWER_BTN) ? "HIGH" : "LOW",
                btnStable ? "chhoda hua (theek)" : "DABA hua? (ya wiring galat)");
#if ESP_IDF_VERSION_MAJOR >= 6
  bool byButton = esp_sleep_get_wakeup_causes() & (1u << ESP_SLEEP_WAKEUP_GPIO);
#else
  bool byButton = esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_GPIO;
#endif
  if (byButton) Serial.println("[power] button se ON hua");
#endif
}

[[maybe_unused]] static void goToSleep(const char* why) {
#if PIN_POWER_BTN >= 0
  if (btnStuck) {                                   // button hamesha "daba": usse jaag nahi payega,
    Serial.printf("[power] OFF nahi kiya (%s): button hamesha daba hua dikhta hai\n", why);  // isliye OFF mat karo
    lastActivity = millis();
    return;
  }
  Serial.printf("[power] OFF (%s). Button dabao = ON\n", why);
  showMsg("", "     Power OFF", "", "");
  delay(700);
  uint32_t t0 = millis();                           // button chhodne tak ruko, warna turant jaag jayega
  while (!btnIdle() && millis() - t0 < 10000) delay(10);
  if (!btnIdle()) {                                 // 10 sec baad bhi daba hua = stuck
    btnStuck = true;
    Serial.println("[power] button 10 sec se daba hua / short. OFF cancel, button band kiya.");
    showToast("Power btn: hamesha DABA");
    lastActivity = millis();
    dirty = true;
    return;
  }
  delay(50);
  oled.ssd1306_command(SSD1306_DISPLAYOFF);
  oled.ssd1306_command(0x8D);                       // OLED charge pump off (less battery)
  oled.ssd1306_command(0x10);
  pcfWrite(0xFFFF);                                 // keypad lines idle
  if (sdMounted) { SD.end(); sdMounted = false; }
#if USE_GEMINI
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
#endif
  const uint64_t mask = 1ULL << PIN_POWER_BTN;
#if ESP_IDF_VERSION_MAJOR >= 6
  esp_err_t e = esp_sleep_enable_gpio_wakeup_on_hp_periph_powerdown(
      mask, POWER_BTN_ACTIVE_HIGH ? ESP_GPIO_WAKEUP_GPIO_HIGH : ESP_GPIO_WAKEUP_GPIO_LOW);
#else
  esp_err_t e = esp_deep_sleep_enable_gpio_wakeup(
      mask, POWER_BTN_ACTIVE_HIGH ? ESP_GPIO_WAKEUP_GPIO_HIGH : ESP_GPIO_WAKEUP_GPIO_LOW);
#endif
  if (e != ESP_OK) Serial.printf("[power] wakeup setup error %d\n", (int)e);
  Serial.flush();
  esp_deep_sleep_start();                           // wakes up like a fresh power-on (setup again)
#else
  (void)why;
#endif
}

// Call often. A new click (press after release) = OFF.
static void pollPowerButton() {
#if PIN_POWER_BTN >= 0
  if (btnStuck) return;
  uint32_t now = millis();
  bool up = btnIdle();
  if (up != btnLast) { btnLast = up; btnChangeMs = now; }
  if (up != btnStable && now - btnChangeMs >= 30) {  // 30 ms debounce
    btnStable = up;
    Serial.printf("[power] button %s\n", up ? "chhoda" : "DABA");
    if (up) btnSeenUp = true;
    else if (btnSeenUp) goToSleep("button");
  }
  // Boot se 5 sec tak lagatar "daba hua" = wiring galat. Button band karo,
  // warna OFF ke baad turant ON ho jaayega.
  if (!btnSeenUp && !btnStable && now > 5000) {
    btnStuck = true;
#if POWER_BTN_ACTIVE_HIGH
    Serial.println("[power] Touch module hamesha HIGH! Pad B khula ho (judi = toggle mode), I/O wire 3.3 se");
    Serial.println("[power]   na chhue, ON karte waqt pad pe ungli na ho. Push button hai to POWER_BTN_ACTIVE_HIGH 0.");
#else
    Serial.println("[power] GPIO1 hamesha LOW! 4-pin button me tirchhe (diagonal) 2 pin lo,");
    Serial.println("[power]   10k GPIO1 se 3.3 pe ho (G pe nahi), GPIO1-G short to nahi? Touch module hai to ACTIVE_HIGH 1.");
#endif
    Serial.println("[power]   Button band kiya.");
    showToast("Power btn: hamesha DABA");
  }
#endif
}

// ===================================================================
//  PART F: WIFI + GEMINI
// ===================================================================
static bool connectWiFi(uint32_t perNetMs) {
  if (WiFi.status() == WL_CONNECTED) return true;
  for (const auto& net : WIFI_NETS) {
    if (!net.ssid || !net.ssid[0] || !strncmp(net.ssid, "YOUR_", 5)) continue;
    showMsg("Connecting WiFi...", net.ssid);
    Serial.printf("[wifi] trying %s\n", net.ssid);
    WiFi.disconnect();
    WiFi.begin(net.ssid, net.pass);
#if WIFI_LOW_TX_POWER
    WiFi.setTxPower(WIFI_POWER_8_5dBm);
#endif
    uint32_t t0 = millis();
    while (millis() - t0 < perNetMs) {
      pollPowerButton();                           // OFF works while connecting too
      if (WiFi.status() == WL_CONNECTED) {
        Serial.printf("[wifi] connected, IP %s\n", WiFi.localIP().toString().c_str());
        dirty = true;
        return true;
      }
      delay(100);
    }
  }
  dirty = true;
  return false;
}

static const char* httpHint(int code) {
  switch (code) {
    case 400: return "Bad request / API key?";
    case 401: case 403: return "API key galat/blocked";
    case 404: return "Model not found: change GEMINI_MODEL";
    case 429: return "Limit hit, 1 min baad try karo";
    case 500: case 503: return "Gemini busy, retry";
  }
  return "";
}

static bool geminiAsk(const std::string& question, std::string& answer, std::string& error) {
  JsonDocument req;
  req["systemInstruction"]["parts"][0]["text"] = SYSTEM_PROMPT;
  JsonArray contents = req["contents"].to<JsonArray>();
  for (const auto& t : chat) {
    JsonObject u = contents.add<JsonObject>();
    u["role"] = "user";
    u["parts"][0]["text"] = t.q;
    JsonObject m = contents.add<JsonObject>();
    m["role"] = "model";
    m["parts"][0]["text"] = t.a;
  }
  JsonObject u = contents.add<JsonObject>();
  u["role"] = "user";
  u["parts"][0]["text"] = question;
  std::string body;
  serializeJson(req, body);

  WiFiClientSecure client;
  client.setInsecure();                            // no certificate check (simple + works)
  HTTPClient http;
  http.setConnectTimeout(15000);
  http.setTimeout(60000);
  std::string url = std::string("https://generativelanguage.googleapis.com/v1beta/models/") +
                    GEMINI_MODEL + ":generateContent";
  if (!http.begin(client, url.c_str())) { error = "HTTPS begin failed"; return false; }
  http.addHeader("Content-Type", "application/json");
  http.addHeader("x-goog-api-key", GEMINI_API_KEY);
  int code = http.POST((uint8_t*)body.data(), body.size());
  String resp = code > 0 ? http.getString() : String();
  http.end();
  Serial.printf("[gemini] HTTP %d, %u bytes\n", code, (unsigned)resp.length());

  if (code <= 0) {
    error = std::string("Network error: ") + HTTPClient::errorToString(code).c_str();
    return false;
  }

  JsonDocument filter;
  filter["candidates"][0]["content"]["parts"][0]["text"] = true;
  filter["candidates"][0]["content"]["parts"][0]["thought"] = true;
  filter["candidates"][0]["finishReason"] = true;
  filter["promptFeedback"]["blockReason"] = true;
  filter["error"]["message"] = true;
  JsonDocument doc;
  DeserializationError de = deserializeJson(doc, resp, DeserializationOption::Filter(filter));

  if (code != 200) {
    std::string msg = doc["error"]["message"] | "";
    error = "HTTP " + std::to_string(code) + " " + httpHint(code);
    if (!msg.empty()) error += "\n" + msg.substr(0, 160);
    return false;
  }
  if (de) { error = std::string("Bad JSON: ") + de.c_str(); return false; }

  answer.clear();
  JsonArrayConst parts = doc["candidates"][0]["content"]["parts"];
  for (JsonVariantConst part : parts) {
    if (part["thought"] | false) continue;         // skip "thinking" parts if any
    answer += part["text"] | "";
  }
  if (answer.empty()) {
    std::string fr = doc["candidates"][0]["finishReason"] | "";
    std::string br = doc["promptFeedback"]["blockReason"] | "";
    error = "No answer. " + (br.empty() ? fr : "Blocked: " + br);
    return false;
  }
  return true;
}

// ---- BOOK mode: qa.txt se sawal dhoondho / kholo ----
static void bookOpen(int pos, const std::string& note = "") {
  if (pos < 0 || pos >= (int)listItems.size()) return;
  listSel = pos;
  std::string t = qaEntry(listItems[pos]);
  if (t.empty()) { setAnswer("SD card read error.\nSHIFT+MENU > 6 = SD load"); return; }
  Serial.printf("[book] %s\n", t.c_str());
  setAnswer(note + t);
  ansFromBook = true;
}

static void bookFind(const std::string& q) {
  if (qaIndex.empty()) {
    setAnswer(qaStatus == -1 ? (sdProbeReply == 0x01 ? "SD card jawab deta hai, par format galat.\nFAT32 me format karo.\nSHIFT+MENU > 6 = SD load"
                                                     : "SD card jawab nahi deta.\nRegulator taang 2+3, wiring,\ncard andar? (Serial dekho)\nSHIFT+MENU > 6 = SD load")
            : qaStatus == -2 ? "qa.txt nahi mili.\nSD card ke root me rakho (folder ke andar nahi).\nSHIFT+MENU > 6 = SD load"
                             : "qa.txt me koi Q: line nahi.");
    return;
  }
  if (q.empty()) {                                  // empty + "=" -> list of all questions
    listItems.resize(qaIndex.size());
    std::iota(listItems.begin(), listItems.end(), (uint16_t)0);
  } else {
    showMsg("Searching...", q.substr(0, COLS));
    bool idHit = false;
    listItems = qaSearch(q, 30, &idHit);
    Serial.printf("[book] '%s' -> %u result\n", q.c_str(), (unsigned)listItems.size());
    if (listItems.empty()) { setAnswer("Kuch nahi mila:\n" + q + "\nDusra shabd likho, ya khaali = dabao (saare sawal)."); return; }
    if (idHit || listItems.size() == 1) { bookOpen(0); return; }
  }
  for (size_t i = 0; i < listItems.size() && i < 10; i++)
    Serial.printf("[book]  %u) %s\n", (unsigned)(i + 1), qaQuestion(listItems[i]).c_str());
  Serial.println("[book] Serial me number bhejo (jaise 2) = wo sawal kholo");
  listSel = listTop = 0;
  screen = SCR_LIST;
  dirty = true;
  lastActivity = millis();
}

static void askGemini(const std::string& q) {
  if (!USE_GEMINI) { bookFind(q); return; }         // Gemini band: SD card se dhoondho
  if (!connectWiFi(10000)) {
    bool idHit = false;                             // no WiFi: try the SD card instead
    std::vector<uint16_t> hits = qaSearch(q, 30, &idHit);
    if (!hits.empty()) { listItems = hits; bookOpen(0, "(No WiFi: qa.txt se)\n"); return; }
    setAnswer("No WiFi!\nCode me WiFi naam/password check karo, ya hotspot on karo.");
    return;
  }
  showMsg("Asking Gemini...", "", q.substr(0, COLS), q.size() > COLS ? q.substr(COLS, COLS) : "");
  Serial.printf("[you] %s\n", q.c_str());
  std::string raw, err;
  if (geminiAsk(q, raw, err)) {
    std::string clean = logic::cleanForScreen(raw);
    Serial.printf("[gemini] %s\n", clean.c_str());
    chat.push_back({q, clean.substr(0, 800)});
    while (chat.size() > MAX_CHAT_TURNS) chat.erase(chat.begin());
    setAnswer(clean);
  } else {
    Serial.printf("[gemini] ERROR %s\n", err.c_str());
    setAnswer("Error: " + logic::cleanForScreen(err));
  }
}

// ===================================================================
//  PART G: TYPING + KEY ACTIONS
// ===================================================================
static void commitTap() { tapKey = -1; }

static void insertText(const std::string& s) {
  if (input.size() + s.size() > 400) return;
  input.insert(cursorPos, s);
  cursorPos += s.size();
}

static void typeLetter(uint8_t k) {
  const char* set = T9[digitOf(k)];
  int n = (int)strlen(set);
  uint32_t now = millis();
  if (k == tapKey && now - tapTime < TAP_TIMEOUT_MS && cursorPos > 0 && n > 1) {
    tapIdx = (tapIdx + 1) % n;                     // same key again -> next letter
    char c = set[tapIdx];
    input[cursorPos - 1] = textMode == 2 ? (char)toupper(c) : c;
  } else {
    tapIdx = 0;
    char c = set[0];
    insertText(std::string(1, textMode == 2 ? (char)toupper(c) : c));
  }
  tapKey = n > 1 ? k : -1;
  tapTime = now;
}

static void submit() {
  commitTap();
  std::string q = input;
  size_t a = q.find_first_not_of(' '), b = q.find_last_not_of(' ');
  q = (a == std::string::npos) ? std::string() : q.substr(a, b - a + 1);
  if (mode == MODE_BOOK) { bookFind(q); return; }
  if (q.empty()) return;
  if (mode == MODE_AI) {
    askGemini(q);
  } else {
    double v;
    std::string err;
    if (evaluator.eval(q, v, err)) { calcResult = logic::formatNumber(v); evaluator.ans = v; }
    else calcResult = err;
    Serial.printf("[calc] %s = %s\n", q.c_str(), calcResult.c_str());
    calcShown = true;
  }
}

static void showWifiInfo() {
  infoLines.clear();
  if (!USE_GEMINI) {
    infoLines = {"WiFi band hai", "(USE_GEMINI 0)", "Sirf SD + CALC", "AC : back"};
  } else if (WiFi.status() == WL_CONNECTED) {
    infoLines.push_back("WiFi: connected");
    infoLines.push_back(WiFi.SSID().c_str());
    infoLines.push_back(std::string("IP ") + WiFi.localIP().toString().c_str());
    infoLines.push_back("Signal " + std::to_string(WiFi.RSSI()) + " dBm");
  } else {
    infoLines = {"WiFi: NOT connected", "= : retry", "SSID/password check", "AC : back"};
  }
  screen = SCR_INFO;
  dirty = true;
}

static void handleMenuKey(uint8_t k) {
  switch (k) {
    case K_1: keyTest(); screen = SCR_INPUT; break;
    case K_2: runCalibration(); screen = SCR_INPUT; break;
    case K_3: showWifiInfo(); return;
    case K_4:
      angleDeg = !angleDeg;
      evaluator.degrees = angleDeg;
      prefs.putBool("deg", angleDeg);
      break;
    case K_5: chat.clear(); showToast("New chat"); screen = SCR_INPUT; break;
    case K_6:
      showMsg("SD card...", "loading qa.txt");
      qaLoad();
      listItems.clear();
      showToast(qaStatus > 0 ? "SD: " + std::to_string(qaStatus) + " sawal"
                             : (qaStatus == -2 ? "SD ok, qa.txt nahi" : "SD card nahi mila"));
      screen = SCR_INPUT;
      break;
    case K_AC: case K_ON: case K_MENU: case K_DEL: screen = SCR_INPUT; break;
  }
  dirty = true;
}

static void handleKey(uint8_t k) {
  dirty = true;
  if (screen == SCR_MENU) { handleMenuKey(k); return; }
  if (screen == SCR_INFO) {
    if (k == K_EQ && USE_GEMINI) { connectWiFi(10000); showWifiInfo(); }
    else screen = SCR_INPUT;
    return;
  }

  bool sh = shiftOn;
  if (k != K_SHIFT) shiftOn = false;

  // ---- keys that work everywhere ----
  switch (k) {
    case K_SHIFT: shiftOn = !sh; return;
    case K_ALPHA:
      commitTap();
      textMode = (textMode + 1) % 3;
      if (screen == SCR_ANSWER) { screen = SCR_INPUT; input.clear(); cursorPos = 0; }
      showToast(textMode == 0 ? "123 (numbers)" : (textMode == 1 ? "abc (letters)" : "ABC (CAPS)"));
      return;
    case K_MENU:
      commitTap();
      if (sh) { screen = SCR_MENU; return; }
#if USE_GEMINI
      mode = (uint8_t)((mode + 1) % 3);            // AI -> CALC -> BOOK -> AI
#else
      mode = mode == MODE_BOOK ? MODE_CALC : MODE_BOOK;   // Gemini band: BOOK <-> CALC
#endif
      calcShown = false;
      screen = SCR_INPUT;
      showToast(mode == MODE_AI ? "AI mode (Gemini)" : (mode == MODE_CALC ? "CALC mode (offline)" : "BOOK mode (qa.txt)"));
      return;
    case K_OPTN:
      if (sh) { if (!ansLines.empty()) screen = SCR_ANSWER; }
      else { chat.clear(); showToast("New chat"); }
      return;
    case K_AC:
      if (sh) { setScreenPower(false); return; }    // SHIFT+AC = screen off (like Casio OFF)
      // fall through
    case K_ON:
      commitTap();
      input.clear(); cursorPos = 0; topRow = 0; calcShown = false;
      screen = SCR_INPUT;
      return;
  }

  // ---- BOOK result list ----
  if (screen == SCR_LIST) {
    int n = (int)listItems.size();
    switch (k) {
      case K_UP:    if (listSel > 0) listSel--; return;
      case K_DOWN:  if (listSel + 1 < n) listSel++; return;
      case K_LEFT:  listSel = max(0, listSel - 3); return;
      case K_RIGHT: listSel = max(0, min(n - 1, listSel + 3)); return;
      case K_EQ:    bookOpen(listSel); return;
      case K_DEL:   screen = SCR_INPUT; return;
      default:                                      // start typing a new search
        input.clear(); cursorPos = 0; topRow = 0;
        screen = SCR_INPUT;
        break;
    }
  }

  // ---- answer screen ----
  if (screen == SCR_ANSWER) {
    int n = (int)ansLines.size();
    switch (k) {
      case K_UP:    if (ansTop > 0) ansTop--; return;
      case K_DOWN:  if (ansTop + 4 < n) ansTop++; return;
      case K_RIGHT: ansTop = min(ansTop + 4, max(0, n - 4)); return;
      case K_LEFT:
      case K_DEL:                                   // BOOK: back to the list, else edit the question
        screen = (ansFromBook && listItems.size() > 1) ? SCR_LIST : SCR_INPUT;
        return;
      case K_EQ:    return;
      default:                                      // start typing a new (follow-up) question
        input.clear(); cursorPos = 0; topRow = 0;
        screen = SCR_INPUT;
        break;
    }
  }

  // ---- input screen ----
  switch (k) {
    case K_LEFT:  commitTap(); calcShown = false; if (cursorPos > 0) cursorPos--; return;
    case K_RIGHT: commitTap(); calcShown = false; if (cursorPos < input.size()) cursorPos++; return;
    case K_UP:
      commitTap();
      if (cursorPos >= (size_t)COLS) cursorPos -= COLS;
      else if (mode != MODE_CALC && !ansLines.empty()) screen = SCR_ANSWER;
      return;
    case K_DOWN:  commitTap(); cursorPos = min(cursorPos + COLS, input.size()); return;
    case K_DEL:
      commitTap();
      calcShown = false;
      if (cursorPos > 0) { input.erase(cursorPos - 1, 1); cursorPos--; }
      return;
    case K_EQ: submit(); return;
  }

  // CALC mode: after a result, an operator continues from Ans, anything else starts fresh
  if (mode == MODE_CALC && calcShown) {
    calcShown = false;
    if (isOperatorKey(k)) { input = "Ans"; cursorPos = 3; }
    else { input.clear(); cursorPos = 0; }
    topRow = 0;
  }

  if (textMode > 0 && digitOf(k) >= 0 && !sh) { typeLetter(k); return; }  // SHIFT+digit = digit
  commitTap();
  insertText(keyText(k, sh));
}

// ===================================================================
//  PART H: SETUP + LOOP
// ===================================================================
static void updateBattery() {
#if PIN_BATTERY >= 0
  int mv = (int)analogReadMilliVolts(PIN_BATTERY) * 2;   // 100k/100k divider
  int pct = (mv - 3300) * 100 / (4150 - 3300);
  pct = constrain(pct, 0, 100);
  if (pct != batteryPct) { batteryPct = pct; dirty = true; }
#endif
}

void setup() {
  Serial.begin(115200);
#if ARDUINO_USB_CDC_ON_BOOT
  Serial.setTxTimeoutMs(0);                        // don't block when USB not connected
#endif
  delay(200);
  powerButtonInit();
  Wire.begin(PIN_SDA, PIN_SCL);
  Wire.setClock(400000);

  uint8_t foundOled = i2cPresent(0x3C) ? 0x3C : (i2cPresent(0x3D) ? 0x3D : 0);
  if (foundOled) oledAddr = foundOled;
  oled.begin(SSD1306_SWITCHCAPVCC, oledAddr);
  oled.setTextWrap(false);
  if (!foundOled) Serial.println("[oled] NOT FOUND (check SDA=GPIO8, SCL=GPIO9, VCC, GND)");

  for (uint8_t a = 0x20; a <= 0x27; a++) if (i2cPresent(a)) { pcfAddr = a; break; }
  Serial.printf("[kbd] PCF8575 %s 0x%02X\n", pcfAddr ? "found at" : "NOT FOUND", pcfAddr);
  if (!pcfAddr) {
    showMsg("PCF8575 not found!", "Check SDA/SCL/VCC/GND", "Keypad disabled.", "Serial test works.");
    delay(3000);
  }
  pcfWrite(0xFFFF);
  detectStuckLines();
  detectShortedLines();

  prefs.begin("gcalc", false);
  angleDeg = prefs.getBool("deg", true);
  evaluator.degrees = angleDeg;
  bool haveMap = loadKeymap();

#if PIN_SD_CS >= 0
  showMsg(APP_TITLE, "       v1.6", "SD card...");
  qaLoad();
  std::string sdLine = qaStatus > 0 ? "SD: " + std::to_string(qaStatus) + " sawal"
                     : (qaStatus == -2 ? "SD ok, qa.txt nahi" : "SD card nahi mila");
#else
  std::string sdLine;
#endif
  showMsg(APP_TITLE, "       v1.6", sdLine, "Hold a key = remap");
  for (uint32_t t0 = millis(); millis() - t0 < 1500;) { pollKeyboard(); pollPowerButton(); delay(10); }
  bool remap = false;
  if (keyIsDown()) {
    showMsg("Keep holding 2s", "to REMAP keys...", "", "Release = cancel");
    remap = true;
    for (uint32_t t0 = millis(); millis() - t0 < 2000;) {
      pollKeyboard();
      if (!keyIsDown()) { remap = false; break; }
      delay(10);
    }
  }
  if (pcfAddr && (!haveMap || remap)) runCalibration();
  keypadReady = pcfAddr && loadKeymap();

#if USE_GEMINI
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(true);                             // modem sleep = less battery
  WiFi.setAutoReconnect(true);
  connectWiFi(8000);
#else
  setCpuFrequencyMhz(80);                          // WiFi nahi: kam speed = kam battery
  Serial.println("[wifi] band (USE_GEMINI 0): sirf SD card + CALC");
#endif

  updateBattery();
  lastActivity = millis();
  dirty = true;
  Serial.println("[ready] Tip: Serial Monitor me sawal likh ke Enter dabao (keypad ke bina test).");
  if (mode == MODE_BOOK && START_IN_BOOK) bookFind("");   // seedha saare sawal ki list
}

void loop() {
  pollPowerButton();
  uint32_t now = millis();

  if (now - lastScanMs >= 10) {
    lastScanMs = now;
    int code = pollKeyboard();
    if (code >= 0) {
      lastActivity = now;
      if (screenOff) {
        setScreenPower(true);                      // first press only wakes the screen
      } else if (codeToKey[code] != 0xFF) {
        handleKey(codeToKey[code]);
      } else {
        showToast("Unmapped key! SHIFT+MENU");
      }
    }
  }

  // Serial test: type a question in Serial Monitor (115200, Newline) and press Enter
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') {
      if (!serialBuf.empty()) {
        if (screenOff) setScreenPower(true);
        bool number = serialBuf.size() <= 4 && std::all_of(serialBuf.begin(), serialBuf.end(), [](char c) { return c >= '0' && c <= '9'; });
        if (screen == SCR_LIST && number) {        // BOOK list: "2" = open result 2
          bookOpen(atoi(serialBuf.c_str()) - 1);
          serialBuf.clear();
        } else {
          input = serialBuf;
          cursorPos = input.size();
          serialBuf.clear();
          screen = SCR_INPUT;
          submit();
        }
        lastActivity = millis();
        dirty = true;
      }
    } else if (serialBuf.size() < 400) {
      serialBuf += c;
    }
  }

  now = millis();
  if (tapKey >= 0 && now - tapTime >= TAP_TIMEOUT_MS) { tapKey = -1; dirty = true; }
  if (toastUntil && now >= toastUntil) { toastUntil = 0; dirty = true; }
  if (now - lastBlink >= 500) {
    lastBlink = now;
    blinkOn = !blinkOn;
    if (screen == SCR_INPUT && !calcShown) dirty = true;
    static uint8_t ticks = 0;
    if (++ticks % 4 == 0) dirty = true;            // redraw every 2 s: fixes the OLED if it reset
  }
  if (keypadReady && !screenOff && now - lastActivity > SCREEN_OFF_MS) setScreenPower(false);
#if PIN_POWER_BTN >= 0
  if (AUTO_SLEEP_MS > 0 && now - lastActivity > (uint32_t)AUTO_SLEEP_MS) goToSleep("auto: der tak koi key nahi");
#endif
  if (now - lastBattMs > 15000) { lastBattMs = now; updateBattery(); }

  if (dirty) render();
}
