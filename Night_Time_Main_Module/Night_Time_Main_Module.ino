/*
  BEDTIME ENFORCER — MAIN MODULE
  ================================
  Hardware: D1 Mini (ESP8266), button on D5, buzzer on D6, error LED on D7.

  Behavior:
  PHASE 1 (pre-button, starts at 10:00 PM):
  - Polls all 4 light sensor modules every 5 minutes (logged, does not
    itself trigger the buzzer).
  - Every 15 minutes, checks whether the button has been pressed yet.
    If not: sounds the buzzer and fires the payment-punishment trigger
    (stubbed out — not implemented per your request).
  - This check happens a MAX of 2 times (at the 15 and 30 minute marks).
  - If the button still hasn't been pressed after those 2 cycles,
    everything stops for the night — no more buzzing or payments.

  PHASE 2 (post-button):
  - Button press immediately ends phase 1.
  - Polls light sensors every 5 minutes for a 10-minute window
    (checks at the 5-minute and 10-minute marks).
  - If light is detected at the 5-minute check: sounds the buzzer.
  - If light is STILL detected at the 10-minute check: sounds the
    buzzer again. After the 10-minute mark, the system stops for the night.

  Wiring:
    Button:  D5 -> button -> GND   (INPUT_PULLUP, active LOW)
    Buzzer:  D6 -> buzzer(+),  buzzer(-) -> GND
    LED:     D7 -> 220ohm resistor -> LED anode, LED cathode -> GND
*/

#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <WiFiUdp.h>
#include <NTPClient.h>
#include <time.h>
#include <secrets.h>

// ---------- USER CONFIG ----------
// ssid, password, and LIGHT_MODULES (the 4 light sensor addresses) come
// from the shared secrets.h (see libraries/Secrets/).

// Pacific Time offsets from UTC, in seconds. Which one is active is worked
// out automatically at runtime (see isUsDst()/currentTzOffsetSeconds()) using
// the standard US DST rule: starts 2nd Sunday of March, ends 1st Sunday of
// November.
const long STANDARD_TZ_OFFSET_SECONDS = -8 * 3600; // PST (winter)
const long DAYLIGHT_TZ_OFFSET_SECONDS = -7 * 3600; // PDT (summer)

const int BEDTIME_HOUR = 22;  // 10 PM, 24-hour format

// ---------- PINS ----------
const int PIN_BUTTON = D5;
const int PIN_BUZZER = D6;
const int PIN_LED    = D7;

// ---------- TIMING CONSTANTS ----------
const unsigned long LIGHT_POLL_INTERVAL_MS  = 5UL * 60UL * 1000UL;  // 5 minutes
const unsigned long BUZZER_CHECK_INTERVAL_MS = 15UL * 60UL * 1000UL; // 15 minutes
const int           MAX_BUZZER_CHECKS       = 2;                     // phase 1 fires at most twice
const unsigned long CONFIRM_WINDOW_MS       = 10UL * 60UL * 1000UL;  // phase 2 total duration
const unsigned long ALARM_DURATION_MS       = 5UL * 1000UL;          // how long buzzer sounds per trigger

// ---------- STATE ----------
WiFiUDP ntpUDP;
// NTPClient is kept at a fixed UTC (offset 0); the PST/PDT offset is applied
// ourselves in getLocalBrokenDownTime() so it can change with the season.
NTPClient timeClient(ntpUDP, "pool.ntp.org", 0, 60000);

enum SystemState {
  IDLE,             // before 10pm, nothing happening
  PHASE1_PREBUTTON, // 10pm until button press or 2 missed buzzer checks
  PHASE2_POSTBUTTON,// after button press, 10-minute light confirmation window
  DONE              // finished for the night
};

SystemState state = IDLE;
unsigned long phaseStartMs = 0;      // when the current phase began
unsigned long lastLightPollMs = 0;   // last time we polled the 4 light sensors
unsigned long lastBuzzerCheckMs = 0; // last time we ran a phase-1 15-min buzzer check
int buzzerChecksSoFar = 0;           // phase 1: how many of the max 2 checks have run
int phase2PollCount = 0;             // phase 2: how many of the 2 light polls have run
bool alarmActive = false;
unsigned long alarmStartMs = 0;
int lastCheckedDay = -1; // to reset state once per day

// ---------- ERROR LED STATE ----------
bool systemError = false;          // true whenever any error condition is active
unsigned long lastBlinkToggleMs = 0;
bool ledBlinkOn = false;
const unsigned long BLINK_INTERVAL_MS = 400; // on/off period for the error blink

// ---------- SETUP ----------
void setup() {
  Serial.begin(115200);
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  pinMode(PIN_BUZZER, OUTPUT);
  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_BUZZER, LOW);
  digitalWrite(PIN_LED, LOW);

  connectWifi();
  timeClient.begin();
  syncTime();
}

// ---------- MAIN LOOP ----------
void loop() {
  timeClient.update();
  maybeResetForNewDay();

  switch (state) {
    case IDLE:
      handleIdle();
      break;
    case PHASE1_PREBUTTON:
      handlePhase1();
      break;
    case PHASE2_POSTBUTTON:
      handlePhase2();
      break;
    case DONE:
      // Nothing to do until the day rolls over.
      break;
  }

  handleAlarmTimeout();
  handleErrorLed();
  checkWifiHealth();
  delay(50); // small debounce-friendly tick
}

// ---------- STATE HANDLERS ----------
void handleIdle() {
  struct tm localTm;
  getLocalBrokenDownTime(localTm);
  int currentHour = localTm.tm_hour;
  if (currentHour >= BEDTIME_HOUR) {
    Serial.println("[STATE] 10pm reached -> starting phase 1 (pre-button)");
    state = PHASE1_PREBUTTON;
    phaseStartMs = millis();
    lastLightPollMs = millis();   // 5-min light polls count from phase start
    lastBuzzerCheckMs = millis(); // 15-min buzzer checks count from phase start
    buzzerChecksSoFar = 0;
  }
}

void handlePhase1() {
  // Button press immediately ends phase 1, no matter where we are in it.
  if (buttonPressed()) {
    Serial.println("[BUTTON] Pressed -> phase 1 ended, starting phase 2 (10-min confirmation)");
    state = PHASE2_POSTBUTTON;
    phaseStartMs = millis();
    lastLightPollMs = millis(); // 5-min light polls count from phase start
    phase2PollCount = 0;
    return;
  }

  // Light sensors polled every 5 minutes throughout phase 1 (logged only;
  // does not itself trigger the buzzer per the spec). First poll happens
  // at the 5-minute mark, not immediately at 10pm.
  if (millis() - lastLightPollMs >= LIGHT_POLL_INTERVAL_MS) {
    lastLightPollMs = millis();
    pollAllLightModules(false); // false = don't buzz on light detection in phase 1
  }

  // Every 15 minutes, check whether button has been pressed (it hasn't,
  // since we returned above if it had). Sound buzzer + fire payment.
  // Max 2 such checks total.
  if (millis() - lastBuzzerCheckMs >= BUZZER_CHECK_INTERVAL_MS) {
    lastBuzzerCheckMs = millis();
    buzzerChecksSoFar++;

    Serial.print("[PHASE1] 15-min mark reached, button still not pressed. Check ");
    Serial.print(buzzerChecksSoFar);
    Serial.print(" of ");
    Serial.println(MAX_BUZZER_CHECKS);

    soundBuzzer();
    triggerPunishmentPayment(); // stubbed out below

    if (buzzerChecksSoFar >= MAX_BUZZER_CHECKS) {
      Serial.println("[STATE] Max buzzer/payment checks reached without button press. Stopping for the night.");
      state = DONE;
    }
  }
}

void handlePhase2() {
  unsigned long elapsed = millis() - phaseStartMs;

  // Poll light sensors every 5 minutes. With a 10-minute window and a
  // 5-minute interval, this gives exactly 2 checks: the ~5-min mark and
  // the ~10-min mark. We count polls explicitly rather than comparing
  // fuzzy elapsed-time ranges, so timing drift can't cause both branches
  // below to be skipped.
  if (millis() - lastLightPollMs >= LIGHT_POLL_INTERVAL_MS) {
    lastLightPollMs = millis();
    phase2PollCount++;
    bool lightSeen = pollAllLightModules(false); // we'll decide buzzing ourselves below

    if (phase2PollCount >= 2) {
      // 10-minute (final) check: only buzz again if light is STILL detected.
      if (lightSeen) {
        Serial.println("[PHASE2] Light still detected at 10-min mark -> buzzing again.");
        soundBuzzer();
      } else {
        Serial.println("[PHASE2] No light at 10-min mark. All clear.");
      }
    } else {
      // 5-minute (first) check: buzz once if light detected.
      if (lightSeen) {
        Serial.println("[PHASE2] Light detected during confirmation window -> buzzing.");
        soundBuzzer();
      }
    }
  }

  // Window over — stop for the night.
  if (elapsed >= CONFIRM_WINDOW_MS) {
    Serial.println("[STATE] 10-minute confirmation window complete. Goodnight!");
    state = DONE;
  }
}

// ---------- LIGHT POLLING ----------
// Returns true if any of the 4 modules currently see light.
// autoBuzz: if true, immediately sounds the buzzer on detection (used
// nowhere currently, since both phases decide buzzing themselves — kept
// as an option in case you want a "buzz the instant light is seen" mode).
bool pollAllLightModules(bool autoBuzz) {
  Serial.println("[POLL] Checking light sensor modules...");
  bool anyLightDetected = false;
  bool anyModuleFailed = false;

  for (int i = 0; i < 4; i++) {
    String result = queryLightModule(LIGHT_MODULES[i]);
    Serial.print("  Module ");
    Serial.print(i + 1);
    Serial.print(": ");
    Serial.println(result);

    if (result == "LIGHT") {
      anyLightDetected = true;
    }
    if (result == "UNKNOWN") {
      anyModuleFailed = true;
    }
  }

  // Clear the error only if this poll was fully clean: wifi connected
  // and every module responded. Otherwise leave it (or leave it set —
  // reportError already fired for whichever module failed).
  if (!anyModuleFailed && WiFi.status() == WL_CONNECTED) {
    clearError();
  }

  if (anyLightDetected && autoBuzz) {
    soundBuzzer();
  }

  return anyLightDetected;
}

String queryLightModule(const char* url) {
  WiFiClient client;
  HTTPClient http;
  String result = "UNKNOWN";

  http.begin(client, url);
  http.setTimeout(3000); // don't let one unreachable module hang the whole poll cycle

  int httpCode = http.GET();
  if (httpCode == HTTP_CODE_OK) {
    result = http.getString();
    result.trim();
    result.toUpperCase();
  } else {
    Serial.print("    (request failed, code ");
    Serial.print(httpCode);
    Serial.println(")");
    reportError("Light module unreachable");
  }

  http.end();
  return result;
}

// ---------- ALARM (BUZZER ONLY) ----------
void soundBuzzer() {
  Serial.println("[ALARM] Sounding buzzer");
  digitalWrite(PIN_BUZZER, HIGH);
  alarmActive = true;
  alarmStartMs = millis();
}

// ---------- PUNISHMENT PAYMENT (STUB) ----------
// Intentionally unimplemented — you said you'd deal with this later.
// This is where a call to a payment API would go, fired once per
// missed 15-minute buzzer check in phase 1 (max 2x/night).
void triggerPunishmentPayment() {
  Serial.println("[PAYMENT] (stub) Would trigger a $5 punishment purchase here.");
}

void handleAlarmTimeout() {
  if (alarmActive && (millis() - alarmStartMs >= ALARM_DURATION_MS)) {
    digitalWrite(PIN_BUZZER, LOW);
    alarmActive = false;
  }
}

// ---------- ERROR LED (blinks whenever systemError is true) ----------
void handleErrorLed() {
  if (!systemError) {
    if (ledBlinkOn) {
      digitalWrite(PIN_LED, LOW);
      ledBlinkOn = false;
    }
    return;
  }

  if (millis() - lastBlinkToggleMs >= BLINK_INTERVAL_MS) {
    lastBlinkToggleMs = millis();
    ledBlinkOn = !ledBlinkOn;
    digitalWrite(PIN_LED, ledBlinkOn ? HIGH : LOW);
  }
}

// Call this whenever something goes wrong (failed HTTP request, wifi
// drop, etc). It's safe to call repeatedly — it just keeps the error
// flag set and logs each occurrence.
void reportError(const char* reason) {
  Serial.print("[ERROR] ");
  Serial.println(reason);
  systemError = true;
}

// Call this once whatever caused the error is confirmed resolved.
void clearError() {
  if (systemError) {
    Serial.println("[ERROR] Cleared.");
  }
  systemError = false;
}

// ---------- BUTTON ----------
bool buttonPressed() {
  // Active LOW with INPUT_PULLUP. Simple debounce via short confirm delay.
  if (digitalRead(PIN_BUTTON) == LOW) {
    delay(30);
    if (digitalRead(PIN_BUTTON) == LOW) {
      // wait for release so one press doesn't register multiple times
      while (digitalRead(PIN_BUTTON) == LOW) {
        delay(10);
      }
      return true;
    }
  }
  return false;
}

// ---------- WIFI / TIME ----------
void connectWifi() {
  Serial.print("Connecting to wifi");
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println(" connected!");
  Serial.println(WiFi.localIP());
}

void syncTime() {
  Serial.print("Syncing time via NTP");
  int attempts = 0;
  while (!timeClient.update()) {
    timeClient.forceUpdate();
    delay(500);
    Serial.print(".");
    attempts++;

    // Every ~10s, print diagnostics instead of hanging silently. NTP uses
    // UDP (port 123) — a router/firewall that blocks or throttles outbound
    // UDP, or a flaky DNS lookup of the pool hostname, will get stuck here
    // even though WiFi itself is connected fine.
    if (attempts % 20 == 0) {
      IPAddress resolvedIp;
      bool dnsOk = WiFi.hostByName("pool.ntp.org", resolvedIp);

      Serial.println();
      Serial.print("  [DIAG] still trying after ");
      Serial.print(attempts / 2);
      Serial.println("s");
      Serial.print("  [DIAG] WiFi status: ");
      Serial.println(WiFi.status() == WL_CONNECTED ? "connected" : "NOT connected");
      Serial.print("  [DIAG] local IP: ");
      Serial.println(WiFi.localIP());
      Serial.print("  [DIAG] RSSI: ");
      Serial.println(WiFi.RSSI());
      Serial.print("  [DIAG] DNS lookup of pool.ntp.org: ");
      Serial.println(dnsOk ? resolvedIp.toString() : "FAILED");
      Serial.print("Syncing time via NTP");
    }
  }
  Serial.println(" synced!");

  struct tm localTm;
  getLocalBrokenDownTime(localTm);
  char buf[9];
  snprintf(buf, sizeof(buf), "%02d:%02d:%02d", localTm.tm_hour, localTm.tm_min, localTm.tm_sec);
  Serial.print("Local time (Pacific): ");
  Serial.println(buf);
}

// ---------- TIMEZONE / DST ----------
// Sakamoto's algorithm: day of week for a given date, 0 = Sunday.
int dayOfWeek(int year, int month, int day) {
  static const int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  if (month < 3) year -= 1;
  return (year + year / 4 - year / 100 + year / 400 + t[month - 1] + day) % 7;
}

// Day-of-month of the nth Sunday of the given month (1-indexed month).
int nthSundayOfMonth(int year, int month, int n) {
  int day = 1;
  int count = 0;
  while (true) {
    if (dayOfWeek(year, month, day) == 0) {
      count++;
      if (count == n) return day;
    }
    day++;
  }
}

// US DST rule: starts 2nd Sunday of March at 2:00AM local standard time
// (10:00 UTC), ends 1st Sunday of November at 2:00AM local daylight time
// (9:00 UTC). Takes a UTC-broken-down struct tm (as from gmtime on the raw
// NTP epoch).
bool isUsDst(struct tm* utc) {
  int year = utc->tm_year + 1900;
  int marchStartDay = nthSundayOfMonth(year, 3, 2);
  int novEndDay = nthSundayOfMonth(year, 11, 1);

  int mon = utc->tm_mon; // 0-indexed: Jan=0 ... Dec=11
  int mday = utc->tm_mday;
  int hour = utc->tm_hour;

  bool afterMarchStart = (mon > 2) ||
    (mon == 2 && mday > marchStartDay) ||
    (mon == 2 && mday == marchStartDay && hour >= 10);

  bool beforeNovEnd = (mon < 10) ||
    (mon == 10 && mday < novEndDay) ||
    (mon == 10 && mday == novEndDay && hour < 9);

  return afterMarchStart && beforeNovEnd;
}

long currentTzOffsetSeconds(struct tm* utc) {
  return isUsDst(utc) ? DAYLIGHT_TZ_OFFSET_SECONDS : STANDARD_TZ_OFFSET_SECONDS;
}

// Fills `result` with the current Pacific local time, automatically
// accounting for PST/PDT.
void getLocalBrokenDownTime(struct tm& result) {
  time_t utcEpoch = timeClient.getEpochTime();
  struct tm* utcTm = gmtime(&utcEpoch);
  struct tm utcCopy = *utcTm; // gmtime's buffer gets reused by the next call below

  time_t localEpoch = utcEpoch + currentTzOffsetSeconds(&utcCopy);
  result = *gmtime(&localEpoch);
}

// Called every loop iteration. Flags an error if wifi drops. Does not
// clear the error on its own — a light-module failure could be the
// actual cause even while wifi is fine, so clearing is left to whichever
// check last succeeded (see pollAllLightModules).
void checkWifiHealth() {
  if (WiFi.status() != WL_CONNECTED) {
    reportError("Wifi disconnected");
  }
}

void maybeResetForNewDay() {
  // Once we hit DONE, stay there until a new calendar day starts,
  // then reset back to IDLE so the whole cycle can run again tonight.
  struct tm localTm;
  getLocalBrokenDownTime(localTm);
  int today = localTm.tm_yday;

  if (lastCheckedDay == -1) {
    lastCheckedDay = today;
    return;
  }

  if (today != lastCheckedDay) {
    Serial.println("[STATE] New day -- resetting to IDLE");
    lastCheckedDay = today;
    state = IDLE;
  }
}
