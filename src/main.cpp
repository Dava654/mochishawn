#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <time.h>
#include <esp_system.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Fonts/FreeSansBoldOblique9pt7b.h>
#include <Fonts/FreeSansBold12pt7b.h>

// ==========================================
// WiFi & NTP (WIB UTC+7)
// ==========================================
constexpr const char* WIFI_SSID = "nama";
constexpr const char* WIFI_PASS = "        "; // 8 spasi
constexpr long GMT_OFFSET_SEC   = 7 * 3600;
constexpr int  DST_OFFSET_SEC   = 0;
bool timeSynced = false;

// ==========================================
// Pin Mapping (ESP32-C3 SuperMini)
// ==========================================
constexpr uint8_t PIN_OLED_SDA = 20;
constexpr uint8_t PIN_OLED_SCL = 21;
constexpr uint8_t PIN_TOUCH    = 1;  // TTP223 I/O
constexpr uint8_t PIN_BUZZER   = 2;  // LOA (+)

constexpr uint8_t SCREEN_WIDTH  = 128;
constexpr uint8_t SCREEN_HEIGHT = 64;

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
bool oledReady = false;

uint8_t scanI2COnPins(uint8_t sda, uint8_t scl) {
  Wire.end();
  Wire.begin(sda, scl);
  Wire.setClock(100000);
  delay(100);

  uint8_t foundAddr = 0;
  for (uint8_t addr = 1; addr < 127; addr++) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() == 0) {
      if (addr == 0x3C || addr == 0x3D || foundAddr == 0) {
        foundAddr = addr;
      }
    }
  }
  return foundAddr;
}

uint8_t scanI2C() {
  uint8_t addr = scanI2COnPins(PIN_OLED_SDA, PIN_OLED_SCL);
  if (addr == 0) {
    addr = scanI2COnPins(PIN_OLED_SCL, PIN_OLED_SDA);
    if (addr == 0) {
      Wire.end();
      Wire.begin(PIN_OLED_SDA, PIN_OLED_SCL);
      Wire.setClock(100000);
    }
  }
  return addr;
}

// ==========================================
// Non-blocking Sound Sequencer
// ==========================================
struct Note {
  uint16_t freq;      // 0 = jeda
  uint16_t duration;  // ms
};

constexpr size_t MAX_NOTES = 32;
Note soundQueue[MAX_NOTES];
size_t soundLen = 0;
size_t soundIdx = 0;
unsigned long noteStartMs = 0;
bool soundPlaying = false;

void playSound(const Note* notes, size_t count) {
  noTone(PIN_BUZZER);
  soundLen = min(count, MAX_NOTES);
  for (size_t i = 0; i < soundLen; i++) {
    soundQueue[i] = notes[i];
  }
  soundIdx = 0;
  soundPlaying = (soundLen > 0);
  if (soundPlaying) {
    noteStartMs = millis();
    if (soundQueue[0].freq > 0) {
      tone(PIN_BUZZER, soundQueue[0].freq);
    }
  }
}

void updateSound() {
  if (!soundPlaying) return;
  unsigned long now = millis();
  if (now - noteStartMs >= soundQueue[soundIdx].duration) {
    soundIdx++;
    if (soundIdx >= soundLen) {
      noTone(PIN_BUZZER);
      soundPlaying = false;
    } else {
      noteStartMs = now;
      if (soundQueue[soundIdx].freq > 0) {
        tone(PIN_BUZZER, soundQueue[soundIdx].freq);
      } else {
        noTone(PIN_BUZZER);
      }
    }
  }
}

// ==========================================
// Efek Suara Disesuaikan Panjang & Karakternya
// ==========================================
const Note SFX_BOOT[] = {
  {523, 45}, {659, 45}, {784, 50}, {1046, 65}, {1568, 120}
};

// Tidur: napas pelan lembut
const Note SFX_SLEEP[] = {
  {260, 220}, {220, 260}, {0, 280}, {250, 220}, {210, 280}
};

// Penasaran: "hmm?" naik penasaran kiri-kanan
const Note SFX_CURIOUS[] = {
  {440, 70}, {587, 110}, {0, 120}, {494, 70}, {698, 120}
};

// Bosan / Menguap: suara menguap panjang menurun perlahan (~1.35 detik)
const Note SFX_BORED[] = {
  {560, 110}, {520, 130}, {470, 150}, {420, 170},
  {370, 190}, {320, 220}, {270, 260}
};

// Sedih: nada sedih menangis pelan lalu lega hangat saat diusap (~2.1 detik)
const Note SFX_SAD[] = {
  {587, 150}, {523, 160}, {440, 180}, {392, 240},
  {0, 140},
  {349, 150}, {392, 160}, {440, 180}, {523, 280}
};

// Cool: kedip percaya diri "ting!"
const Note SFX_COOL[] = {
  {988, 50}, {1480, 95}, {0, 40}, {1976, 120}
};

// Senang: ceria berbinar & loncat-loncat
const Note SFX_HAPPY[] = {
  {587, 55}, {784, 55}, {988, 60}, {1319, 85},
  {0, 45}, {1175, 55}, {1568, 120}
};

// Malu: suara imut malu-malu
const Note SFX_SHY[] = {
  {880, 55}, {1046, 65}, {0, 70}, {988, 55}, {1175, 85}
};

// Kaget: membesar tiba-tiba "boing!"
const Note SFX_SURPRISED[] = {
  {420, 35}, {840, 40}, {1480, 110}
};

// Meleleh: meluncur turun panjang sesuai animasi meleleh (~1.4 detik)
const Note SFX_MELT[] = {
  {900, 90}, {780, 100}, {660, 110}, {550, 120},
  {450, 130}, {360, 150}, {280, 170}, {210, 220}, {160, 260}
};

// Sentuh 1x -> Seneng Salting (seperti dielus tuannya)
const Note SFX_SALTING[] = {
  {784, 50}, {988, 50}, {1319, 65}, {0, 35},
  {1175, 50}, {1568, 70}, {1976, 110}
};

// Sentuh 2x -> Tampilkan Waktu (chime jam halus)
const Note SFX_CLOCK[] = {
  {1046, 65}, {1568, 120}
};

// Marah! Suara lebih panjang & intens (~1.6 detik)
const Note SFX_ANGRY[] = {
  {240, 70}, {920, 70}, {210, 70}, {980, 70},
  {190, 80}, {1040, 80}, {170, 90}, {1100, 90},
  {160, 100}, {1140, 100}, {150, 130}, {120, 180},
  {140, 150}, {110, 220}
};

// Sentuh lama -> Mengejek! Nada jahil panjang (~1.75 detik)
const Note SFX_MOCKING[] = {
  {784, 110}, {659, 110}, {880, 130}, {784, 130},
  {0, 60},
  {988, 95}, {880, 95}, {1046, 120}, {784, 180},
  {0, 70},
  {659, 95}, {784, 95}, {659, 120}, {523, 240}
};

// ==========================================
// Daftar Mood Lengkap
// ==========================================
enum Mood {
  MOOD_NORMAL = 0,
  MOOD_SLEEP,      // Tidur: mata merem, kepala naik-turun pelan
  MOOD_CURIOUS,    // Penasaran: mata melirik kanan-kiri
  MOOD_BORED,      // Bosan: mata setengah tertutup, menguap
  MOOD_SAD,        // Sedih: mata berkaca-kaca
  MOOD_COOL,       // Cool: mata menyipit, kedip sebelah
  MOOD_HAPPY,      // Senang: mata berbinar & loncat kecil
  MOOD_SHY,        // Malu: mata mengintip, pipi merona
  MOOD_SURPRISED,  // Kaget: mata membesar tiba-tiba
  MOOD_MELT,       // Meleleh: ekspresi wajah perlahan turun
  MOOD_SALTING,    // Sentuh 1x: seneng salting lirik ke atas + pipi merona
  MOOD_CLOCK,      // Sentuh 2x: tampilkan jam/tanggal dari WiFi NTP
  MOOD_ANGRY,      // Marah (alis turun, badan bergetar)
  MOOD_MOCKING     // Sentuh lama: mengejek (;P melet jahil)
};

Mood currentMood = MOOD_NORMAL;
unsigned long moodStartMs = 0;
unsigned long moodDurationMs = 4500;

// Smooth eye parameters
float curLW = 28, curLH = 30, curRW = 28, curRH = 30;
float tgtLW = 28, tgtLH = 30, tgtRW = 28, tgtRH = 30;
float curOffX = 0, curOffY = 0;
float tgtOffX = 0, tgtOffY = 0;

unsigned long nextBlinkMs = 2000;
bool isBlinking = false;
unsigned long blinkStartMs = 0;
uint8_t doubleBlinkPending = 0;

unsigned long nextLookMs = 1400;
unsigned long nextAutoMoodMs = 5000;
uint8_t lastRandomMood = 255;

// Touch state machine (1x = risih geram, 2x = marah, tahan lama = mengejek)
bool rawTouchLast = false;
bool touchStable = false;
unsigned long lastDebounceMs = 0;
unsigned long touchDownMs = 0;
unsigned long lastTapReleaseMs = 0;
uint8_t tapCount = 0;
bool longPressTriggered = false;

constexpr unsigned long DEBOUNCE_MS = 25;
constexpr unsigned long LONG_PRESS_MS = 650;
constexpr unsigned long DOUBLE_TAP_WINDOW_MS = 320;

void setMood(Mood m, unsigned long durationMs, bool withSound = true) {
  currentMood = m;
  moodStartMs = millis();
  moodDurationMs = durationMs;

  switch (m) {
    case MOOD_NORMAL:
      tgtLW = 28; tgtLH = 30;
      tgtRW = 28; tgtRH = 30;
      tgtOffX = 0; tgtOffY = 0;
      break;

    case MOOD_SLEEP:
      tgtLW = 30; tgtLH = 4;
      tgtRW = 30; tgtRH = 4;
      tgtOffX = 0; tgtOffY = 6;
      if (withSound) playSound(SFX_SLEEP, sizeof(SFX_SLEEP) / sizeof(Note));
      break;

    case MOOD_CURIOUS:
      tgtLW = 30; tgtLH = 32;
      tgtRW = 26; tgtRH = 22;
      tgtOffX = -8; tgtOffY = -2;
      if (withSound) playSound(SFX_CURIOUS, sizeof(SFX_CURIOUS) / sizeof(Note));
      break;

    case MOOD_BORED:
      tgtLW = 28; tgtLH = 12;
      tgtRW = 28; tgtRH = 12;
      tgtOffX = 0; tgtOffY = -2;
      if (withSound) playSound(SFX_BORED, sizeof(SFX_BORED) / sizeof(Note));
      break;

    case MOOD_SAD:
      tgtLW = 28; tgtLH = 24;
      tgtRW = 28; tgtRH = 24;
      tgtOffX = 0; tgtOffY = 4;
      if (withSound) playSound(SFX_SAD, sizeof(SFX_SAD) / sizeof(Note));
      break;

    case MOOD_COOL:
      tgtLW = 30; tgtLH = 12;
      tgtRW = 30; tgtRH = 4;
      tgtOffX = 3; tgtOffY = 0;
      if (withSound) playSound(SFX_COOL, sizeof(SFX_COOL) / sizeof(Note));
      break;

    case MOOD_HAPPY:
      tgtLW = 30; tgtLH = 30;
      tgtRW = 30; tgtRH = 30;
      tgtOffX = 0; tgtOffY = -2;
      if (withSound) playSound(SFX_HAPPY, sizeof(SFX_HAPPY) / sizeof(Note));
      break;

    case MOOD_SHY:
      tgtLW = 24; tgtLH = 20;
      tgtRW = 24; tgtRH = 20;
      tgtOffX = 8; tgtOffY = 4;
      if (withSound) playSound(SFX_SHY, sizeof(SFX_SHY) / sizeof(Note));
      break;

    case MOOD_SURPRISED:
      tgtLW = 34; tgtLH = 40;
      tgtRW = 34; tgtRH = 40;
      tgtOffX = 0; tgtOffY = -3;
      if (withSound) playSound(SFX_SURPRISED, sizeof(SFX_SURPRISED) / sizeof(Note));
      break;

    case MOOD_MELT:
      tgtLW = 28; tgtLH = 28;
      tgtRW = 28; tgtRH = 28;
      tgtOffX = 0; tgtOffY = 0;
      if (withSound) playSound(SFX_MELT, sizeof(SFX_MELT) / sizeof(Note));
      break;

    case MOOD_SALTING:
      tgtLW = 28; tgtLH = 22;
      tgtRW = 28; tgtRH = 22;
      tgtOffX = 4; tgtOffY = -10; // Lirik ke atas salting
      if (withSound) playSound(SFX_SALTING, sizeof(SFX_SALTING) / sizeof(Note));
      break;

    case MOOD_CLOCK:
      tgtLW = 28; tgtLH = 30;
      tgtRW = 28; tgtRH = 30;
      tgtOffX = 0; tgtOffY = 0;
      if (withSound) playSound(SFX_CLOCK, sizeof(SFX_CLOCK) / sizeof(Note));
      break;

    case MOOD_ANGRY:
      tgtLW = 30; tgtLH = 24;
      tgtRW = 30; tgtRH = 24;
      tgtOffX = 0; tgtOffY = 2;
      if (withSound) playSound(SFX_ANGRY, sizeof(SFX_ANGRY) / sizeof(Note));
      break;

    case MOOD_MOCKING:
      tgtLW = 28; tgtLH = 16;
      tgtRW = 28; tgtRH = 16;
      tgtOffX = 0; tgtOffY = -4;
      if (withSound) playSound(SFX_MOCKING, sizeof(SFX_MOCKING) / sizeof(Note));
      break;
  }
}

// ==========================================
// Intro Gen-Z Aesthetic ("hi i'am shawn")
// ==========================================
void drawCornerBrackets(int padX, int padY, int len) {
  int x1 = padX, y1 = padY;
  int x2 = 127 - padX, y2 = 63 - padY;
  // Kiri atas
  display.drawFastHLine(x1, y1, len, SSD1306_WHITE);
  display.drawFastVLine(x1, y1, len, SSD1306_WHITE);
  // Kanan atas
  display.drawFastHLine(x2 - len + 1, y1, len, SSD1306_WHITE);
  display.drawFastVLine(x2, y1, len, SSD1306_WHITE);
  // Kiri bawah
  display.drawFastHLine(x1, y2, len, SSD1306_WHITE);
  display.drawFastVLine(x1, y2 - len + 1, len, SSD1306_WHITE);
  // Kanan bawah
  display.drawFastHLine(x2 - len + 1, y2, len, SSD1306_WHITE);
  display.drawFastVLine(x2, y2 - len + 1, len, SSD1306_WHITE);
}

void drawMiniStar(int cx, int cy, int r) {
  display.drawFastHLine(cx - r, cy, r * 2 + 1, SSD1306_WHITE);
  display.drawFastVLine(cx, cy - r, r * 2 + 1, SSD1306_WHITE);
}

void delayWithSound(unsigned long ms) {
  unsigned long start = millis();
  while (millis() - start < ms) {
    updateSound();
    delay(5);
  }
}

void showIntro() {
  if (!oledReady) return;

  int16_t x1, y1;
  uint16_t w1, h1;

  // 1. Frame corner brackets snap masuk dari luar
  for (int pad = 20; pad >= 3; pad -= 3) {
    display.clearDisplay();
    drawCornerBrackets(pad, pad / 2, 8);
    display.display();
    delayWithSound(22);
  }

  // 2. Efek ketik "hi i'am" dengan font miring modern + kursor
  const char* hiText = "hi i'am";
  display.setTextColor(SSD1306_WHITE);
  display.setFont(&FreeSansBoldOblique9pt7b);
  display.getTextBounds(hiText, 0, 0, &x1, &y1, &w1, &h1);
  int hiX = (128 - (int)w1) / 2;

  String typed = "";
  for (int i = 0; hiText[i] != '\0'; i++) {
    typed += hiText[i];
    display.clearDisplay();
    drawCornerBrackets(3, 2, 8);
    display.setFont(&FreeSansBoldOblique9pt7b);
    display.setCursor(hiX, 21);
    display.print(typed);
    display.print("_");
    display.display();
    delayWithSound(55);
  }

  // 3. "SHAWN" meluncur naik + efek glitch & flash invert ala editan Gen-Z
  display.setFont(&FreeSansBold12pt7b);
  display.getTextBounds("shawn", 0, 0, &x1, &y1, &w1, &h1);
  int shawnX = (128 - (int)w1) / 2;

  for (int yPos = 68; yPos >= 44; yPos -= 6) {
    display.clearDisplay();
    drawCornerBrackets(3, 2, 8);
    display.setFont(&FreeSansBoldOblique9pt7b);
    display.setCursor(hiX, 21);
    display.print(hiText);

    display.setFont(&FreeSansBold12pt7b);
    display.setCursor(shawnX, yPos);
    display.print("shawn");
    display.display();
    delayWithSound(22);
  }

  // Glitch + Invert flash singkat
  for (int g = 0; g < 3; g++) {
    display.invertDisplay(g % 2 == 0);
    display.clearDisplay();
    drawCornerBrackets(3, 2, 8);
    display.setFont(&FreeSansBoldOblique9pt7b);
    display.setCursor(hiX, 21);
    display.print(hiText);
    display.setFont(&FreeSansBold12pt7b);
    display.setCursor(shawnX + (g % 2 == 0 ? -3 : 3), 44);
    display.print("shawn");
    display.display();
    delayWithSound(45);
  }
  display.invertDisplay(false);

  // 4. Pill loading bar + bintang berkilau di bawah "shawn"
  for (int pct = 0; pct <= 100; pct += 10) {
    display.clearDisplay();
    drawCornerBrackets(3, 2, 8);

    display.setFont(&FreeSansBoldOblique9pt7b);
    display.setCursor(hiX, 21);
    display.print(hiText);

    display.setFont(&FreeSansBold12pt7b);
    display.setCursor(shawnX, 44);
    display.print("shawn");

    // Bintang kecil berkedip di kiri & kanan
    int starR = ((pct / 10) % 2 == 0) ? 3 : 2;
    drawMiniStar(18, 36, starR);
    drawMiniStar(110, 16, starR);

    // Pill progress bar modern
    display.drawRoundRect(24, 52, 80, 6, 3, SSD1306_WHITE);
    int fillW = (76 * pct) / 100;
    if (fillW > 2) {
      display.fillRoundRect(26, 54, fillW, 2, 1, SSD1306_WHITE);
    }

    display.display();
    delayWithSound(65);
  }

  display.setFont(nullptr);
  delayWithSound(450);
}

// ==========================================
// Render Semua Ekspresi Gerak
// ==========================================
void drawSparkle(int cx, int cy, int r) {
  display.drawLine(cx - r, cy, cx + r, cy, SSD1306_BLACK);
  display.drawLine(cx, cy - r, cx, cy + r, SSD1306_BLACK);
  display.fillCircle(cx, cy, 2, SSD1306_BLACK);
}

void drawBlush(int cx, int cy) {
  for (int i = -6; i <= 6; i += 4) {
    display.drawLine(cx + i - 2, cy + 3, cx + i + 2, cy - 3, SSD1306_WHITE);
  }
}

void renderMochi() {
  unsigned long now = millis();
  unsigned long elapsed = now - moodStartMs;
  unsigned long remaining = (moodDurationMs > elapsed) ? (moodDurationMs - elapsed) : 0;
  display.clearDisplay();

  // Hitung target dinamis per tahap (build-up -> peak -> cool-down) agar tidak dadakan
  float dynLW = tgtLW, dynLH = tgtLH, dynRW = tgtRW, dynRH = tgtRH;
  float dynOffX = tgtOffX, dynOffY = tgtOffY;
  float floatY = sinf(now / 650.0f) * 1.5f;
  int shakeX = 0, shakeY = 0;

  if (currentMood == MOOD_SLEEP) {
    if (elapsed < 700) {
      // Tahap 1: Kelopak turun pelan
      float p = (float)elapsed / 700.0f;
      dynLH = 30.0f - p * 26.0f;
      dynRH = 30.0f - p * 26.0f;
      dynOffY = p * 6.0f;
    } else if (remaining < 1100) {
      // Tahap 3: Bangun pelan (kelopak terbuka setengah lalu kedip)
      float p = 1.0f - ((float)remaining / 1100.0f);
      if (p > 0.45f && p < 0.62f) {
        dynLH = 3.0f; dynRH = 3.0f;
      } else {
        dynLH = 4.0f + p * 26.0f;
        dynRH = 4.0f + p * 26.0f;
      }
      dynOffY = (1.0f - p) * 6.0f;
      floatY = sinf(now / 700.0f) * (4.0f - p * 2.5f);
    } else {
      // Tahap 2: Tidur nyenyak naik-turun pelan
      dynLH = 4.0f; dynRH = 4.0f;
      floatY = sinf(now / 950.0f) * 4.0f;
    }
  } else if (currentMood == MOOD_CURIOUS) {
    if (remaining < 600) {
      // Mereda kembali ke tengah & ukuran normal
      float p = 1.0f - ((float)remaining / 600.0f);
      dynLW = 30.0f - p * 2.0f;
      dynLH = 32.0f - p * 2.0f;
      dynRW = 26.0f + p * 2.0f;
      dynRH = 22.0f + p * 8.0f;
      dynOffX = tgtOffX * (1.0f - p);
      dynOffY = tgtOffY * (1.0f - p);
    }
  } else if (currentMood == MOOD_BORED) {
    if (remaining < 750) {
      // Selesai menguap: kelopak naik kembali ke normal
      float p = 1.0f - ((float)remaining / 750.0f);
      dynLH = 12.0f + p * 18.0f;
      dynRH = 12.0f + p * 18.0f;
      dynOffY = -2.0f * (1.0f - p);
    }
  } else if (currentMood == MOOD_SAD) {
    if (remaining < 800) {
      // Setelah air mata diusap: mata lega & terbuka pelan ke normal
      float p = 1.0f - ((float)remaining / 800.0f);
      dynLH = 24.0f + p * 6.0f;
      dynRH = 24.0f + p * 6.0f;
      dynOffY = 4.0f * (1.0f - p);
    }
  } else if (currentMood == MOOD_COOL) {
    if (remaining < 450) {
      // Mata yang kedip terbuka kembali halus
      float p = 1.0f - ((float)remaining / 450.0f);
      dynLH = 12.0f + p * 18.0f;
      dynRH = 4.0f + p * 26.0f;
      dynOffX = 3.0f * (1.0f - p);
    }
  } else if (currentMood == MOOD_HAPPY) {
    float amp = 6.0f;
    if (elapsed < 350) amp *= (float)elapsed / 350.0f;
    else if (remaining < 550) amp *= (float)remaining / 550.0f;
    floatY = -fabsf(sinf(now / 150.0f)) * amp;
    if (remaining < 550) {
      float p = 1.0f - ((float)remaining / 550.0f);
      dynLW = 30.0f - p * 2.0f;
      dynRW = 30.0f - p * 2.0f;
      dynOffY = -2.0f * (1.0f - p);
    }
  } else if (currentMood == MOOD_SHY) {
    if (remaining < 550) {
      float p = 1.0f - ((float)remaining / 550.0f);
      dynLW = 24.0f + p * 4.0f;
      dynLH = 20.0f + p * 10.0f;
      dynRW = 24.0f + p * 4.0f;
      dynRH = 20.0f + p * 10.0f;
      dynOffX = 8.0f * (1.0f - p);
      dynOffY = 4.0f * (1.0f - p);
    }
  } else if (currentMood == MOOD_SURPRISED) {
    if (remaining < 550) {
      // Kaget mereda kembali ke ukuran mata normal
      float p = 1.0f - ((float)remaining / 550.0f);
      dynLW = 34.0f - p * 6.0f;
      dynLH = 40.0f - p * 10.0f;
      dynRW = 34.0f - p * 6.0f;
      dynRH = 40.0f - p * 10.0f;
      dynOffY = -3.0f * (1.0f - p);
    }
  } else if (currentMood == MOOD_MELT) {
    if (elapsed < 1800) {
      // Perlahan meleleh turun
      float p = (float)elapsed / 1800.0f;
      floatY = p * 22.0f;
    } else if (elapsed < 2400) {
      // Diam meleleh di bawah
      floatY = 22.0f;
    } else {
      // Perlahan naik & memadat kembali ke tengah
      float p = min(1.0f, (float)(elapsed - 2400) / 1100.0f);
      floatY = (1.0f - p) * 22.0f;
    }
  } else if (currentMood == MOOD_SALTING) {
    float amp = 1.0f;
    if (elapsed < 300) amp = (float)elapsed / 300.0f;
    else if (remaining < 550) amp = (float)remaining / 550.0f;
    shakeX = (int)(sinf(now / 95.0f) * 3.0f * amp);
    floatY = -fabsf(sinf(now / 140.0f)) * 4.0f * amp;
    if (remaining < 550) {
      float p = 1.0f - ((float)remaining / 550.0f);
      dynLH = 22.0f + p * 8.0f;
      dynRH = 22.0f + p * 8.0f;
      dynOffX = 4.0f * (1.0f - p);
      dynOffY = -10.0f * (1.0f - p);
    }
  } else if (currentMood == MOOD_ANGRY) {
    float amp = (remaining < 600) ? ((float)remaining / 600.0f) : 1.0f;
    shakeX = (int)(random(-3, 4) * amp);
    shakeY = (int)(random(-3, 4) * amp);
    floatY = 0.0f;
  } else if (currentMood == MOOD_MOCKING) {
    float amp = 1.0f;
    if (elapsed < 300) amp = (float)elapsed / 300.0f;
    else if (remaining < 550) amp = (float)remaining / 550.0f;
    shakeX = (int)(sinf(now / 105.0f) * 4.0f * amp);
    if (remaining < 550) {
      float p = 1.0f - ((float)remaining / 550.0f);
      dynLH = 16.0f + p * 14.0f;
      dynRH = 16.0f + p * 14.0f;
      dynOffY = -4.0f * (1.0f - p);
    }
  }

  float hSpeed = isBlinking ? 0.55f : 0.25f;
  curLW += (dynLW - curLW) * 0.24f;
  curRW += (dynRW - curRW) * 0.24f;
  curLH += ((isBlinking ? 2.0f : dynLH) - curLH) * hSpeed;
  curRH += ((isBlinking ? 2.0f : dynRH) - curRH) * hSpeed;
  curOffX += (dynOffX - curOffX) * 0.20f;
  curOffY += (dynOffY - curOffY) * 0.20f;

  int leftX  = 38 + (int)curOffX + shakeX;
  int rightX = 90 + (int)curOffX + shakeX;
  int eyeY   = 30 + (int)(curOffY + floatY) + shakeY;

  int lw = max(6, (int)curLW);
  int lh = max(2, (int)curLH);
  int rw = max(6, (int)curRW);
  int rh = max(2, (int)curRH);

  switch (currentMood) {
    case MOOD_SLEEP: {
      // Mata mengikuti curLH agar fase turun & bangun terlihat mulus
      int h = max(3, lh);
      int rad = min(8, min(lw, h) / 3);
      display.fillRoundRect(leftX - lw / 2, eyeY - h / 2, lw, h, rad, SSD1306_WHITE);
      display.fillRoundRect(rightX - rw / 2, eyeY - h / 2, rw, h, rad, SSD1306_WHITE);
      break;
    }

    case MOOD_BORED: {
      display.fillRoundRect(leftX - lw / 2, eyeY - lh / 2, lw, lh, 4, SSD1306_WHITE);
      display.fillRoundRect(rightX - rw / 2, eyeY - rh / 2, rw, rh, 4, SSD1306_WHITE);
      if (remaining >= 750) {
        display.fillRect(leftX - lw / 2 - 2, eyeY - lh / 2 - 4, lw + 4, 6, SSD1306_BLACK);
        display.fillRect(rightX - rw / 2 - 2, eyeY - rh / 2 - 4, rw + 4, 6, SSD1306_BLACK);
        if (elapsed >= 400 && elapsed <= 2400) {
          float yawnPhase = sinf((float)(elapsed - 400) / 2000.0f * PI);
          int mouthR = max(2, (int)(yawnPhase * 9.0f));
          display.fillCircle(64, 50, mouthR, SSD1306_WHITE);
          if (mouthR > 4) {
            display.fillCircle(64, 50, mouthR - 2, SSD1306_BLACK);
          }
        }
      }
      break;
    }

    case MOOD_SAD: {
      // Mata sayu berkaca-kaca -> menangis -> tangan mengusap -> lega & normal pelan
      display.fillRoundRect(leftX - lw / 2, eyeY - lh / 2, lw, lh, 7, SSD1306_WHITE);
      display.fillRoundRect(rightX - rw / 2, eyeY - rh / 2, rw, rh, 7, SSD1306_WHITE);

      if (remaining >= 800) {
        display.fillTriangle(leftX - lw / 2 - 2, eyeY - lh / 2 - 2,
                             leftX + 2, eyeY - lh / 2 - 2,
                             leftX - lw / 2 - 2, eyeY - 2, SSD1306_BLACK);
        display.fillTriangle(rightX + rw / 2 + 2, eyeY - rh / 2 - 2,
                             rightX - 2, eyeY - rh / 2 - 2,
                             rightX + rw / 2 + 2, eyeY - 2, SSD1306_BLACK);

        int shimmer = ((now / 180) % 2 == 0) ? 3 : 2;
        display.fillCircle(leftX - 4, eyeY + 4, shimmer, SSD1306_BLACK);
        display.fillCircle(rightX + 4, eyeY + 4, shimmer, SSD1306_BLACK);

        int quiver = (elapsed < 1800 && (now / 120) % 2 == 0) ? 1 : 0;
        display.drawCircleHelper(64, 55 + quiver, 7, 1, SSD1306_WHITE);
        display.drawCircleHelper(64, 55 + quiver, 7, 2, SSD1306_WHITE);
      }

      // Air mata menetes (fase 400 - 2200 ms)
      if (elapsed >= 400 && elapsed < 2200) {
        int drop1Y = eyeY + 12 + (int)((elapsed % 700) / 45);
        int drop2Y = eyeY + 14 + (int)(((elapsed + 350) % 700) / 45);
        if (drop1Y < 58) {
          display.fillCircle(leftX - 4, drop1Y, 3, SSD1306_WHITE);
          display.fillTriangle(leftX - 4, drop1Y - 5, leftX - 7, drop1Y, leftX - 1, drop1Y, SSD1306_WHITE);
        }
        if (drop2Y < 58) {
          display.fillCircle(rightX + 4, drop2Y, 3, SSD1306_WHITE);
          display.fillTriangle(rightX + 4, drop2Y - 5, rightX + 1, drop2Y, rightX + 7, drop2Y, SSD1306_WHITE);
        }
      }

      // Tangan muncul & mengusap air mata (fase 1600 - 3600 ms)
      if (elapsed >= 1600 && elapsed <= 3600) {
        float t = (float)(elapsed - 1600) / 2000.0f;
        int handX, handY;
        if (t < 0.2f) {
          float p = t / 0.2f;
          handX = (int)(-16 + p * 46);
          handY = (int)(64 - p * 20);
        } else if (t < 0.8f) {
          float p = (t - 0.2f) / 0.6f;
          handX = 30 + (int)(sinf(p * PI * 2.5f) * 32.0f + 32.0f);
          handY = 44 + (int)(sinf(p * PI * 4.0f) * 2.0f);
        } else {
          float p = (t - 0.8f) / 0.2f;
          handX = 94 + (int)(p * 40);
          handY = 44 + (int)(p * 22);
        }

        display.fillRoundRect(handX - 9, handY - 1, 18, 14, 6, SSD1306_BLACK);
        display.fillRoundRect(handX - 7, handY + 1, 14, 10, 5, SSD1306_WHITE);
        display.fillRoundRect(handX - 5, handY + 10, 10, 14, 3, SSD1306_WHITE);
      }
      break;
    }

    case MOOD_COOL: {
      int lRad = min(8, min(lw, lh) / 3);
      display.fillRoundRect(leftX - lw / 2, eyeY - lh / 2, lw, lh, lRad, SSD1306_WHITE);
      if (remaining >= 450) {
        display.fillRect(leftX - lw / 2 - 2, eyeY - lh / 2 - 3, lw + 4, 5, SSD1306_BLACK);
        for (int t = 0; t < 3; t++) {
          display.drawCircleHelper(rightX, eyeY + 5 + t, 12, 1, SSD1306_WHITE);
          display.drawCircleHelper(rightX, eyeY + 5 + t, 12, 2, SSD1306_WHITE);
        }
      } else {
        int rRad = min(8, min(rw, rh) / 3);
        display.fillRoundRect(rightX - rw / 2, eyeY - rh / 2, rw, rh, rRad, SSD1306_WHITE);
      }
      break;
    }

    case MOOD_HAPPY: {
      display.fillRoundRect(leftX - lw / 2, eyeY - lh / 2, lw, lh, 8, SSD1306_WHITE);
      display.fillRoundRect(rightX - rw / 2, eyeY - rh / 2, rw, rh, 8, SSD1306_WHITE);
      if (remaining >= 450) {
        int sp = ((now / 140) % 2 == 0) ? 6 : 4;
        drawSparkle(leftX, eyeY - 2, sp);
        drawSparkle(rightX, eyeY - 2, sp);
      }
      break;
    }

    case MOOD_SHY: {
      display.fillRoundRect(leftX - lw / 2, eyeY - lh / 2, lw, lh, 6, SSD1306_WHITE);
      display.fillRoundRect(rightX - rw / 2, eyeY - rh / 2, rw, rh, 6, SSD1306_WHITE);
      if (remaining >= 500) {
        display.fillCircle(leftX + 3, eyeY + 2, 3, SSD1306_BLACK);
        display.fillCircle(rightX + 3, eyeY + 2, 3, SSD1306_BLACK);
        drawBlush(28, 49);
        drawBlush(100, 49);
      }
      break;
    }

    case MOOD_SURPRISED: {
      int lRad = min(13, min(lw, lh) / 2);
      int rRad = min(13, min(rw, rh) / 2);
      display.fillRoundRect(leftX - lw / 2, eyeY - lh / 2, lw, lh, lRad, SSD1306_WHITE);
      display.fillRoundRect(rightX - rw / 2, eyeY - rh / 2, rw, rh, rRad, SSD1306_WHITE);
      if (remaining >= 400) {
        display.fillCircle(leftX, eyeY, 4, SSD1306_BLACK);
        display.fillCircle(rightX, eyeY, 4, SSD1306_BLACK);
      }
      break;
    }

    case MOOD_MELT: {
      float meltAmt = 0.0f;
      if (elapsed < 1800) meltAmt = (float)elapsed / 1800.0f;
      else if (elapsed < 2400) meltAmt = 1.0f;
      else meltAmt = max(0.0f, 1.0f - (float)(elapsed - 2400) / 1100.0f);

      int stretch = (int)(meltAmt * 10.0f);
      display.fillRoundRect(leftX - lw / 2, eyeY - lh / 2, lw, max(4, lh - stretch), 6, SSD1306_WHITE);
      display.fillRoundRect(rightX - rw / 2, eyeY - rh / 2, rw, max(4, rh - stretch), 6, SSD1306_WHITE);
      if (meltAmt > 0.15f) {
        int dripLen = (int)(meltAmt * 8.0f);
        display.fillRoundRect(leftX - 5, min(58, eyeY + 5), 5, 3 + dripLen, 2, SSD1306_WHITE);
        display.fillRoundRect(rightX + 2, min(58, eyeY + 7), 5, 2 + dripLen, 2, SSD1306_WHITE);
      }
      break;
    }

    case MOOD_SALTING: {
      // Sentuh 1x -> Seneng salting (tahap akhir mereda kembali ke mata normal)
      if (remaining >= 500) {
        for (int t = 0; t < 3; t++) {
          display.drawCircleHelper(leftX, eyeY + 6 + t, 12, 1, SSD1306_WHITE);
          display.drawCircleHelper(leftX, eyeY + 6 + t, 12, 2, SSD1306_WHITE);
          display.drawCircleHelper(rightX, eyeY + 6 + t, 12, 1, SSD1306_WHITE);
          display.drawCircleHelper(rightX, eyeY + 6 + t, 12, 2, SSD1306_WHITE);
        }
        drawBlush(26, 42);
        drawBlush(102, 42);
        display.drawPixel(61 + shakeX, 46, SSD1306_WHITE);
        display.drawPixel(62 + shakeX, 47, SSD1306_WHITE);
        display.drawPixel(63 + shakeX, 46, SSD1306_WHITE);
        display.drawPixel(64 + shakeX, 46, SSD1306_WHITE);
        display.drawPixel(65 + shakeX, 47, SSD1306_WHITE);
        display.drawPixel(66 + shakeX, 46, SSD1306_WHITE);
      } else {
        int lRad = min(8, min(lw, lh) / 3);
        int rRad = min(8, min(rw, rh) / 3);
        display.fillRoundRect(leftX - lw / 2, eyeY - lh / 2, lw, lh, lRad, SSD1306_WHITE);
        display.fillRoundRect(rightX - rw / 2, eyeY - rh / 2, rw, rh, rRad, SSD1306_WHITE);
      }
      break;
    }

    case MOOD_CLOCK: {
      struct tm timeinfo;
      bool gotTime = getLocalTime(&timeinfo, 10) && (timeinfo.tm_year > (2020 - 1900));
      if (gotTime) {
        timeSynced = true;
        char timeBuf[16];
        char dateBuf[32];
        snprintf(timeBuf, sizeof(timeBuf), "%02d:%02d", timeinfo.tm_hour, timeinfo.tm_min);
        const char* hari[] = {"Min", "Sen", "Sel", "Rab", "Kam", "Jum", "Sab"};
        snprintf(dateBuf, sizeof(dateBuf), "%s, %02d/%02d/%04d",
                 hari[timeinfo.tm_wday], timeinfo.tm_mday, timeinfo.tm_mon + 1, timeinfo.tm_year + 1900);

        display.setTextColor(SSD1306_WHITE);
        display.setFont(&FreeSansBold12pt7b);
        int16_t x1, y1;
        uint16_t w1, h1;
        display.getTextBounds(timeBuf, 0, 0, &x1, &y1, &w1, &h1);
        display.setCursor((128 - w1) / 2 - 12, 34);
        display.print(timeBuf);

        display.setFont(nullptr);
        display.setTextSize(1);
        display.setCursor((128 - w1) / 2 + w1 - 6, 24);
        display.printf(":%02d", timeinfo.tm_sec);

        display.setCursor(22, 49);
        display.print(dateBuf);
      } else {
        display.setFont(nullptr);
        display.setTextColor(SSD1306_WHITE);
        display.setTextSize(1);
        display.setCursor(16, 18);
        display.print("WiFi: ");
        display.print(WIFI_SSID);
        display.setCursor(16, 34);
        if (WiFi.status() == WL_CONNECTED) {
          display.print("Sync waktu NTP...");
        } else {
          display.print("Menghubungkan...");
        }
      }
      break;
    }

    case MOOD_ANGRY: {
      display.fillRoundRect(leftX - lw / 2, eyeY - lh / 2, lw, lh, 6, SSD1306_WHITE);
      display.fillRoundRect(rightX - rw / 2, eyeY - rh / 2, rw, rh, 6, SSD1306_WHITE);
      if (remaining >= 600) {
        if ((now / 100) % 2 == 0) {
          display.fillCircle(leftX + 2, eyeY + 2, 4, SSD1306_BLACK);
          display.fillCircle(rightX - 2, eyeY + 2, 4, SSD1306_BLACK);
        }
        display.fillTriangle(leftX - lw / 2 - 2, eyeY - lh / 2 - 2,
                             leftX + lw / 2 + 4, eyeY - lh / 2 - 2,
                             leftX + lw / 2 + 4, eyeY + 2, SSD1306_BLACK);
        display.fillTriangle(rightX + rw / 2 + 2, eyeY - rh / 2 - 2,
                             rightX - rw / 2 - 4, eyeY - rh / 2 - 2,
                             rightX - rw / 2 - 4, eyeY + 2, SSD1306_BLACK);
        for (int i = 0; i < 4; i++) {
          int mx = 52 + i * 6 + shakeX;
          display.drawLine(mx, 54 + shakeY, mx + 3, 50 + shakeY, SSD1306_WHITE);
          display.drawLine(mx + 3, 50 + shakeY, mx + 6, 54 + shakeY, SSD1306_WHITE);
        }
      }
      break;
    }

    case MOOD_MOCKING: {
      // Sentuh lama -> Mengejek (;P + lidah melet + TANGAN NGEJEK goyang-goyang!)
      if (remaining >= 500) {
        // Mata kiri '<' jahil
        for (int t = -1; t <= 1; t++) {
          display.drawLine(leftX - 10, eyeY - 8 + t, leftX + 8, eyeY + t, SSD1306_WHITE);
          display.drawLine(leftX + 8, eyeY + t, leftX - 10, eyeY + 8 + t, SSD1306_WHITE);
        }
        // Mata kanan terbuka jahil dengan pupil goyang
        display.fillRoundRect(rightX - 13, eyeY - 12, 26, 24, 8, SSD1306_WHITE);
        display.fillCircle(rightX - 3, eyeY + (int)(sinf(now / 120.0f) * 3.0f), 4, SSD1306_BLACK);

        // Lidah melet goyang-goyang
        int tongueBob = (int)(fabsf(sinf(now / 110.0f)) * 4.0f);
        display.drawFastHLine(50 + shakeX, 46, 28, SSD1306_WHITE);
        display.fillRoundRect(57 + shakeX, 46, 14, 10 + tongueBob, 6, SSD1306_WHITE);
        display.drawFastVLine(64 + shakeX, 48, 6 + tongueBob / 2, SSD1306_BLACK);

        // Tangan mungil ngeselin melambai-lambai di samping kiri & kanan pipi ("weeek!")
        int handSlide = (elapsed < 300) ? (int)((1.0f - (float)elapsed / 300.0f) * 24.0f) : 0;
        int waveL = (int)(sinf(now / 85.0f) * 5.0f);
        int waveR = (int)(cosf(now / 85.0f) * 5.0f);

        // Tangan kiri (telapak + 3 jari melambai)
        int lx = 15 - handSlide;
        int ly = 44 + waveL;
        display.fillRoundRect(lx - 6, ly, 12, 13, 4, SSD1306_WHITE);
        display.fillRoundRect(lx - 6, ly - 6, 3, 8, 1, SSD1306_WHITE);
        display.fillRoundRect(lx - 1, ly - 8, 3, 10, 1, SSD1306_WHITE);
        display.fillRoundRect(lx + 4, ly - 6, 3, 8, 1, SSD1306_WHITE);

        // Tangan kanan (telapak + 3 jari melambai)
        int rx = 112 + handSlide;
        int ry = 44 + waveR;
        display.fillRoundRect(rx - 6, ry, 12, 13, 4, SSD1306_WHITE);
        display.fillRoundRect(rx - 7, ry - 6, 3, 8, 1, SSD1306_WHITE);
        display.fillRoundRect(rx - 2, ry - 8, 3, 10, 1, SSD1306_WHITE);
        display.fillRoundRect(rx + 3, ry - 6, 3, 8, 1, SSD1306_WHITE);
      } else {
        // Tahap akhir mereda kembali ke mata normal
        int lRad = min(8, min(lw, lh) / 3);
        int rRad = min(8, min(rw, rh) / 3);
        display.fillRoundRect(leftX - lw / 2, eyeY - lh / 2, lw, lh, lRad, SSD1306_WHITE);
        display.fillRoundRect(rightX - rw / 2, eyeY - rh / 2, rw, rh, rRad, SSD1306_WHITE);
      }
      break;
    }

    case MOOD_CURIOUS:
    case MOOD_NORMAL:
    default: {
      int lRad = min(8, min(lw, lh) / 3);
      int rRad = min(8, min(rw, rh) / 3);
      display.fillRoundRect(leftX - lw / 2, eyeY - lh / 2, lw, lh, lRad, SSD1306_WHITE);
      display.fillRoundRect(rightX - rw / 2, eyeY - rh / 2, rw, rh, rRad, SSD1306_WHITE);
      break;
    }
  }

  display.display();
}

// ==========================================
// Setup & Main Loop
// ==========================================
void startWiFiLowPower() {
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setTxPower(WIFI_POWER_8_5dBm);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  configTime(GMT_OFFSET_SEC, DST_OFFSET_SEC, "pool.ntp.org", "time.google.com", "time.nist.gov");
}

void stopWiFi() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}

void syncWiFiAndTime() {
  delay(150);
  startWiFiLowPower();

  if (oledReady) {
    display.clearDisplay();
    display.setFont(nullptr);
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(14, 20);
    display.print("Konek WiFi: ");
    display.print(WIFI_SSID);
    display.setCursor(14, 34);
    display.print("Ambil waktu...");
    display.display();
  }

  unsigned long startWait = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - startWait < 6000)) {
    delay(200);
  }

  if (WiFi.status() == WL_CONNECTED) {
    struct tm timeinfo;
    if (getLocalTime(&timeinfo, 2500) && (timeinfo.tm_year > (2020 - 1900))) {
      timeSynced = true;
      stopWiFi();
    }
  } else {
    stopWiFi();
  }
}

void setup() {
  Serial.begin(115200);
  esp_reset_reason_t resetReason = esp_reset_reason();
  Serial.printf("Boot reset reason: %d\n", (int)resetReason);

  // Pastikan radio WiFi mati saat awal boot untuk mencegah lonjakan arus
  WiFi.persistent(false);
  WiFi.mode(WIFI_OFF);

  randomSeed(esp_random());

  pinMode(PIN_TOUCH, INPUT);
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_BUZZER, LOW);

  // Jeda stabilisasi tegangan sebelum menyalakan OLED
  delay(600);
  uint8_t detectedAddr = scanI2C();
  uint8_t tryAddr = (detectedAddr != 0) ? detectedAddr : 0x3C;

  oledReady = display.begin(SSD1306_SWITCHCAPVCC, tryAddr, true, false);

  playSound(SFX_BOOT, sizeof(SFX_BOOT) / sizeof(Note));
  showIntro();

  // Jika sebelumnya reset karena brownout (drop daya), lewati auto-WiFi agar tidak boot loop
  if (resetReason != ESP_RST_BROWNOUT) {
    syncWiFiAndTime();
  } else {
    Serial.println("Skip auto-WiFi setelah brownout reset");
  }

  setMood(MOOD_NORMAL, 4200, false);
}

void loop() {
  unsigned long now = millis();
  updateSound();

  // Cek sinkronisasi waktu otomatis bila WiFi sedang aktif
  if (!timeSynced && WiFi.status() == WL_CONNECTED) {
    static unsigned long lastNtpCheckMs = 0;
    if (now - lastNtpCheckMs >= 2000) {
      lastNtpCheckMs = now;
      struct tm timeinfo;
      if (getLocalTime(&timeinfo, 5) && (timeinfo.tm_year > (2020 - 1900))) {
        timeSynced = true;
        stopWiFi();
      }
    }
  }

  // 1. Sensor sentuh TTP223:
  //    - Sentuh 1x    -> Seneng salting lirik ke atas (MOOD_SALTING)
  //    - Sentuh 2x    -> Tampilkan waktu WiFi NTP (MOOD_CLOCK)
  //    - Sentuh lama  -> Mengejek (MOOD_MOCKING)
  bool rawTouch = (digitalRead(PIN_TOUCH) == HIGH);
  if (rawTouch != rawTouchLast) {
    lastDebounceMs = now;
    rawTouchLast = rawTouch;
  }

  if ((now - lastDebounceMs) >= DEBOUNCE_MS && rawTouch != touchStable) {
    touchStable = rawTouch;
    if (touchStable) {
      touchDownMs = now;
      longPressTriggered = false;
    } else if (!longPressTriggered) {
      tapCount++;
      lastTapReleaseMs = now;
      if (tapCount >= 2) {
        tapCount = 0;
        if (!timeSynced && WiFi.getMode() == WIFI_OFF) {
          startWiFiLowPower();
        }
        setMood(MOOD_CLOCK, 4500, true);
      }
    }
  }

  // Sentuh lama -> Mengejek!
  if (touchStable && !longPressTriggered && (now - touchDownMs >= LONG_PRESS_MS)) {
    longPressTriggered = true;
    tapCount = 0;
    setMood(MOOD_MOCKING, 2600, true);
  }

  // Selama masih ditahan saat mengejek, tahan fase puncak (elapsed >= 500ms) agar tangan tetap muncul & melambai
  if (touchStable && longPressTriggered) {
    if (now - moodStartMs > 600) {
      moodStartMs = now - 600;
    }
    if (!soundPlaying) {
      playSound(SFX_MOCKING, sizeof(SFX_MOCKING) / sizeof(Note));
    }
  }

  // Jika cuma 1 tap dan lewat jendela double-tap -> Seneng Salting
  if (tapCount == 1 && !touchStable && (now - lastTapReleaseMs >= DOUBLE_TAP_WINDOW_MS)) {
    tapCount = 0;
    setMood(MOOD_SALTING, 2600, true);
  }

  // 2. Kembali ke NORMAL setelah durasi mood selesai
  if (currentMood != MOOD_NORMAL && (now - moodStartMs >= moodDurationMs)) {
    setMood(MOOD_NORMAL, 4200, false);
    nextAutoMoodMs = now + random(3500, 6500);
  }

  // 3. Animasi saat NORMAL (kedip & lirik hening) + pindah mood acak dengan suara sesuai ekspresi
  if (currentMood == MOOD_NORMAL) {
    if (!isBlinking && now >= nextBlinkMs) {
      isBlinking = true;
      blinkStartMs = now;
      if (doubleBlinkPending == 0 && random(0, 4) == 0) {
        doubleBlinkPending = 1;
      }
    } else if (isBlinking && (now - blinkStartMs >= 115)) {
      isBlinking = false;
      if (doubleBlinkPending > 0) {
        doubleBlinkPending = 0;
        nextBlinkMs = now + 150;
      } else {
        nextBlinkMs = now + random(1800, 4200);
      }
    }

    if (now >= nextLookMs) {
      tgtOffX = random(-2, 3) * 5.0f;
      tgtOffY = random(-1, 2) * 3.0f;
      nextLookMs = now + random(1200, 2800);
    }

    if (now >= nextAutoMoodMs) {
      const Mood autoPool[] = {
        MOOD_SLEEP, MOOD_CURIOUS, MOOD_BORED,
        MOOD_SAD, MOOD_COOL, MOOD_HAPPY,
        MOOD_SHY, MOOD_SURPRISED, MOOD_MELT
      };
      const unsigned long durPool[] = {
        4200, 3000, 3400,
        4400, 2200, 3000,
        3000, 2200, 3600
      };

      uint8_t idx = random(0, 9);
      if (idx == lastRandomMood) idx = (idx + 1) % 9;
      lastRandomMood = idx;

      setMood(autoPool[idx], durPool[idx], true);
    }
  } else if (currentMood == MOOD_CURIOUS) {
    if (now >= nextLookMs) {
      tgtOffX = -tgtOffX;
      nextLookMs = now + 1000;
    }
  }

  // 4. Render OLED ~40 FPS
  static unsigned long lastRenderMs = 0;
  if (oledReady && (now - lastRenderMs >= 24)) {
    lastRenderMs = now;
    renderMochi();
  }
}
