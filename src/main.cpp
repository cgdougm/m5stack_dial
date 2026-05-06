#include <M5Dial.h>
#include <WiFi.h>
#include <time.h>
#include <math.h>
#include "secrets.h"

// Set this to your local POSIX TZ string. A few common ones:
//   US Pacific:  "PST8PDT,M3.2.0,M11.1.0"
//   US Mountain: "MST7MDT,M3.2.0,M11.1.0"
//   US Central:  "CST6CDT,M3.2.0,M11.1.0"
//   US Eastern:  "EST5EDT,M3.2.0,M11.1.0"
//   UTC:         "UTC0"
#define LOCAL_TZ        "PST8PDT,M3.2.0,M11.1.0"
#define NTP_SERVER      "pool.ntp.org"

#define MIN_MINUTES     1
#define MAX_MINUTES     60
#define ENC_PER_DETENT  4

enum State { ST_IDLE, ST_SETTING, ST_RUNNING, ST_ALARM };

static State        state           = ST_IDLE;
static int          setMinutes      = 5;
static uint32_t     timerStartMs    = 0;
static uint32_t     timerDurationMs = 0;
static long         lastEncRaw      = 0;
static uint32_t     lastTickMs      = 0;
static uint32_t     lastClockMs     = 0;
static uint32_t     lastAlarmPulse  = 0;
static int          lastShownSec    = -1;
static int          lastShownMin    = -1;
static String       lastClockStr    = "";

static M5Canvas canvas(&M5Dial.Display);

// ---------------- helpers ----------------

static uint16_t hsvToRgb565(float h, float s, float v) {
    h = fmodf(h, 360.0f); if (h < 0) h += 360.0f;
    float c = v * s;
    float hh = h / 60.0f;
    float x = c * (1.0f - fabsf(fmodf(hh, 2.0f) - 1.0f));
    float r=0, g=0, b=0;
    if      (hh < 1) { r=c; g=x; }
    else if (hh < 2) { r=x; g=c; }
    else if (hh < 3) { g=c; b=x; }
    else if (hh < 4) { g=x; b=c; }
    else if (hh < 5) { r=x; b=c; }
    else             { r=c; b=x; }
    float m = v - c;
    uint8_t R = (uint8_t)((r + m) * 255.0f);
    uint8_t G = (uint8_t)((g + m) * 255.0f);
    uint8_t B = (uint8_t)((b + m) * 255.0f);
    return M5Dial.Display.color565(R, G, B);
}

// "Haptic": M5Dial has a piezo buzzer, not a true vibration motor — so this
// is a low-frequency buzz rather than a desk-shaking vibration.
static void haptic(uint16_t freq, uint32_t durMs) {
    M5Dial.Speaker.tone(freq, durMs);
}

static String formatMMSS(int totalSec) {
    if (totalSec < 0) totalSec = 0;
    char buf[8];
    snprintf(buf, sizeof(buf), "%02d:%02d", totalSec / 60, totalSec % 60);
    return String(buf);
}

static String currentClockString() {
    struct tm tm;
    if (getLocalTime(&tm, 50)) {
        char buf[16];
        strftime(buf, sizeof(buf), "%H:%M", &tm);
        return String(buf);
    }
    auto t = M5Dial.Rtc.getTime();
    char buf[16];
    snprintf(buf, sizeof(buf), "%02d:%02d", t.hours, t.minutes);
    return String(buf);
}

// ---------------- WiFi / NTP ----------------

static void setupWiFi() {
    M5Dial.Display.fillScreen(TFT_BLACK);
    M5Dial.Display.setTextDatum(middle_center);
    M5Dial.Display.setTextColor(TFT_WHITE, TFT_BLACK);
    M5Dial.Display.setTextSize(2);
    M5Dial.Display.drawString("WiFi...", 120, 120);

    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 8000) {
        delay(150);
    }
}

static void syncNTP() {
    if (WiFi.status() != WL_CONNECTED) return;
    M5Dial.Display.fillScreen(TFT_BLACK);
    M5Dial.Display.drawString("NTP sync", 120, 120);

    configTzTime(LOCAL_TZ, NTP_SERVER);

    struct tm tm;
    if (getLocalTime(&tm, 5000)) {
        m5::rtc_date_t d{(uint16_t)(tm.tm_year + 1900),
                         (uint8_t)(tm.tm_mon + 1),
                         (uint8_t)tm.tm_mday,
                         (uint8_t)tm.tm_wday};
        m5::rtc_time_t t{(int8_t)tm.tm_hour, (int8_t)tm.tm_min, (int8_t)tm.tm_sec};
        M5Dial.Rtc.setDate(d);
        M5Dial.Rtc.setTime(t);
    }
}

// ---------------- drawing ----------------

static void drawColorTilesToCanvas(float warmRatio) {
    // warmRatio in [0,1]: 0 = cool (cyan), 1 = warm (red)
    if (warmRatio < 0) warmRatio = 0;
    if (warmRatio > 1) warmRatio = 1;
    float baseHue = 180.0f - 180.0f * warmRatio;  // cyan -> red

    const int tile = 60;  // 4x4 grid covers 240x240
    for (int y = 0; y < 4; y++) {
        for (int x = 0; x < 4; x++) {
            float jitter = (float)random(-25, 26);          // ±25°
            float hue    = baseHue + jitter;
            float sat    = 0.75f + (random(0, 26) / 100.0f); // .75-1.0
            float val    = 0.85f + (random(0, 16) / 100.0f); // .85-1.0
            canvas.fillRect(x * tile, y * tile, tile, tile, hsvToRgb565(hue, sat, val));
        }
    }
    // Center disk so the countdown text is readable.
    canvas.fillCircle(120, 120, 75, TFT_BLACK);
}

static void drawIdle(bool force = false) {
    String now = currentClockString();
    if (!force && now == lastClockStr) return;
    lastClockStr = now;

    M5Dial.Display.fillScreen(TFT_BLACK);
    M5Dial.Display.setTextColor(TFT_WHITE, TFT_BLACK);
    M5Dial.Display.setTextDatum(middle_center);
    M5Dial.Display.setTextSize(1);
    M5Dial.Display.setFont(&fonts::Font7);   // 7-seg LCD-style
    M5Dial.Display.drawString(now, 120, 110);

    M5Dial.Display.setFont(&fonts::Font2);
    M5Dial.Display.setTextColor(TFT_DARKGREY, TFT_BLACK);
    M5Dial.Display.drawString("turn to set timer", 120, 175);
}

static void drawSetting(bool force = false) {
    if (!force && setMinutes == lastShownMin) return;
    lastShownMin = setMinutes;

    M5Dial.Display.fillScreen(TFT_BLACK);
    M5Dial.Display.setTextDatum(middle_center);
    M5Dial.Display.setTextColor(TFT_CYAN, TFT_BLACK);
    M5Dial.Display.setFont(&fonts::Font7);
    char buf[8];
    snprintf(buf, sizeof(buf), "%d", setMinutes);
    M5Dial.Display.drawString(buf, 120, 110);

    M5Dial.Display.setFont(&fonts::Font2);
    M5Dial.Display.setTextColor(TFT_WHITE, TFT_BLACK);
    M5Dial.Display.drawString(setMinutes == 1 ? "minute" : "minutes", 120, 60);
    M5Dial.Display.setTextColor(TFT_DARKGREY, TFT_BLACK);
    M5Dial.Display.drawString("press to start", 120, 180);
}

static void drawRunning() {
    uint32_t elapsed = millis() - timerStartMs;
    if (elapsed > timerDurationMs) elapsed = timerDurationMs;
    int remainingSec = (int)((timerDurationMs - elapsed + 999) / 1000);
    float warmRatio  = 1.0f - ((float)(timerDurationMs - elapsed) / (float)timerDurationMs);
    lastShownSec = remainingSec;

    canvas.fillSprite(TFT_BLACK);
    drawColorTilesToCanvas(warmRatio);

    canvas.setTextDatum(middle_center);
    canvas.setTextColor(TFT_WHITE, TFT_BLACK);
    canvas.setFont(&fonts::Font7);
    canvas.drawString(formatMMSS(remainingSec), 120, 120);

    canvas.pushSprite(0, 0);
}

static void drawAlarm(bool flash) {
    M5Dial.Display.fillScreen(flash ? TFT_RED : TFT_BLACK);
    M5Dial.Display.setTextDatum(middle_center);
    M5Dial.Display.setTextColor(flash ? TFT_BLACK : TFT_RED, flash ? TFT_RED : TFT_BLACK);
    M5Dial.Display.setFont(&fonts::Font7);
    M5Dial.Display.drawString("TIME!", 120, 110);
    M5Dial.Display.setFont(&fonts::Font2);
    M5Dial.Display.drawString("press to dismiss", 120, 180);
}

// ---------------- state transitions ----------------

static void enterIdle() {
    state = ST_IDLE;
    lastClockStr = "";
    drawIdle(true);
}

static void enterSetting() {
    state = ST_SETTING;
    lastShownMin = -1;
    drawSetting(true);
}

static void enterRunning() {
    state           = ST_RUNNING;
    timerDurationMs = (uint32_t)setMinutes * 60UL * 1000UL;
    timerStartMs    = millis();
    lastTickMs      = millis();
    lastShownSec    = -1;
    canvas.createSprite(240, 240);
    haptic(120, 120);
    drawRunning();
}

static void enterAlarm() {
    state          = ST_ALARM;
    lastAlarmPulse = 0;
    canvas.deleteSprite();
}

// ---------------- setup / loop ----------------

void setup() {
    auto cfg = M5.config();
    M5Dial.begin(cfg, /*EncoderEnable=*/true, /*RFIDEnable=*/false);
    M5Dial.Display.setRotation(0);
    M5Dial.Display.setBrightness(180);
    M5Dial.Speaker.setVolume(160);

    Serial.begin(115200);
    randomSeed((uint32_t)esp_random());

    setupWiFi();
    syncNTP();

    M5Dial.Encoder.write(0);
    lastEncRaw = 0;

    enterIdle();
}

void loop() {
    M5Dial.update();

    // ---- encoder ----
    long encNow   = M5Dial.Encoder.read();
    long rawDiff  = encNow - lastEncRaw;
    if (rawDiff >= ENC_PER_DETENT || rawDiff <= -ENC_PER_DETENT) {
        int detents = (int)(rawDiff / ENC_PER_DETENT);
        lastEncRaw += (long)detents * ENC_PER_DETENT;

        if (state == ST_IDLE || state == ST_SETTING) {
            int prev = setMinutes;
            setMinutes = constrain(setMinutes + detents, MIN_MINUTES, MAX_MINUTES);
            if (setMinutes != prev) {
                if (state == ST_IDLE) enterSetting();
                else                  drawSetting();
                haptic(2200, 8);
            }
        }
    }

    // ---- button (encoder press) ----
    if (M5Dial.BtnA.wasPressed()) {
        switch (state) {
            case ST_IDLE:                 break;  // nothing armed yet
            case ST_SETTING:  enterRunning(); break;
            case ST_RUNNING:
                M5Dial.Speaker.stop();
                enterIdle();
                break;
            case ST_ALARM:
                M5Dial.Speaker.stop();
                enterIdle();
                break;
        }
    }

    // ---- per-state tick ----
    uint32_t now = millis();
    if (state == ST_RUNNING) {
        if (now - timerStartMs >= timerDurationMs) {
            enterAlarm();
        } else if (now - lastTickMs >= 1000) {
            lastTickMs = now;
            drawRunning();
        }
    } else if (state == ST_ALARM) {
        if (now - lastAlarmPulse >= 600) {
            lastAlarmPulse = now;
            static bool flash = false;
            flash = !flash;
            drawAlarm(flash);
            M5Dial.Speaker.tone(2400, 250);
            haptic(90, 120);
        }
    } else if (state == ST_IDLE) {
        if (now - lastClockMs >= 1000) {
            lastClockMs = now;
            drawIdle();
        }
    }

    delay(5);
}
